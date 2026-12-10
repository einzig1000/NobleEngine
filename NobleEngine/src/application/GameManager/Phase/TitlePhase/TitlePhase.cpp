#include "TitlePhase.h"
#include <GameObjects/Map/MapManager.h>
#include <GameObjects/Map/SkyBox/SkyBox.h>
#include <GameObjects/Camera/CameraController.h>
#include <GameObjects/ScreenDrawer/ScreenDrawer.h>
#include <Utilities/Json/JsonManager.h>
#include <Utilities/functions.h>
#include <GameObjects/UI/UIManager.h>
#include <algorithm>
#include <cmath>

namespace
{
	Vector4 IndexToColor(size_t id)
	{
		Vector4 color;
		color.x = static_cast<float>((id & 0x000000FF) >> 0) / 255.0f;
		color.y = static_cast<float>((id & 0x0000FF00) >> 8) / 255.0f;
		color.z = static_cast<float>((id & 0x00FF0000) >> 16) / 255.0f;
		color.w = 1.0f;
		return color;
	}

	// 拡縮の速さ(ラジアン/秒)
	constexpr float kPulseSpeed = 3.0f;
	// 拡縮の大きさ(0.15 = ±15%)
	constexpr float kPulseAmplitude = 0.15f;
	// 効き始め・効き終わりにかける秒数
	constexpr float kPulseFadeSec = 0.2f;
}

TitlePhase::TitlePhase()
{
	// カメラコントローラー生成
	cameraController_ = std::make_unique<CameraController>();
	// スクリーンドロワー生成
	screenDrawer_ = std::make_unique<ScreenDrawer>();
	screenDrawer_->SetFogParams(FogParams{ Vector3{ 0.5f, 0.5f, 0.5 }, 0.01f, 20.0f, 50.0f });
	// マップマネージャー生成
	map_ = std::make_unique<MapManager>();
	// UIマネージャー生成
	uiManager_ = std::make_unique<UIManager>();
	uiManager_->ChangeScreen(UIScreenType::EmptyScreen);

	// カメラ作成
	c_title_ = cameraController_->AddCamera("TitlePhaseCamera");

	//buttonModelID_ = Game::Asset::Model::Load("assets/application/model/buttonPlane/buttonPlane.obj");
	buttonColliderModelID_ = Game::Asset::Model::Load("assets/engine/model/plane/plane.obj");
	buttonModelID_ = buttonColliderModelID_;
	buttonColliderModel_ = Game::Asset::Model::GetData(buttonColliderModelID_);

	generateCenterPosition_ = Vector3{ 0.0f, 150.000, 3.0f };
}

TitlePhase::~TitlePhase()
{}

void TitlePhase::Initialize()
{
	// フェーズ初期化
	nextPhase_ = Phase::Phase_None;

	// 初期化・新規生成
	map_->Initialize();
	map_->GetTerrain()->SetSeed(12345);

	// マウスカーソル表示
	Game::IO::Mouse::ShowCursor(true);

	// カメラデバッグ操作無効化
	Game::Camera::Setter::EnableControl(c_title_, false);

	// カメラをタイトル画面用の位置に移動
	MoveCamera(Stage::Title, 0);

	// ボタンデータ読み込み
	LoadButtonData();

	//map_->GetTerrain()->GenerateChunks(generateCenterPosition_);
}


