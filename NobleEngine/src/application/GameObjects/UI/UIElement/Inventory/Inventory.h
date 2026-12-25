#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/UI/UIElement/IUIElement.h>
#include <array>
#include <string>
#include <vector>

class Inventory : public IUIElement
{
public:
	// Parts	➡	どの絵か
	// Lengths	➡	文字の大きさ、余白、縁取りの太さ

	enum class Part
	{
		MainSlots,		// メイン3段のスロット		(labelIndex 0〜26 = インベントリの9〜35番)
		HotbarSlots,	// ホットバー段のスロット	(labelIndex 0〜8 = インベントリの0〜8番)
		AccessorySlots,	// アクセサリのスロット		(labelIndex 0〜7)
		GaugeFill,		// 採掘ptゲージの塗り		(Jsonのscaleが満タンの大きさ)
		LevelText,		// レベルの数字の中心		(テクスチャなしの目印)
		SkillTreeTab,	// スキルツリーへのタブ		(クリック判定)
	};

	enum class Length
	{
		IconSize,			// アイコンの大きさ
		LevelCharSize,		// レベルの文字の大きさ
		LevelOutlineWidth,	// レベルの文字の縁取りの太さ
		CountCharSize,		// 個数の文字の大きさ
	};

public:
	Inventory();
	~Inventory() override;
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


	// インベントリの番号(0〜35)のスロットのスプライト。0〜8はホットバー段、9〜35はメイン3段
	ElementRenderData& GetInventorySlotSprite(int32_t index);

	// クリック(スロットの選択)
	void HandleClick();
	// タブのクリック
	void HandleTabClick();

	// アイコン
	std::vector<ElementRenderData> inventoryIcons_;
	std::vector<ElementRenderData> accessoryIcons_;

	// 選んでいるスロット
	int32_t selectedSlot_ = -1;

	// 個数の文字の座標オフセット
	Vector2 countTextOffset_;

	// 採掘ptゲージ
	Vector2 gaugeFullSize_;
	Vector4 gaugeFillColor_ = Vector4{ 0.216f, 1.0f, 0.015f, 1.0f };
	std::string levelText_;
	Vector2 levelTextPos_;
};
