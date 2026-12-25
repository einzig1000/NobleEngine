#include "SkillTree.h"
#include <GameObjects/Character/ItemInventory/ItemInventory.h>
#include <GameObjects/Character/MiningPointGauge/MiningPointGauge.h>
#include <System/EventBus/EventBus.h>
#include <App.h>
#include <algorithm>
#include <cmath>

namespace
{
	// ホイール1目盛り(120)で何倍にズームするか
	constexpr float kZoomStep = 1.15f;

	// ツールチップ
	constexpr float kTooltipLineSpacing = 1.25f;
	const Vector4 kTooltipBackColor = { 0.10f, 0.03f, 0.16f, 0.92f };
	const Vector4 kTitleColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	const Vector4 kTextColor = { 0.80f, 0.80f, 0.80f, 1.0f };
	const Vector4 kEffectColor = { 0.45f, 1.0f, 0.45f, 1.0f };
	const Vector4 kShortColor = { 1.0f, 0.35f, 0.35f, 1.0f };
	const Vector4 kSubColor = { 0.60f, 0.60f, 0.60f, 1.0f };
	// これ以上動かしたらクリックではなくドラッグ(画面の高さに対する割合)
	constexpr float kDragThreshold = 0.008f;
	// ノードのある範囲から、これ以上外は見に行けない(画面に対する割合)
	const Vector2 kPanMargin = { 0.16f, 0.28f };

	// 状態 → 見え方
	SkillTreeView::NodeLook ToLook(SkillNodeStatus status)
	{
		switch (status)
		{
		case SkillNodeStatus::Unlocked:			return SkillTreeView::NodeLook::Unlocked;
		case SkillNodeStatus::Unlockable:		return SkillTreeView::NodeLook::Affordable;
		case SkillNodeStatus::NotEnoughCost:	return SkillTreeView::NodeLook::Available;
		case SkillNodeStatus::Locked:
		default:								return SkillTreeView::NodeLook::Silhouette;
		}
	}
}

SkillTree::SkillTree()
{
	view_ = std::make_unique<SkillTreeView>();

	BuildLayout();

	// ツールチップの背景
	tooltipBack_.data.textureID = Game::Asset::Texture::Load("assets/engine/texture/white1x1.png");
	tooltipBack_.color = kTooltipBackColor;
}

SkillTree::~SkillTree()
{}

void SkillTree::Initialize()
{
	// 開くたびに操作の途中状態は捨てる(見ている場所とズームはそのまま)
	isPressing_ = false;
	isDragging_ = false;
	hoverNode_ = -1;
	tooltipLines_.clear();
	prevMouse_ = UIUtility::GetMousePosition();
}

void SkillTree::Update(int32_t cameraID)
{
	orthographic_ = Game::Camera::Getter::GetOrthoProjectionMatrix(cameraID);

	RefreshNodes();
	UpdateStatuses();
	UpdateInput();
	UpdateTooltip();

	// ツリーの行列
	view_->Update(nodes_, looks_, hoverNode_);

	// レベルの文字
	if (miningGauge_)
	{
		levelText_ = std::to_string(miningGauge_->GetLevel());
		levelTextPos_ = GetDigitTextPosition(levelText_, GetLength(Length::LevelCharSize), GetCenter(GetPart(Part::LevelText).data));
	}

	// 静的スプライトの更新
	UpdateStaticRenderObject(orthographic_);
}

void SkillTree::Draw(int32_t rt_ID)
{
	// ツリーを専用のレンダーテクスチャに描く
	view_->Draw();

	// 背景とツリー(TreeAreaの絵がツリーのレンダーテクスチャになっている)
	DrawStaticRenderObject(rt_ID);

	// レベル
	if (miningGauge_ && !levelText_.empty())
	{
		DrawOutlinedString(rt_ID, levelText_, GetLength(Length::LevelCharSize), levelTextPos_, levelColor_, GetLength(Length::LevelOutlineWidth));
	}

	// ツールチップ(一番手前)
	if (!tooltipLines_.empty())
	{
		DrawRenderObject(rt_ID, tooltipBack_);

		const Vector2 charSize = GetLength(Length::TooltipCharSize);
		Vector2 pos = tooltipLeftTopPos_ + GetLength(Length::TooltipPadding);
		for (const TooltipLine& line : tooltipLines_)
		{
			if (!line.text.empty())
			{
				UIUtility::DrawString(rt_ID, line.text, charSize, pos, line.color);
			}
			pos.y += charSize.y * kTooltipLineSpacing;
		}
	}
}