void TitlePhase::Update()
{
	// マップ更新
	map_->Update(c_title_, generateCenterPosition_);
	// UI更新
	uiManager_->Update(c_title_);
	// ポストエフェクト更新
	screenDrawer_->Update(c_title_);
	// カメラ更新
	cameraController_->Update(c_title_);

	if (Game::IO::Key::IsJustPressed(VK_SPACE) || Game::IO::Mouse::IsJustPressed(0))
	//if (Game::IO::Key::IsJustPressed(VK_SPACE))
	{
		MoveCamera(Stage::Menu, 1.5f);
	}


	Matrix4x4 viewProjection = Game::Camera::Getter::GetViewProjectionMatrix(c_title_);
	Ray mouseRay = Game::IO::Mouse::GetRay(viewProjection);

	// このフレームにかかった秒数
	const float deltaSec = Game::Time::GetScaledDeltaTimeMs() * 0.001f;

	for (int32_t i = 0; i < buttons_.size(); ++i)
	{
		ButtonInfo& button = buttons_[i];
		Matrix4x4 worldMatrix = button.worldMatrix;

#ifdef _DEBUG

		worldMatrix = Matrix4x4::MakeAffineMatrix(button.transforms.scale, button.transforms.rotate, button.transforms.translate);

#endif

		// 当たり判定は拡縮していない大きさで行う(拡縮で当たり外れが切り替わらないように)
		const bool isHovered = (i != 0) && IsCollision(mouseRay, *buttonColliderModel_, worldMatrix);
		// ロゴ(0番)は常に拡縮させる
		const bool isPulsing = (i == 0) || isHovered;

		if (isHovered)
		{
			selectedButtonIndex_ = i;
			if (Game::IO::Mouse::IsJustPressed(0))
			{
				button.onClick();
			}
		}

		// 効き具合を0～1の間で少しずつ動かす
		const float weightStep = deltaSec / kPulseFadeSec;
		button.pulseWeight = std::clamp(button.pulseWeight + (isPulsing ? weightStep : -weightStep), 0.0f, 1.0f);

		if (button.pulseWeight > 0.0f)
		{
			button.pulseTime += deltaSec;

			const float pulse = std::sin(button.pulseTime * kPulseSpeed) * kPulseAmplitude * button.pulseWeight;
			Vector3 scale = button.transforms.scale;
			scale *= 1.0f + pulse;

			worldMatrix = Matrix4x4::MakeAffineMatrix(scale, button.transforms.rotate, button.transforms.translate);
		}
		else
		{
			button.pulseTime = 0.0f;
		}

		Matrix4x4 wvp = worldMatrix * viewProjection;
		button.render_->SetBRegisterData(0, ShaderType::VertexShader, &wvp);
		button.render_->SetBRegisterData(1, ShaderType::VertexShader, &worldMatrix);
		Vector4 color = Vector4{ 1.0f, 1.0f, 1.0f, 1.0f };
		button.render_->SetBRegisterData(0, ShaderType::PixelShader, &color);
		button.render_->SetBRegisterData(1, ShaderType::PixelShader, &button.textureID);
	}
}


void TitlePhase::Draw()
{
	int32_t rt_3D = screenDrawer_->Get3DRenderTexture();
	int32_t rt_UI = screenDrawer_->GetUIRenderTexture();
	int32_t rt_Background = screenDrawer_->GetBackgroundRenderTexture();

	// マップ描画
	map_->Draw(rt_Background, rt_3D);
	// UI描画
	uiManager_->Draw(rt_UI);

	screenDrawer_->Draw();

	for (auto& button : buttons_)
	{
		button.render_->Draw(rt_3D);
	}
}


