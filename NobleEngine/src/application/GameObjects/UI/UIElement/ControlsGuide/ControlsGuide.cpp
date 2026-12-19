#include "ControlsGuide.h"
#include <GameObjects/UI/SkillTreeView/SkillTreeView.h>
#include <System/EventBus/EventBus.h>
#include <EngineDefinition/EngineConstexprs.h>
#include <algorithm>
#include <array>

namespace
{
	// 背景の内側の余白(px)
	constexpr float kPadding = 14.0f;
	// 行の高さ(文字の大きさの何倍か)
	constexpr float kLineSpacing = 1.35f;
	// キーの列と説明の列のすき間(px)
	constexpr float kColumnGap = 24.0f;
	// 左上に置くときの画面の端からの距離(px)
	const Vector2 kCornerMargin = { 16.0f, 16.0f };
	// 真ん中に出すときの縦の位置(画面の高さの割合)。下のゲージに重ならないよう少し上
	constexpr float kCenterHeightRate = 0.45f;
	// 文字の縁取りの太さ(px)
	constexpr float kOutlineWidth = 1.5f;

	const Vector4 kBackColor = { 0.05f, 0.05f, 0.10f, 0.92f };
	const Vector4 kTitleColor = { 1.0f, 0.85f, 0.35f, 1.0f };
	const Vector4 kGoalColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	const Vector4 kKeyColor = { 0.55f, 0.85f, 1.0f, 1.0f };
	const Vector4 kTextColor = { 0.85f, 0.85f, 0.85f, 1.0f };
	const Vector4 kLoadingColor = { 0.55f, 1.0f, 0.55f, 1.0f };
}

ControlsGuide::ControlsGuide()
{
	back_.render = SkillTreeView::CreateSpriteRender();
	back_.data.textureID = Game::Asset::Texture::Load("assets/engine/texture/white1x1.png");
	back_.data.textureSize = Vector2{ 1.0f, 1.0f };
	back_.color = kBackColor;
}

ControlsGuide::~ControlsGuide()
{}

void ControlsGuide::Initialize()
{
	// PlayingScreenに戻るたびに呼ばれるので、開け閉めの状態はここで戻さない
}

void ControlsGuide::ReadEvents()
{
	if (!eventBus_) return;

	// 地形完成イベント(インベントリ等を開いている間に来ても取りこぼさないよう、ここで受け取る)
	if (!eventBus_->GetEvents(EventType::TerrainReady).empty())
	{
		isTerrainReady_ = true;
	}
}

void ControlsGuide::Update(int32_t cameraID)
{
	orthographic_ = Game::Camera::Getter::GetOrthoProjectionMatrix(cameraID);

	// 真ん中に出すときは大きく、左上に出すときは小さく
	charSize_ = isTerrainReady_ ? cornerCharSize_ : centerCharSize_;

	// 地形ができるまでは閉じられない(待っている間に読んでもらう)
	if (isTerrainReady_ && Game::IO::Key::IsJustPressed('H'))
	{
		isOpen_ = !isOpen_;
	}

	BuildLines();
	LayoutPanel();
}

void ControlsGuide::Draw(int32_t rt_ID)
{
	if (lines_.empty()) return;

	DrawRenderObject(rt_ID, back_);

	const float lineHeight = static_cast<float>(charSize_) * kLineSpacing;
	Vector2 pos = panelPos_ + Vector2{ kPadding, kPadding };
	for (const Line& line : lines_)
	{
		if (!line.text.empty())
		{
			DrawOutlinedString(rt_ID, line.text, charSize_, pos, line.color, kOutlineWidth);
		}
		pos.y += lineHeight;
	}
}

void ControlsGuide::DrawImGui()
{
	ImGui::Begin("ControlsGuide");
	ImGui::Text("地形: %s", isTerrainReady_ ? "完成" : "作成中");
	ImGui::Checkbox("開いている", &isOpen_);
	ImGui::DragInt("文字の大きさ(真ん中)", &centerCharSize_, 1.0f, 8, 64);
	ImGui::DragInt("文字の大きさ(左上)", &cornerCharSize_, 1.0f, 8, 64);
	ImGui::End();
}

void ControlsGuide::BuildLines()
{
	lines_.clear();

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

	if (isTerrainReady_)
	{
		lines_.push_back(Line{ "H この説明を閉じる", kTextColor });
	}
	else
	{
		const int32_t dotCount = static_cast<int32_t>(Game::Time::GetElapsedSecTime() * 2.0f) % 4;
		lines_.push_back({ "地形を作っています" + std::string(static_cast<size_t>(dotCount), '.'), kLoadingColor });
	}
}

void ControlsGuide::LayoutPanel()
{
	float width = 0.0f;
	for (const Line& line : lines_)
	{
		if (line.text.empty()) continue;
		const Vector2 textSize = Game::Asset::Font::MeasureJustTextureSize(line.text, charSize_, Vector2{ 0.0f, 0.0f }, 0.0f);
		width = std::max(width, textSize.x);
	}

	const float lineHeight = static_cast<float>(charSize_) * kLineSpacing;
	const Vector2 size = Vector2{ width + kPadding * 2.0f, lineHeight * static_cast<float>(lines_.size()) + kPadding * 2.0f };

	// 地形ができるまでは画面の真ん中、できたら左上
	if (isTerrainReady_)
	{
		panelPos_ = kCornerMargin;
	}
	else
	{
		const Vector2 screen = Vector2{ static_cast<float>(Constexprs::kInitialWindowWidth), static_cast<float>(Constexprs::kInitialWindowHeight) };
		panelPos_ = Vector2{ (screen.x - size.x) * 0.5f, screen.y * kCenterHeightRate - size.y * 0.5f };
	}

	UpdateQuad(back_, panelPos_ + size * 0.5f, size, Vector3{ 0.0f, 0.0f, 0.0f }, orthographic_);
}
