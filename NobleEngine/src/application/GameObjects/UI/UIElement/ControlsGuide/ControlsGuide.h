#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/UI/UIElement/IUIElement.h>
#include <string>
#include <vector>

// 操作説明と目的を出す(地形ができるまでは画面中央、できたら左上。Hで開け閉め)
class ControlsGuide : public IUIElement
{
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

	// 今の状態で出す行を作る
	void BuildLines();
	// 行の大きさを測って、背景の位置と大きさを決める
	void LayoutPanel();

private:

	Matrix4x4 orthographic_;

	// 背景(white1x1を色で塗る)
	ElementInstanceData back_;

	std::vector<Line> lines_;
	// 背景の左上(基準解像度のpx)
	Vector2 panelPos_;

	// 地形ができたか(TerrainReadyを受け取ったらtrue)
	bool isTerrainReady_ = false;
	// 説明を開いているか
	bool isOpen_ = true;

	// 文字の大きさ(真ん中に出すとき/左上に出すとき)
	int32_t centerCharSize_ = 22;
	int32_t cornerCharSize_ = 18;
	// 今使っている文字の大きさ(Updateで上のどちらかを入れる)
	int32_t charSize_ = 22;
};
