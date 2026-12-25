#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/UI/UIElement/IUIElement.h>
#include <cstdint>
#include <string>
#include <array>

// 星の採掘率を画面の上に出す
class StarMiningProgress : public IUIElement
{
public:

	enum class Length
	{
		TopMargin,				// 画面の上端からの距離(yだけ使う)
		PercentCharSize,		// 採掘率の文字の大きさ
		PercentOutlineWidth,	// 採掘率の文字の縁取りの太さ
		SubCharSize,			// それ以外の行の文字の大きさ
		SubOutlineWidth,		// それ以外の行の縁取りの太さ。小さい文字は太くすると潰れる
	};

public:
	StarMiningProgress();
	~StarMiningProgress() override;
	void Initialize() override;
	void ReadEvents() override;
	void Update(int32_t cameraID) override;
	void Draw(int32_t rt_ID) override;
	void DrawImGui() override;

private:

	void BuildLayout();

	// 画面の横の真ん中に揃えて1行描く
	void DrawCenteredString(int32_t rt_ID, const std::string& text, const Vector2& charSize, float y, const Vector4& color, const Vector2& outlineWidth);

	const Vector2& GetLength(Length length) const { return lengths_[static_cast<size_t>(length)]; }

private:

	// 文字の大きさなど(lengths_[長さ])
	std::array<Vector2, magic_enum::enum_count<Length>()> lengths_;

	// 10^小数点以下の桁数
	int32_t decimalPlaces = 7;
	uint64_t decimalScale = 0;

	// 壊した数と星全体の数
	uint64_t minedBlockCount_ = 0;
	uint64_t totalBlockCount_ = 0;

	// 表示する文字
	std::string percentText_;
	std::string countText_;
};
