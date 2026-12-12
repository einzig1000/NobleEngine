#include "Player.h"
#include <GameObjects/Character/MiningState/SwingMining/SwingMining.h>
#include <GameObjects/Character/MiningState/RangeMining/RangeMining.h>
#include <GameObjects/Map/Terrain/Terrain.h>
#include <GameObjects/Effect/Particle/GoTargetCurving/GoTargetCurving.h>
#include <App.h>
#include <System/EventBus/EventBus.h>

#include <numbers>
#include <algorithm>

namespace
{
	// 目の位置を体の中心から視線と逆向きにずらす量。0にすると体の中心が目になる
	constexpr float kEyeBackDistance = 0.1f;
	// 二回連打とみなす間隔(秒)
	constexpr float kTapInterval = 0.35f;
}


Player::Player()
{
	// プレイヤーデータ初期化
	t_player_ = Game::Asset::Texture::Load("assets/engine/texture/white1x1.png");
	render_.modelID_ = Game::Asset::Model::Load("assets/application/Object/player/player.obj");
	const ModelData* modelData = Game::Asset::Model::GetData(render_.modelID_);
	SetBoundingBox(modelData->colliderShape.aabbs[0]);
	render_.psoConfig_.vs = "assets/shaders/SimpleModel/SimpleModel.VS.hlsl";
	render_.psoConfig_.ps = "assets/shaders/SimpleModel/SimpleModel.PS.hlsl";
	render_.SetupFromShaders();

	// 採掘モード(MiningPattern の順に並べる)
	miningStates_[static_cast<size_t>(MiningPattern::Swing)] = std::make_unique<SwingMining>(this);
	miningStates_[static_cast<size_t>(MiningPattern::Range)] = std::make_unique<RangeMining>(this);
	// 並びと GetPattern() が食い違っていないか(モードを増やしたときの入れ忘れ・入れ間違い防止)
	for (size_t i = 0; i < miningStates_.size(); ++i)
	{
		assert(miningStates_[i] && miningStates_[i]->GetPattern() == static_cast<MiningPattern>(i));
	}
	SetMiningPattern(MiningPattern::Swing);
}

Player::~Player()
{}

void Player::Initialize()
{
	//translate_.value = Vector3{ 0.0f, 200.0f, 0.0f };
	translate_.value = Vector3{ 0.0f, 1000.0f, 0.0f };
	translate_.velocity = Vector3{ 0.0f, -0.0f, 0.0f };
	translate_.acceleration = Vector3{ 0.0f, Constexprs::kGravity, 0.0f };

	float scale = 0.3f;
	scale_.value = Vector3{ scale, scale, scale };
	scale_.velocity = Vector3{ 0.0f, 0.0f, 0.0f };
	scale_.acceleration = Vector3{ 0.0f, 0.0f, 0.0f };

	rotate_.value = Vector3{ 0.0f, 0.0f, 0.0f };
	rotate_.velocity = Vector3{ 0.0f, 0.0f, 0.0f };
	rotate_.acceleration = Vector3{ 0.0f, 0.0f, 0.0f };

	normalSpeed_ = 13.0f * scale_.value.x;
	dashSpeed_ = 100.0f * scale_.value.x;
	speed_ = normalSpeed_;
	jumpPower_ = 24.0f * scale_.value.x;
	stepUpBlockCount_ = 0;

	isFlying_ = false;
	flyTapTimer_ = 0.0f;

	viewTheta_ = 0.0f;
	viewPhi_ = 1.57f;

	RegisterToMap();

	AddItem(ItemID::Tool_Hammer, 1);

	// スキルは全部未開放から
	skillState_.Reset();
	ApplySkillEffects();
}

