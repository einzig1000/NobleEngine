#pragma once
#include <GameObjects/UI/UIElement/IUIElement.h>
#include <array>
#include <vector>

class Hotbar : public IUIElement
{
public:
	enum class Part
	{
		Slots,
	};

	enum class Length
	{
		IconSize,		// アイコンの大きさ
		CountCharSize,	// 個数の文字の大きさ
	};

public:
	Hotbar();
	~Hotbar() override;
	void Initialize() override;
	void Update(int32_t cameraID) override;
	void Draw(int32_t rt_ID) override;
	void DrawImGui() override;

private:
	Matrix4x4 orthographic_;

	// Jsonのデータからsprites_を作る
	void BuildLayout();

	// 対応するLengthを返す
	const Vector2& GetLength(Length length) const { return lengths_[static_cast<size_t>(length)]; }
	// PartのlabelIndex番目のスプライト
	ElementRenderData& GetPart(Part part, int32_t labelIndex = 0);

	// parts_[パーツ][labelIndex] = sprites_のインデックス
	std::array<std::vector<int32_t>, magic_enum::enum_count<Part>()> parts_;
	// 文字の大きさなど(lengths_[長さ])
	std::array<Vector2, magic_enum::enum_count<Length>()> lengths_;

	// 選んでいるスロット
	int32_t selectedIndex_ = 0;

	// 個数の文字の座標オフセット
	Vector2 countTextOffset_;

	// アイコン
	std::vector<ElementRenderData> icons_;
};
