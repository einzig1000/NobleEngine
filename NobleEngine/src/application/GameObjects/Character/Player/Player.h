#pragma once
#include <memory>
#include <Game.h>
#include <GameObjects/Character/ICharacter.h>
#include <GameObjects/Character/MiningPointGauge/MiningPointGauge.h>
#include <GameObjects/Character/SkillState/SkillState.h>
#include <GameObjects/Character/MiningState/IMiningState.h>

class UIManager;

class Player : public ICharacter
{
public:
	Player();
	~Player();

	void Initialize() override;
	void Update(int32_t cameraID) override;
	void Draw(int32_t renderTextureID) override;
	void DrawImGui() override;


	
	void CheckExternalEvents();	// 外部イベント確認

	// 入力に対する更新
	void UpdateInput(int32_t cameraID);		
	// 左クリック時の処理(ブロック破壊とか攻撃とか)
	void UpdateInputLeftClick();
	// 右クリック時の処理(ブロック設置とか)
	void UpdateInputRightClick();
	// マウスカーソル操作時の処理(視線(カメラ)操作)
	void UpdateInputMouseCursor(int32_t cameraID);
	// WASD入力時の処理
	void UpdateInputWASD(int32_t cameraID);
	// SPACE入力時の処理
	void UpdateInputSpace();
	// 飛行の切り替え
	void SetFlying(bool isFlying);

	// 採掘モード切り替え
	void SetMiningPattern(MiningPattern pattern);
	MiningPattern GetMiningPattern() const { return currentMining_->GetPattern(); }

	void SetViewCamera(int32_t cameraID);
	// 視点カメラだけをプレイヤーの目に合わせる
	void SyncViewCamera(int32_t cameraID);

	const Vector3& GetPosition() const { return translate_.value; }

	const MiningPointGauge* GetMiningPointGauge() const { return &miningPointGauge_; }
	const SkillState* GetSkillState() const { return &skillState_; }

private:
	Matrix4x4 wvpMatrix_;

	// プレイヤーのテクスチャID
	int32_t t_player_ = -1;

	// 視点カメラID
	int32_t c_viewCameraID_ = -1;
	// マウス感度
	float lookSensitivity_ = 0.003f;
	// 視点カメラの位置(FPSモードのeye)を求める
	Vector3 ComputeEyePosition() const;

	// 速度関連
	CounterSec dashBufferTimer_;
	// W二回連打の残り受付時間(0以下なら次に押したのが1回目)
	float dashTapTimer_ = 0.0f;
	bool isDash_ = false;
	float normalSpeed_;
	float dashSpeed_;

	// 飛行関連
	bool isFlying_ = false;
	// SPACE二回連打の残り受付時間(0以下なら次に押したのが1回目)
	float flyTapTimer_ = 0.0f;


	// 採掘ptの管理
	MiningPointGauge miningPointGauge_;

	// スキルツリーの開放状況
	SkillState skillState_;
	// スキルの効果を手に持っているアイテムなどに反映する(開放したときに呼ぶ)
	void ApplySkillEffects();


	// hp
	float previousHP_ = 0.0f;

	// 採掘モード
	std::array<std::unique_ptr<IMiningState>, static_cast<size_t>(MiningPattern::MAX)> miningStates_;
	// 今の採掘モード(miningStates_ のどれか)
	IMiningState* currentMining_ = nullptr;
};