//void Player::Update(int32_t 俯瞰カメラID, int32_t 自身の視点カメラID)
// 俯瞰カメラID は WorldMatrixとか作るのに必要
// 自身の視点カメラID は ViewRayの計算とかに必要
void Player::Update(int32_t cameraID)
{
	previousHP_ = static_cast<float>(hp_);

	// 入力に対する処理
	UpdateInput(cameraID);

	// マップ情報を見て適切に移動を適用する
	ApplyMove();


	// 飛行中に床へ降りたら飛行をやめる
	if (isFlying_ && IsGrounded()) SetFlying(false);

	// 移動後の視線レイ更新
	ComputeViewRay(cameraID);

	// 視点カメラの位置をプレイヤーの目に合わせる
	Game::Camera::Setter::EyeTarget(ComputeEyePosition(), 0, EaseType::IN_BACK, cameraID);

	// 視線レイからターゲットブロック取得
	SetTargetBlock();

	// 持ってるアイテムの更新
	UpdateHaveItem(cameraID);

	// 採掘処理
	currentMining_->Update();

	wvpMatrix_ = worldMatrix_ * Game::Camera::Getter::GetViewProjectionMatrix(cameraID);
}


void Player::CheckExternalEvents()
{
	if (eventBus_)
	{
		// ブロック破壊イベント(たまった分だけオーブを出す)
		// これは採掘ptManagerがやるべきでは
		for (const Event& event : eventBus_->GetEvents(EventType::BlockDestroyed))
		{
			// 壊れたブロックの情報を取得
			const auto* destroyedData = std::any_cast<Terrain::BlockDestroyedData>(&event.data);
			if (!destroyedData) continue;

			// 壊れたブロックの情報を取得
			const BlockInfo* info = App::Data::Item::Get(destroyedData->id);
			if (!info) continue;

			// 採掘ptをためる
			const float miningPoint = miningPointGauge_.AddPending(info->miningPoint);

			// オーブを出す
			if (miningPoint > 0.0f)
			{
				GoTargetCurving::Params request;
				request.start = destroyedData->position;
				request.target = &translate_.value;
				request.targetOffset = Vector3{ 0.0f, -0.6f, 0.0f };
				request.height = 1.0f;
				request.speed = 8.0f;
				request.color = { 0.6f, 1.0f, 0.3f, 1.0f };
				request.scale = miningPoint * 0.0001f;
				Event arriveEvent;
				arriveEvent.type = EventType::MiningOrbAbsorbed;
				arriveEvent.data = miningPoint;
				request.arriveEventData = arriveEvent;

				Event event;
				event.type = EventType::ParticleRequest_GoTargetCurving;
				event.data = request;
				eventBus_->Notify(event);
			}
		}

		// ツールのグレードアップ依頼
		for (const Event& event : eventBus_->GetEvents(EventType::ToolUpgradeRequested))
		{
			const auto* request = std::any_cast<ToolUpgradeRequest>(&event.data);
			if (!request) continue;
			if (request->slotIndex < 0 || request->slotIndex >= ItemInventory::kSlotCount) continue;
			// 届くまでにスロットの中身が変わっていたら何もしない
			if (GetInventory()->GetInventorySlot(request->slotIndex).itemID != request->sourceID) continue;
			// レベルが足りなければ何もしない
			if (!miningPointGauge_.UseLevel(request->levelCost)) continue;
			// 元の道具を消して同じスロットにグレードアップ先を入れる
			ReplaceItem(request->slotIndex, request->resultID, 1);
			switch (request->upgradeType)
			{
			case UpgradeType::SpeedUp:
				SpeedUpItem();
				break;
			case UpgradeType::ScaleUp:
				ScaleUpItem();
				break;
			case UpgradeType::PowerUp:
				//PowerUpItem();
				break;
			}
		}

		// スキルの開放依頼
		for (const Event& event : eventBus_->GetEvents(EventType::SkillUnlockRequested))
		{
			const auto* nodeID = std::any_cast<int32_t>(&event.data);
			if (!nodeID) continue;
			const SkillNodeData* node = App::Data::SkillTree::Get(*nodeID);
			if (!node) continue;
			// 届くまでに状況が変わっていたら何もしない(同じフレームに2回押した、など)
			if (skillState_.GetStatus(*node, &miningPointGauge_, GetInventory()) != SkillNodeStatus::Unlockable) continue;

			// 支払い
			miningPointGauge_.UseLevel(node->levelCost);
			for (const SkillCostItem& cost : node->itemCosts)
			{
				RemoveItem(cost.id, cost.count);
			}

			// 開放
			skillState_.Unlock(*node);
			ApplySkillEffects();
		}

		// 採掘オーブが届いた
		for (const Event& event : eventBus_->GetEvents(EventType::MiningOrbAbsorbed))
		{
			if (const auto* amount = std::any_cast<float>(&event.data))
			{
				miningPointGauge_.AddPoint(*amount);
			}
		}

		// 採掘モード切り替えイベント
		const std::vector<Event>& miningModeEvents = eventBus_->GetEvents(EventType::MiningModeChanged);
		if (!miningModeEvents.empty())
		{
			// 1Fに一回しか変更フラグはされない
			const MiningPattern pattern = std::any_cast<MiningPattern>(miningModeEvents[0].data);
			// 範囲採掘はスキルで解放するまで使えない
			if (pattern != MiningPattern::Range || skillState_.HasFeature(SkillEffectType::UnlockRangeMining))
			{
				SetMiningPattern(pattern);
			}
		}

		// アイテム取得イベント
		const std::vector<Event>& itemPickupEvents = eventBus_->GetEvents(EventType::ItemPickup);
		if (!itemPickupEvents.empty())
		{
			for (const Event& event : itemPickupEvents)
			{
				ItemID itemID = std::any_cast<ItemID>(event.data);
				int32_t amount = 1;

				AddItem(itemID, amount);
			}
		}

		// HP変動イベント
		const std::vector<Event>& hpChangedEvents = eventBus_->GetEvents(EventType::PlayerHPChanged);
		if (!hpChangedEvents.empty())
		{
			for (const Event& event : hpChangedEvents)
			{
				hp_ += std::any_cast<float>(event.data);
				hp_ = std::clamp(hp_, 0.0f, maxHP_);
			}
		}
	}
}




