#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/UI/UIElement/IUIElement.h>
#include <cstdint>
#include <string>

// 星の採掘率を画面の上に出す(小数点以下7桁)
class StarMiningProgress : public IUIElement
{
public:
	StarMiningProgress();
	~StarMiningProgress() override;
	void Initialize() override;
	void ReadEvents() override;
	void Update(int32_t cameraID) override;
	void Draw(int32_t rt_ID) override;
	void DrawImGui() override;

private:

	// 画面の横の真ん中に揃えて1行描く
	void DrawCenteredString(int32_t rt_ID, const std::string& text, int32_t charSize, float y, const Vector4& color, float outlineWidth);

private:

	// 壊した数と、星全体の数(0なら地形がまだ数え終わっていない)
	uint64_t minedBlockCount_ = 0;
	uint64_t totalBlockCount_ = 0;

	// 表示する文字
	std::string percentText_;
	std::string countText_;

	// 文字の大きさ(採掘率/それ以外の行)
	int32_t percentCharSize_ = 36;
	int32_t subCharSize_ = 24;
};