void TitlePhase::DrawImGui()
{
	map_->GetTerrain()->DrawImGui();

	screenDrawer_->DrawImGui();

	ImGui::Begin("Button");
	for (auto& button : buttons_)
	{
		if (ImGui::TreeNode(button.label.c_str()))
		{
			ImGui::InputText("Label", &button.label);
			ImGui::InputText("Text", &button.text);
			ImGui::DragInt("CharSize", &button.charSize);
			ImGui::DragFloat("Text Space", &button.textSpace, 0.1f);
			ImGui::DragFloat3("Text Pos", &button.textPos.x, 0.1f);
			ImGui::ColorEdit4("Text Color", &button.textColor.x);
			ImGui::DragFloat3("translate", &button.transforms.translate.x, 0.1f);
			ImGui::DragFloat3("rotate", &button.transforms.rotate.x, 0.1f);
			ImGui::DragFloat3("scale", &button.transforms.scale.x, 0.1f);
			ImGui::ColorEdit4("textureColor", &button.textureColor.x);
			
			if (ImGui::Button("Click"))
			{
				button.onClick();
			}
			ImGui::TreePop();
		}
	}
	static ButtonInfo newButton;
	if (ImGui::TreeNode("New Button"))
	{
		ImGui::InputText("Label", &newButton.label);
		ImGui::InputText("Text", &newButton.text);
		ImGui::DragInt("Char Size", &newButton.charSize);
		ImGui::DragFloat("Text Space", &newButton.textSpace, 0.1f);
		ImGui::DragFloat3("Text Pos", &newButton.textPos.x, 0.1f);
		ImGui::ColorEdit4("Text Color", &newButton.textColor.x);
		ImGui::DragFloat3("translate", &newButton.transforms.translate.x, 0.1f);
		ImGui::DragFloat3("rotate", &newButton.transforms.rotate.x, 0.1f);
		ImGui::DragFloat3("scale", &newButton.transforms.scale.x, 0.1f);
		ImGui::ColorEdit4("textureColor", &newButton.textureColor.x);



		ImGui::TreePop();
	}
	if (ImGui::Button("Add"))
	{
		buttons_.emplace_back();
		auto& button = buttons_.back();
		button.label = newButton.label;
		button.text = newButton.text;
		button.charSize = newButton.charSize;
		button.textSpace = newButton.textSpace;
		button.textPos = newButton.textPos;
		button.textColor = newButton.textColor;
		button.transforms = newButton.transforms;
		button.textureColor = newButton.textureColor;

		button.worldMatrix = Matrix4x4::MakeAffineMatrix(button.transforms.scale, button.transforms.rotate, button.transforms.translate);

		button.onClick = [this, label = button.label]() { OnClickButton(label); };

		button.render_ = std::make_unique<RenderObject>();
		button.render_->psoConfig_.vs = "assets/shaders/SimpleModel/SimpleModel.VS.hlsl";
		button.render_->psoConfig_.ps = "assets/shaders/SimpleModel/SimpleModel.PS.hlsl";
		button.render_->modelID_ = Game::Asset::Model::Load("assets/engine/model/plane/plane.obj");;
		button.render_->SetupFromShaders();

		Vector2 size = Game::Asset::Font::MeasureJustTextureSize(button.text, button.charSize, button.textPos, button.textSpace);
		button.textureID = Game::Asset::RenderTexture::CreateRenderTexture(static_cast<uint32_t>(size.x), static_cast<uint32_t>(size.y), button.label, button.textureColor);
		Game::Asset::Font::DrawString(button.textureID, button.text, button.charSize, button.textPos, button.textColor, button.textSpace);

	}
	if (ImGui::Button("Save"))
	{
		JsonManager::AddParam(buttonJsonPath_, "/buttonCount", static_cast<int32_t>(buttons_.size()));
		for (size_t i = 0; i < buttons_.size(); i++)
		{
			auto& button = buttons_[i];
			std::string key = "/" + std::to_string(i);
			JsonManager::AddParam(buttonJsonPath_, key + "/label", button.label);
			JsonManager::AddParam(buttonJsonPath_, key + "/text", button.text);
			JsonManager::AddParam(buttonJsonPath_, key + "/charSize", button.charSize);
			JsonManager::AddParam(buttonJsonPath_, key + "/textSpace", button.textSpace);
			JsonManager::AddParam(buttonJsonPath_, key + "/textPos", button.textPos);
			JsonManager::AddParam(buttonJsonPath_, key + "/textColor", button.textColor);
			JsonManager::AddParam(buttonJsonPath_, key + "/translate", button.transforms.translate);
			JsonManager::AddParam(buttonJsonPath_, key + "/rotate", button.transforms.rotate);
			JsonManager::AddParam(buttonJsonPath_, key + "/scale", button.transforms.scale);
			JsonManager::AddParam(buttonJsonPath_, key + "/textureColor", button.textureColor);

			JsonManager::Save(buttonJsonPath_);
		}
	}

	ImGui::End();
}

void TitlePhase::OnClickButton(std::string buttonLabel)
{
	if (buttonLabel == "TitleLogo")
	{
		MoveCamera(Stage::Title, 1.5f);
	}
	else if (buttonLabel == "WorldSelect")
	{
		MoveCamera(Stage::WorldSelect, 1.5f);
	}
	else if (buttonLabel == "Menu")
	{
		MoveCamera(Stage::Menu, 1.5f);
	}
	else if (buttonLabel == "CreateNewWorld")
	{
		nextPhase_ = Phase::Phase_GameScene;
	}

}