void Player::Draw(int32_t renderTextureID)
{
	// プレイヤー描画
	//Vector4 color = Vector4(1.0f, 1.0f, 1.0f, 1.0f);
	//render_.SetBRegisterData(0, ShaderType::VertexShader, &wvpMatrix_);
	//render_.SetBRegisterData(1, ShaderType::VertexShader, &worldMatrix_);
	//render_.SetBRegisterData(0, ShaderType::PixelShader, &color);
	//render_.SetBRegisterData(1, ShaderType::PixelShader, &t_player_);
	//render_.Draw(renderTextureID);

	DrawHaveItem(renderTextureID);
}

void Player::DrawImGui()
{
	miningPointGauge_.DrawImGui();

	ImGui::Begin("Player Info");
	ImGui::DragFloat("Speed", &speed_, 0.1f);
	ImGui::DragFloat3("Position", &translate_.value.x, 1.0f);
	ImGui::DragFloat3("Scale", &scale_.value.x, 0.1f);
	ImGui::DragFloat3("Velocity", &translate_.velocity.x, 1.0f);

	// 採掘モード
	if (ImGui::RadioButton("Swing", GetMiningPattern() == MiningPattern::Swing))
	{
		SetMiningPattern(MiningPattern::Swing);
	}
	ImGui::SameLine();
	if (ImGui::RadioButton("Range", GetMiningPattern() == MiningPattern::Range))
	{
		SetMiningPattern(MiningPattern::Range);
	}
	currentMining_->DrawImGui();

	// スキル
	ImGui::SeparatorText("スキル");
	ImGui::Text("開放済み: %zu", skillState_.GetUnlockedCount());
	for (SkillEffectType type : magic_enum::enum_values<SkillEffectType>())
	{
		if (type == SkillEffectType::None) continue;
		ImGui::Text("%s : %.2f", magic_enum::enum_name(type).data(), skillState_.GetTotal(type));
	}
	if (ImGui::Button("スキルを全部未開放に戻す"))
	{
		skillState_.Reset();
		ApplySkillEffects();
	}

	ImGui::End();
}