void SkillTree::DrawImGui()
{
	ImGui::Begin("SkillTree");
	if (ImGui::Button("UIデータを読み直す"))
	{
		BuildLayout();
	}
	ImGui::SameLine();
	if (ImGui::Button("表示を戻す"))
	{
		view_->ResetView(nodes_);
	}
	ImGui::Text("ズーム: %.2f  中心: (%.2f%%, %.2f%%)", view_->GetZoom(), view_->GetCenter().x * 100.0f, view_->GetCenter().y * 100.0f);
	ImGui::Text("カーソルのノード: %d", hoverNode_ >= 0 ? nodes_[hoverNode_].id : -1);
	ImGui::End();
}

void SkillTree::BuildLayout()
{
	// sprites_にJsonのデータを入れてrenderObjectを生成する
	BuildSprites(UIElementType::SkillTree);
	// Partで分類しlabelIndex順に並べたarrayを生成する
	parts_ = FindParts<Part>();
	lengths_ = UIUtility::GetLengths<Length>(UIElementType::SkillTree);

	// ツリーを映す場所と同じ大きさのレンダーテクスチャを作り、その場所の絵をツリーに差し替える
	ElementData& area = GetPart(Part::TreeArea).data;
	view_->BuildLayout(Vector2{ std::abs(area.sizeRate.x), std::abs(area.sizeRate.y) });
	area.textureID = view_->GetRenderTextureID();
}

ElementRenderData& SkillTree::GetPart(Part part, int32_t labelIndex)
{
	return GetSprite(parts_[static_cast<size_t>(part)][labelIndex]);
}

void SkillTree::RefreshNodes()
{
	const int32_t revision = App::Data::SkillTree::GetRevision();
	if (revision == nodesRevision_) return;

	const bool isFirst = (nodesRevision_ < 0);
	nodesRevision_ = revision;
	nodes_ = App::Data::SkillTree::GetNodes();
	hoverNode_ = -1;

	// 最初だけ、全体が見える位置にする
	if (isFirst)
	{
		view_->ResetView(nodes_);
	}
}

void SkillTree::UpdateStatuses()
{
	statuses_.resize(nodes_.size());
	looks_.resize(nodes_.size());
	for (size_t i = 0; i < nodes_.size(); ++i)
	{
		// 開放状況が無い(プレイヤーがいない)ときは全部開放済みとして見せる
		statuses_[i] = skillState_ ? skillState_->GetStatus(nodes_[i], miningGauge_, inventory_) : SkillNodeStatus::Unlocked;
		looks_[i] = ToLook(statuses_[i]);
	}
}

void SkillTree::UpdateInput()
{
	const Vector2 mouse = UIUtility::GetMousePosition();

	// タブを押したらインベントリへ
	if (Game::IO::Mouse::IsJustPressed(0) && nextUIMode_ && IsMouseOver(GetPart(Part::InventoryTab).data, mouse))
	{
		*nextUIMode_ = UIScreenType::Inventory;
		prevMouse_ = mouse;
		return;
	}

	const ElementData& area = GetPart(Part::TreeArea).data;

	// ツリーを映している四角の左上を0,0にした座標
	const Vector2 areaTopLeft = GetCenter(area) - view_->GetViewSize() * 0.5f;
	const Vector2 viewPos = mouse - areaTopLeft;
	const bool isInArea = IsMouseOver(area, mouse);

	// ホイールでズーム(カーソルの下の点は動かない)
	const int32_t wheel = Game::IO::Mouse::GetWheel();
	if (isInArea && wheel != 0)
	{
		view_->ZoomAt(viewPos, std::pow(kZoomStep, static_cast<float>(wheel) / 120.0f));
	}

	// 左ボタンを押した時点では、ドラッグかクリックかはまだ分からない
	if (isInArea && Game::IO::Mouse::IsJustPressed(0))
	{
		isPressing_ = true;
		isDragging_ = false;
		pressMouse_ = mouse;
	}

	// 押したまま一定以上動かしたらドラッグ
	if (isPressing_ && Game::IO::Mouse::IsHeld(0))
	{
		const Vector2 fromPress = UIUtility::ToPx(mouse - pressMouse_);
		const float threshold = UIUtility::ToPx(Vector2{ 0.0f, kDragThreshold }).y;
		if (!isDragging_ && fromPress.x * fromPress.x + fromPress.y * fromPress.y > threshold * threshold)
		{
			isDragging_ = true;
		}
		if (isDragging_)
		{
			view_->Pan(mouse - prevMouse_);
		}
	}
	view_->ClampCenter(nodes_, kPanMargin);

	// カーソルが乗っているノード(ドラッグ中は出さない)
	hoverNode_ = (isInArea && !isDragging_) ? view_->PickNode(nodes_, view_->ViewToTree(viewPos)) : -1;

	// 離したとき動かしていなければクリック
	if (isPressing_ && Game::IO::Mouse::IsJustReleased(0))
	{
		if (!isDragging_ && hoverNode_ >= 0)
		{
			OnClickNode(hoverNode_);
		}
		isPressing_ = false;
		isDragging_ = false;
	}
	// ウィンドウの外で離した場合など
	if (!Game::IO::Mouse::IsHeld(0) && !Game::IO::Mouse::IsJustReleased(0))
	{
		isPressing_ = false;
		isDragging_ = false;
	}

	prevMouse_ = mouse;
}

