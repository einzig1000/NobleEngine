#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/UI/UIElement/IUIElement.h>
#include <string>
#include <vector>
#include <array>
#include <optional>

// 操作説明と目的を出す(地形ができるまでは画面中央、できたら左上。Hで開け閉め)
class ControlsGuide : public IUIElement
{
public:
	enum class Length
	{
		CenterCharSize,	// 文字の大きさ(真ん中に出すとき)
		CornerCharSize,	// 文字の大きさ(左上に出すとき)
		OutlineWidth,	// 文字の縁取りの太さ
		Padding,		// 背景の内側の余白
		CornerMargin,	// 左上に置くときの画面の端からの距離
	};

public:
	ControlsGuide();
	~ControlsGuide() override;
	void Initialize() override;
	void ReadEvents() override;
	void Update(int32_t cameraID) override;
	void Draw(int32_t rt_ID) override;
	void DrawImGui() override;

private:

	// 1行分。keyが空ならtextだけを行の頭から書く
	struct Line
	{
		std::string text;
		Vector4 color;
	};

	// 説明の中身を決めるもの
	struct PanelState
	{
		bool isTerrainReady = false;
		bool isOpen = true;
		// 作成中の文の後ろに付ける点の数
		int32_t dotCount = 0;

		bool operator==(const PanelState&) const = default;
	};

	// Jsonのデータからlengths_を作る
	void BuildLayout();
	const Vector2& GetLength(Length length) const { return lengths_[static_cast<size_t>(length)]; }

	// 出す行を作る
	void BuildLines(const PanelState& state);
	// 行の大きさを測って、背景の位置と大きさを決める
	void LayoutPanel(const PanelState& state);

private:

	Matrix4x4 orthographic_;

	// 文字の大きさなど(lengths_[長さ])
	std::array<Vector2, magic_enum::enum_count<Length>()> lengths_;

	// 背景(white1x1を色で塗る)
	ElementRenderData back_;

	std::vector<Line> lines_;
	// 今使っている文字の大きさ
	Vector2 charSize_;

	// lines_とback_を作ったときの状態。空なら次のUpdateで作る
	std::optional<PanelState> builtState_;

	// 地形ができたか(TerrainReadyを受け取ったらtrue)
	bool isTerrainReady_ = false;
	// 説明を開いているか
	bool isOpen_ = true;
};