void Player::ApplySkillEffects()
{
	// 手に持っているアイテムの振る速さ・大きさ
	SetHaveItemSkillBonus(skillState_.GetTotal(SkillEffectType::SwingSpeed), skillState_.GetTotal(SkillEffectType::SwingScale));

	// 採掘力は SwingMining / RangeMining が毎回 GetSkillState() から読む
	// 範囲採掘の解放は採掘モード切り替えイベントのところで見ている
}

void Player::SetMiningPattern(MiningPattern pattern)
{
	const size_t index = static_cast<size_t>(pattern);
	if (index >= miningStates_.size()) return;

	// 同じモードへの切り替えは何もしない(範囲採掘の選択途中を消さない)
	IMiningState* next = miningStates_[index].get();
	if (next == currentMining_) return;

	// 切り替えたら必ず Enter を呼ぶ(範囲採掘なら選択途中の状態がここで消える)
	currentMining_ = next;
	currentMining_->Enter();
}


void Player::SetViewCamera(int32_t cameraID)
{
	c_viewCameraID_ = cameraID;
	Game::Camera::Setter::CameraMode(CameraMode_ORBIT_FPS::FPS, c_viewCameraID_);
	Game::Camera::Setter::EnableControl(false, c_viewCameraID_);
}

void Player::SyncViewCamera(int32_t cameraID)
{
	Game::Camera::Setter::ThetaTarget(viewTheta_, 0.0f, EaseType::LINEAR, cameraID);
	Game::Camera::Setter::PhiTarget(viewPhi_, 0.0f, EaseType::LINEAR, cameraID);
	Game::Camera::Setter::EyeTarget(ComputeEyePosition(), 0, EaseType::IN_BACK, cameraID);
}

Vector3 Player::ComputeEyePosition() const
{
	// 視線と逆向き(カメラの球面座標と同じ向き)に kEyeBackDistance だけ下げる
	const Coordinate_spherical back{ kEyeBackDistance, viewTheta_, viewPhi_ };
	return translate_.value + Game::Math::Converter::ToCartesian(back);
}



void Player::UpdateInput(int32_t cameraID)
{
	// マウスカーソル操作時の処理（視線操作）
	UpdateInputMouseCursor(cameraID);
	// SPACE入力時の処理(ジャンプ)
	UpdateInputSpace();
	// WASD入力時の処理(ダッシュ判定を含む移動)
	UpdateInputWASD(cameraID);

	// 左クリックで起きるイベント更新(ブロック破壊とか)
	UpdateInputLeftClick();
	// 右クリックで起きるイベント更新(ブロック設置とか)
	UpdateInputRightClick();
}