void SkillTree::UpdateTooltip()
{
	tooltipLines_.clear();
	if (hoverNode_ < 0 || hoverNode_ >= static_cast<int32_t>(nodes_.size())) return;

	const SkillNodeData& node = nodes_[hoverNode_];
	const SkillNodeStatus status = statuses_[hoverNode_];

	if (status == SkillNodeStatus::Locked)
	{
		// さらに先のノードは中身を見せない
		tooltipLines_.push_back({ "???", kTitleColor });
		tooltipLines_.push_back({ "前のスキルを開放すると分かる", kSubColor });
	}
	else
	{
		// 名前
		tooltipLines_.push_back({ node.name, kTitleColor });

		// 説明(\nで改行)
		size_t start = 0;
		while (start <= node.description.size() && !node.description.empty())
		{
			const size_t end = node.description.find('\n', start);
			tooltipLines_.push_back({ node.description.substr(start, end == std::string::npos ? std::string::npos : end - start), kTextColor });
			if (end == std::string::npos) break;
			start = end + 1;
		}

		// 効果
		const std::string effect = MakeSkillEffectText(node.effectType, node.effectValue);
		if (!effect.empty())
		{
			tooltipLines_.push_back({ effect, kEffectColor });
		}

		if (status == SkillNodeStatus::Unlocked)
		{
			tooltipLines_.push_back({ "開放済み", kSubColor });
		}
		else
		{
			// レベル
			if (node.levelCost > 0)
			{
				const bool isEnough = !miningGauge_ || miningGauge_->GetLevel() >= node.levelCost;
				tooltipLines_.push_back({ "必要レベル " + std::to_string(node.levelCost), isEnough ? kTextColor : kShortColor });
			}
			// 素材(名前は今のところItemIDの名前)
			for (const SkillCostItem& cost : node.itemCosts)
			{
				const uint32_t have = inventory_ ? inventory_->CountItem(cost.id) : 0;
				const std::string text = std::string(magic_enum::enum_name(cost.id)) + " x" + std::to_string(cost.count) + " (所持 " + std::to_string(have) + ")";
				tooltipLines_.push_back({ text, have >= cost.count ? kTextColor : kShortColor });
			}

			if (status == SkillNodeStatus::Unlockable)
			{
				tooltipLines_.push_back({ "クリックで開放", kEffectColor });
			}
			else
			{
				tooltipLines_.push_back({ "レベルか素材が足りない", kShortColor });
			}
		}
	}

	// 大きさを測る
	const Vector2 charSize = GetLength(Length::TooltipCharSize);
	float width = 0.0f;
	for (const TooltipLine& line : tooltipLines_)
	{
		if (line.text.empty()) continue;
		width = std::max(width, UIUtility::MeasureString(line.text, charSize).x);
	}
	const float lineHeight = charSize.y * kTooltipLineSpacing;
	const Vector2 size = Vector2{ width, lineHeight * static_cast<float>(tooltipLines_.size()) } + GetLength(Length::TooltipPadding) * 2.0f;

	// カーソルの右下に置く。画面からはみ出るなら反対側へ
	const Vector2 mouse = UIUtility::GetMousePosition();
	const Vector2 cursorOffset = GetLength(Length::TooltipCursorOffset);
	Vector2 pos = mouse + cursorOffset;
	if (pos.x + size.x > 1.0f) pos.x = mouse.x - cursorOffset.x - size.x;
	if (pos.y + size.y > 1.0f) pos.y = 1.0f - size.y;
	pos.x = std::max(pos.x, 0.0f);
	pos.y = std::max(pos.y, 0.0f);
	tooltipLeftTopPos_ = pos;

	UpdateMatrix(tooltipBack_, size, Vector3{ 0.0f, 0.0f, 0.0f }, pos + size * 0.5f, orthographic_);
}

void SkillTree::OnClickNode(int32_t nodeIndex)
{
	if (nodeIndex < 0 || nodeIndex >= static_cast<int32_t>(nodes_.size())) return;

	// 開放できないときは何もしない(失敗の音などは後で)
	if (statuses_[nodeIndex] != SkillNodeStatus::Unlockable) return;
	if (!eventBus_) return;

	// 支払いと開放はプレイヤーがやる(UIは頼むだけ)
	Event event;
	event.type = EventType::SkillUnlockRequested;
	event.data = nodes_[nodeIndex].id;
	eventBus_->Notify(event);
}