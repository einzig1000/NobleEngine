#include "ControlsGuide.h"
#include <GameObjects/UI/UIUtility.h>
#include <System/EventBus/EventBus.h>
#include <algorithm>

namespace
{
	// 行の高さ(文字の大きさの何倍か)
	constexpr float kLineSpacing = 1.35f;
	// 真ん中に出すときの縦の位置(画面の高さの割合)。下のゲージに重ならないよう少し上
	constexpr float kCenterHeightRate = 0.45f;

	const Vector4 kBackColor = { 0.05f, 0.05f, 0.10f, 0.92f };
	const Vector4 kTitleColor = { 1.0f, 0.85f, 0.35f, 1.0f };
	const Vector4 kGoalColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	const Vector4 kTextColor = { 0.85f, 0.85f, 0.85f, 1.0f };
	const Vector4 kLoadingColor = { 0.55f, 1.0f, 0.55f, 1.0f };
}

ControlsGuide::ControlsGuide()
{
	back_.data.textureID = Game::Asset::Texture::Load("assets/engine/texture/white1x1.png");
	back_.color = kBackColor;
	back_.data.anchor = Vector2{ 0.0f, 0.0f };

	BuildLayout();
}


ControlsGuide::~ControlsGuide()
{}

void ControlsGuide::Initialize()
{
}

void ControlsGuide::ReadEvents()
{
	if (!eventBus_) return;

	// 地形完成イベント
	if (!eventBus_->GetEvents(EventType::TerrainReady).empty())
	{
		isTerrainReady_ = true;
	}
}

void ControlsGuide::Update(int32_t cameraID)
{
	orthographic_ = Game::Camera::Getter::GetOrthoProjectionMatrix(cameraID);

	// 地形ができるまでは閉じられない(待っている間に読んでもらう)
	if (isTerrainReady_ && Game::IO::Key::IsJustPressed('H'))
	{
		isOpen_ = !isOpen_;
	}

	// 作るのは中身が変わるときだけ
	const int32_t dotCount = isTerrainReady_ ? 0 : static_cast<int32_t>(Game::Time::GetElapsedSecTime() * 2.0f) % 4;
	const PanelState state = { isTerrainReady_, isOpen_, dotCount };
	if (builtState_ != state)
	{
		BuildLines(state);
		LayoutPanel(state);
		builtState_ = state;
	}

	UpdateMatrix(back_, orthographic_);
}

void ControlsGuide::Draw(int32_t rt_ID)
{
	if (lines_.empty()) return;

	DrawRenderObject(rt_ID, back_);

	const float lineHeight = charSize_.y * kLineSpacing;
	Vector2 pos = back_.data.translateRate + GetLength(Length::Padding);
	for (const Line& line : lines_)
	{
		if (!line.text.empty())
		{
			DrawOutlinedString(rt_ID, line.text, charSize_, pos, line.color, GetLength(Length::OutlineWidth));
		}
		pos.y += lineHeight;
	}
}

void ControlsGuide::DrawImGui()
{
	ImGui::Begin("ControlsGuide");
	ImGui::Text("地形: %s", isTerrainReady_ ? "完成" : "作成中");
	ImGui::Checkbox("開いている", &isOpen_);
	if (ImGui::Button("UIデータを読み直す"))
	{
		BuildLayout();
	}
	ImGui::End();
}

void ControlsGuide::BuildLayout()
{
	lengths_ = UIUtility::GetLengths<Length>(UIElementType::ControlsGuide);
	// 大きさが変わったので作り直させる
	builtState_.reset();
}


void ControlsGuide::BuildLines(const PanelState& state)
{
	lines_.clear();

	// 閉じているときは開き方だけ出す
	if (!state.isOpen)
	{
		lines_.push_back(Line{ "H 操作説明を開く", kTextColor });
		return;
	}

	lines_.push_back(Line{ "目的", kTitleColor });
	lines_.push_back(Line{ "この星のブロックをすべて壊して、", kGoalColor });
	lines_.push_back(Line{ "宇宙船の通り道をあけよう", kGoalColor });
	lines_.push_back(Line{ "", kTextColor });

	lines_.push_back(Line{ "操作", kTitleColor });
	lines_.push_back(Line{ "WASD   移動(Wを2回押しでダッシュ)", kTextColor });
	lines_.push_back(Line{ "マウス 視点", kTextColor });
	lines_.push_back(Line{ "Space  ジャンプ(2回押しで飛行)" , kTextColor });
	lines_.push_back(Line{ "Space/Shift  飛行中の上昇/下降" , kTextColor });
	lines_.push_back(Line{ "左クリック  長押しで採掘" , kTextColor });
	lines_.push_back(Line{ "E   インベントリ/スキルツリー" , kTextColor });
	lines_.push_back(Line{ "", kTextColor });

	if (state.isTerrainReady)
	{
		lines_.push_back(Line{ "H この説明を閉じる", kTextColor });
	}
	else
	{
		lines_.push_back(Line{ "地形を作っています" + std::string(static_cast<size_t>(state.dotCount), '.'), kLoadingColor });
	}
}

void ControlsGuide::LayoutPanel(const PanelState& state)
{
	// 真ん中に出すときは大きく、左上に出すときは小さく
	charSize_ = GetLength(state.isTerrainReady ? Length::CornerCharSize : Length::CenterCharSize);

	float width = 0.0f;
	for (const Line& line : lines_)
	{
		if (line.text.empty()) continue;
		width = std::max(width, UIUtility::MeasureString(line.text, charSize_).x);
	}

	const float lineHeight = charSize_.y * kLineSpacing;
	back_.data.sizeRate = Vector2{ width, lineHeight * static_cast<float>(lines_.size()) } + GetLength(Length::Padding) * 2.0f;

	// 地形ができるまでは画面の真ん中、できたら左上(anchorが左上なのでtranslateRateは背景の左上)
	back_.data.translateRate = state.isTerrainReady
		? GetLength(Length::CornerMargin)
		: Vector2{ 0.5f, kCenterHeightRate } - back_.data.sizeRate * 0.5f;
}