void Player::UpdateInputWASD(int32_t cameraID)
{
	// 二回連打の受付時間を減らす
	if (dashTapTimer_ > 0.0f) dashTapTimer_ -= Game::Time::GetScaledDeltaTimeMs() * 0.001f;

	if (Game::IO::Key::IsJustPressed('W'))
	{
		if (dashTapTimer_ > 0.0f)
		{
			// 2回目: スピードを上げる
			speed_ = dashSpeed_;
			isDash_ = !isDash_;
			dashTapTimer_ = 0.0f;
		}
		else
		{
			// 1回目: 受付開始
			dashTapTimer_ = kTapInterval;
		}
	}

	if (Game::IO::Key::IsJustReleased('W'))
	{
		speed_ = normalSpeed_;
		isDash_ = false;
	}

	// 移動処理
	Vector2 input(0.0f, 0.0f);

	if (Game::IO::Key::IsHeld('W')) input.y += 1.0f;
	if (Game::IO::Key::IsHeld('S')) input.y -= 1.0f;
	if (Game::IO::Key::IsHeld('A')) input.x += 1.0f;
	if (Game::IO::Key::IsHeld('D')) input.x -= 1.0f;

	// 移動方向ベクトル
	Vector3 moveDir = Vector3(0.0f, 0.0f, 0.0f);

	if (input.x != 0.0f || input.y != 0.0f)
	{
		Vector3 cameraDir = Game::Camera::Getter::GetCameraDirection(cameraID);
		cameraDir.y = 0.0f;
		cameraDir.Normalize();

		// 正規化
		input.Normalize();

		// 入力ベクトルの角度（ラジアン）
		float angle = std::atan2(input.x, input.y); // XZ平面での回転

		// forward を angle だけ回転
		float cosA = std::cos(angle);
		float sinA = std::sin(angle);

		// 進む方向ベクトル
		moveDir = Vector3(
			cameraDir.x * cosA - cameraDir.z * sinA,
			cameraDir.y,
			cameraDir.x * sinA + cameraDir.z * cosA
		);

 		moveDir.Normalize();
	}
	Move(moveDir, speed_);
}
void Player::UpdateInputSpace()
{
	// 二回連打の受付時間を減らす
	if (flyTapTimer_ > 0.0f) flyTapTimer_ -= Game::Time::GetScaledDeltaTimeMs() * 0.001f;

	if (Game::IO::Key::IsJustPressed(VK_SPACE))
	{
		if (flyTapTimer_ > 0.0f)
		{
			// 2回目: 飛行を切り替える
			SetFlying(!isFlying_);
			flyTapTimer_ = 0.0f;	// 3回目はまた1回目として数える
		}
		else
		{
			// 1回目: 受付開始
			flyTapTimer_ = kTapInterval;
		}
	}

	if (isFlying_)
	{
		float moveY = 0.0f;
		if (Game::IO::Key::IsHeld(VK_SPACE)) moveY += 1.0f;
		if (Game::IO::Key::IsHeld(VK_CONTROL)) moveY -= 1.0f;
		translate_.velocity.y = moveY * speed_;
	}
	else if (Game::IO::Key::IsHeld(VK_SPACE))
	{
		// ジャンプ処理
		Jump();
	}
}
void Player::SetFlying(bool isFlying)
{
	isFlying_ = isFlying;
	// 飛行中は重力を切る。切り替えた瞬間の上下の勢いは残さない
	translate_.acceleration.y = isFlying_ ? 0.0f : Constexprs::kGravity;
	translate_.velocity.y = 0.0f;
}
void Player::UpdateInputMouseCursor(int32_t cameraID)
{
	// マウス移動量（前フレームからの相対値。dtは掛けない）
	const Vector2 mouseDelta = Game::IO::Mouse::Get2DPositionDelta();

	viewTheta_ -= mouseDelta.x * lookSensitivity_;
	viewPhi_ += mouseDelta.y * lookSensitivity_;

	constexpr float limit = std::numbers::pi_v<float> / 2.0f - 0.01f;
	viewPhi_ = std::clamp(viewPhi_, -limit, limit);

	if (viewTheta_ > std::numbers::pi_v<float>) viewTheta_ -= std::numbers::pi_v<float> * 2.0f;
	if (viewTheta_ < -std::numbers::pi_v<float>) viewTheta_ += std::numbers::pi_v<float> * 2.0f;

	Game::Camera::Setter::ThetaTarget(viewTheta_, 0.0f, EaseType::LINEAR, cameraID);
	Game::Camera::Setter::PhiTarget(viewPhi_, 0.0f, EaseType::LINEAR, cameraID);
}
void Player::UpdateInputLeftClick()
{
	if (!Game::IO::Mouse::IsHeld(0)) return;

}
void Player::UpdateInputRightClick()
{
	if (!Game::IO::Mouse::IsJustPressed(1)) return;
}