void TitlePhase::MoveCamera(Stage stage, float duration)
{
	switch (stage)
	{
	case Stage::None:
		break;
	case Stage::Title:
		Game::Camera::Setter::CenterTarget(Vector3{ -12.0f, 145.0f, -26.0f }, duration, EaseType::LINEAR, c_title_);
		Game::Camera::Setter::ThetaTarget(-2.03f, duration, EaseType::LINEAR, c_title_);
		Game::Camera::Setter::PhiTarget(0.42f, duration, EaseType::LINEAR, c_title_);
		Game::Camera::Setter::DistanceTarget(25.0f, duration, EaseType::LINEAR, c_title_);
		break;
	case Stage::Menu:
		Game::Camera::Setter::CenterTarget(Vector3{ -7.6f, 142.0f, 0.0f }, duration, EaseType::OUT_CUBIC, c_title_);
		Game::Camera::Setter::ThetaTarget(-1.8f, duration, EaseType::OUT_CUBIC, c_title_);
		Game::Camera::Setter::PhiTarget(0.5f, duration, EaseType::OUT_CUBIC, c_title_);
		Game::Camera::Setter::DistanceTarget(10.0f, duration, EaseType::OUT_CUBIC, c_title_);
		break;
	case Stage::WorldSelect:
		Game::Camera::Setter::CenterTarget(Vector3{ -7.6f, 142.0f, 0.0f }, duration, EaseType::OUT_CUBIC, c_title_);
		Game::Camera::Setter::ThetaTarget(-1.8f, duration, EaseType::OUT_CUBIC, c_title_);
		Game::Camera::Setter::PhiTarget(0.5f, duration, EaseType::OUT_CUBIC, c_title_);
		Game::Camera::Setter::DistanceTarget(10.0f, duration, EaseType::OUT_CUBIC, c_title_);
		break;
	case Stage::CreateNewWorld:
		//Game::Camera::Setter::CenterTarget(Vector3{ -1.0f, 17.0f, 2.0f }, duration, EaseType::OUT_CUBIC, c_title_);
		//Game::Camera::Setter::SetRotate(Vector3{ 0.1f, -2.0f, 0.0f }, duration, EaseType::OUT_CUBIC, c_title_);
		//Game::Camera::Setter::DistanceTarget(15.0f, duration, EaseType::OUT_CUBIC, c_title_);
		break;
	default:
		break;
	}
}

void TitlePhase::LoadButtonData()
{
	int32_t buttonCount = 0;
	JsonManager::Load(buttonJsonPath_, "/buttonCount", buttonCount);
	for (int32_t i = 0; i < buttonCount; ++i)
	{
		buttons_.emplace_back();
		std::string key = "/" + std::to_string(i);

		JsonManager::Load(buttonJsonPath_, key + "/label", buttons_[i].label);
		JsonManager::Load(buttonJsonPath_, key + "/text", buttons_[i].text);
		JsonManager::Load(buttonJsonPath_, key + "/charSize", buttons_[i].charSize);
		JsonManager::Load(buttonJsonPath_, key + "/textSpace", buttons_[i].textSpace);
		JsonManager::Load(buttonJsonPath_, key + "/textPos", buttons_[i].textPos);
		JsonManager::Load(buttonJsonPath_, key + "/textColor", buttons_[i].textColor);
		JsonManager::Load(buttonJsonPath_, key + "/translate", buttons_[i].transforms.translate);
		JsonManager::Load(buttonJsonPath_, key + "/rotate", buttons_[i].transforms.rotate);
		JsonManager::Load(buttonJsonPath_, key + "/scale", buttons_[i].transforms.scale);
		JsonManager::Load(buttonJsonPath_, key + "/textureColor", buttons_[i].textureColor);

		buttons_[i].worldMatrix = Matrix4x4::MakeAffineMatrix(buttons_[i].transforms.scale, buttons_[i].transforms.rotate, buttons_[i].transforms.translate);

		Vector2 size = Game::Asset::Font::MeasureJustTextureSize(buttons_[i].text, buttons_[i].charSize, buttons_[i].textPos, buttons_[i].textSpace);
		buttons_[i].textureID = Game::Asset::RenderTexture::CreateRenderTexture(static_cast<uint32_t>(size.x), static_cast<uint32_t>(size.y), buttons_[i].label, buttons_[i].textureColor);
		Game::Asset::Font::DrawString(buttons_[i].textureID, buttons_[i].text, buttons_[i].charSize, buttons_[i].textPos, buttons_[i].textColor, buttons_[i].textSpace);

		buttons_[i].onClick = [this, label = buttons_[i].label]() { OnClickButton(label); };

		buttons_[i].render_ = std::make_unique<RenderObject>();
		buttons_[i].render_->psoConfig_.vs = "assets/shaders/SimpleModel/SimpleModel.VS.hlsl";
		buttons_[i].render_->psoConfig_.ps = "assets/shaders/SimpleModel/SimpleModel.PS.hlsl";
		buttons_[i].render_->modelID_ = buttonModelID_;
		buttons_[i].render_->SetupFromShaders();
	}
}
