#include "SkillTreeView.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <GameObjects/UI/UIUtility.h>

namespace
{
	// ノードの枠
	const std::string kFrameTexturePath = "assets/application/texture/UI/Inventory/Slot.png";
	// 線
	const std::string kLineTexturePath = "assets/engine/texture/white1x1.png";

	// 見え方ごとの色(枠・アイコン・そのノードに入ってくる線)
	struct LookColor
	{
		Vector4 frame;
		Vector4 icon;
		Vector4 line;
	};
	LookColor GetLookColor(SkillTreeView::NodeLook look)
	{
		switch (look)
		{
		case SkillTreeView::NodeLook::Unlocked:
			return { { 1.0f, 1.0f, 1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f, 1.0f } };
		case SkillTreeView::NodeLook::Affordable:
			return { { 1.0f, 0.85f, 0.35f, 1.0f }, { 0.45f, 0.45f, 0.45f, 1.0f }, { 0.6f, 0.6f, 0.6f, 1.0f } };
		case SkillTreeView::NodeLook::Available:
			return { { 0.6f, 0.6f, 0.6f, 1.0f }, { 0.45f, 0.45f, 0.45f, 1.0f }, { 0.6f, 0.6f, 0.6f, 1.0f } };
		case SkillTreeView::NodeLook::Silhouette:
		default:
			return { { 0.4f, 0.4f, 0.4f, 1.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.3f, 0.3f, 0.3f, 1.0f } };
		}
	}

	// カーソルが乗っているノードの大きさ
	constexpr float kHoverScale = 1.1f;
}

SkillTreeView::SkillTreeView()
{
	static int32_t instanceCount = 0;
	instanceNumber_ = instanceCount++;

	frameTextureID_ = Game::Asset::Texture::Load(kFrameTexturePath);
	lineTextureID_ = Game::Asset::Texture::Load(kLineTexturePath);
}

SkillTreeView::~SkillTreeView()
{}

void SkillTreeView::BuildLayout(const Vector2& viewSize)
{
	lengths_ = UIUtility::GetLengths<Length>(UIElementType::SkillTree);

	viewSize_ = viewSize;

	const Vector2int textureSize = UIUtility::ToPxSize(viewSize);
	if (rt_ID_ >= 0 && textureSize == renderTextureSize_) return;

	const std::string label = "SkillTreeView" + std::to_string(instanceNumber_) + "_" + std::to_string(textureSize.x) + "x" + std::to_string(textureSize.y);
	rt_ID_ = Game::Asset::RenderTexture::CreateRenderTexture(static_cast<uint32_t>(textureSize.x), static_cast<uint32_t>(textureSize.y), label);
	renderTextureSize_ = textureSize;
}

void SkillTreeView::Update(const std::vector<SkillNodeData>& nodes, const std::vector<NodeLook>& looks, int32_t hoverIndex)
{
	// 中心とズームから正射影を作る(この範囲の外は描かれない)
	const Vector2 viewCenter = UIUtility::ToPx(center_);
	const Vector2 viewHalf = UIUtility::ToPx(viewSize_) * (0.5f / zoom_);
	projection_ = Matrix4x4::MakeOrthographicMatrix(viewCenter.x - viewHalf.x, viewCenter.y - viewHalf.y, viewCenter.x + viewHalf.x, viewCenter.y + viewHalf.y, -300.0f, 300.0f);

	auto getLook = [&](size_t index)
		{
			return index < looks.size() ? looks[index] : NodeLook::Unlocked;
		};

	// 線(前提のノードからこのノードへ)
	lineCount_ = 0;
	const Vector2 lineWidth = UIUtility::ToPx(GetLength(Length::LineWidth));
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		for (int32_t parentID : nodes[i].parents)
		{
			// 前提のノードを探す(数十個なので毎回探す)
			const auto parent = std::find_if(nodes.begin(), nodes.end(), [&](const SkillNodeData& node) { return node.id == parentID; });
			if (parent == nodes.end()) continue;

			const Vector2 from = UIUtility::ToPx(parent->position);
			const Vector2 to = UIUtility::ToPx(nodes[i].position);
			const Vector2 diff = to - from;
			const float length = std::sqrt(diff.x * diff.x + diff.y * diff.y);
			if (length <= 0.0f) continue;

			// 太さは線に直角な向きで測る(横線なら縦の割合、縦線なら横の割合になる)
			const float width = std::hypot(diff.y * lineWidth.x, diff.x * lineWidth.y) / length;

			Reserve(lines_, lineCount_ + 1);
			SetQuad(lines_[lineCount_], (from + to) * 0.5f, Vector2{ length, width }, std::atan2(diff.y, diff.x), GetLookColor(getLook(i)).line, lineTextureID_);
			++lineCount_;
		}
	}

	// ノード(枠とアイコン)
	iconCount_ = 0;
	frameCount_ = 0;
	Reserve(frames_, nodes.size());
	Reserve(icons_, nodes.size());
	const Vector2 nodeSize = UIUtility::ToPx(GetLength(Length::NodeSize));
	const Vector2 iconSize = UIUtility::ToPx(GetLength(Length::NodeIconSize));
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		const LookColor color = GetLookColor(getLook(i));
		const float scale = (static_cast<int32_t>(i) == hoverIndex) ? kHoverScale : 1.0f;
		const Vector2 position = UIUtility::ToPx(nodes[i].position);

		SetQuad(frames_[frameCount_], position, nodeSize * scale, 0.0f, color.frame, frameTextureID_);
		++frameCount_;

		if (nodes[i].iconTextureID < 0) continue;
		SetQuad(icons_[iconCount_], position, iconSize * scale, 0.0f, color.icon, nodes[i].iconTextureID);
		++iconCount_;
	}
}

void SkillTreeView::Draw()
{
	if (rt_ID_ < 0) return;

	for (size_t i = 0; i < lineCount_; ++i) DrawQuad(lines_[i]);
	for (size_t i = 0; i < frameCount_; ++i) DrawQuad(frames_[i]);
	for (size_t i = 0; i < iconCount_; ++i) DrawQuad(icons_[i]);
}

Vector2 SkillTreeView::ViewToTree(const Vector2& viewPos) const
{
	return center_ + (viewPos - viewSize_ * 0.5f) / zoom_;
}

Vector2 SkillTreeView::TreeToView(const Vector2& treePos) const
{
	return (treePos - center_) * zoom_ + viewSize_ * 0.5f;
}

void SkillTreeView::ZoomAt(const Vector2& viewPos, float rate)
{
	// カーソルの下にあるツリー上の点が、ズームした後も同じ場所に来るように中心をずらす
	const Vector2 treePos = ViewToTree(viewPos);
	zoom_ = std::clamp(zoom_ * rate, kMinZoom, kMaxZoom);
	center_ = treePos - (viewPos - viewSize_ * 0.5f) / zoom_;
}

void SkillTreeView::Pan(const Vector2& viewDelta)
{
	// マウスを右に動かしたら、ツリーも右に動く(=見ている場所は左へ)
	center_ -= viewDelta / zoom_;
}

void SkillTreeView::ClampCenter(const std::vector<SkillNodeData>& nodes, const Vector2& margin)
{
	if (nodes.empty()) return;

	Vector2 minPos = { FLT_MAX, FLT_MAX };
	Vector2 maxPos = { -FLT_MAX, -FLT_MAX };
	for (const SkillNodeData& node : nodes)
	{
		minPos.x = std::min(minPos.x, node.position.x);
		minPos.y = std::min(minPos.y, node.position.y);
		maxPos.x = std::max(maxPos.x, node.position.x);
		maxPos.y = std::max(maxPos.y, node.position.y);
	}
	center_.x = std::clamp(center_.x, minPos.x - margin.x, maxPos.x + margin.x);
	center_.y = std::clamp(center_.y, minPos.y - margin.y, maxPos.y + margin.y);
}

void SkillTreeView::ResetView(const std::vector<SkillNodeData>& nodes)
{
	zoom_ = 1.0f;
	center_ = Vector2{ 0.0f, 0.0f };
	if (nodes.empty()) return;

	Vector2 minPos = { FLT_MAX, FLT_MAX };
	Vector2 maxPos = { -FLT_MAX, -FLT_MAX };
	for (const SkillNodeData& node : nodes)
	{
		minPos.x = std::min(minPos.x, node.position.x);
		minPos.y = std::min(minPos.y, node.position.y);
		maxPos.x = std::max(maxPos.x, node.position.x);
		maxPos.y = std::max(maxPos.y, node.position.y);
	}
	center_ = (minPos + maxPos) * 0.5f;
}

int32_t SkillTreeView::PickNode(const std::vector<SkillNodeData>& nodes, const Vector2& treePos) const
{
	// 後ろ(手前に描かれる方)から探す
	const Vector2 half = GetLength(Length::NodeSize) * 0.5f;
	for (int32_t i = static_cast<int32_t>(nodes.size()) - 1; i >= 0; --i)
	{
		const Vector2& pos = nodes[i].position;
		if (std::abs(treePos.x - pos.x) <= half.x && std::abs(treePos.y - pos.y) <= half.y)
		{
			return i;
		}
	}
	return -1;
}

void SkillTreeView::Reserve(std::vector<ElementRenderData>& pool, size_t count)
{
	if (pool.size() < count) pool.resize(count);
}

void SkillTreeView::SetQuad(ElementRenderData& quad, const Vector2& center, const Vector2& size, float rotateZ, const Vector4& color, int32_t textureID) const
{
	const Vector3 scale = Vector3{ size.x * 0.5f, size.y * 0.5f, 1.0f };
	quad.world = Matrix4x4::MakeAffineMatrix(scale, Vector3{ 0.0f, 0.0f, rotateZ }, Vector3{ center.x, center.y, 0.0f });
	quad.wvp = quad.world * projection_;
	quad.color = color;
	quad.data.textureID = textureID;
}

void SkillTreeView::DrawQuad(ElementRenderData& quad)
{
	if (quad.data.textureID < 0) return;

	quad.renderObject.SetBRegisterData(0, ShaderType::VertexShader, &quad.wvp);
	quad.renderObject.SetBRegisterData(1, ShaderType::VertexShader, &quad.world);
	quad.renderObject.SetBRegisterData(0, ShaderType::PixelShader, &quad.color);
	quad.renderObject.SetBRegisterData(1, ShaderType::PixelShader, &quad.data.textureID);
	quad.renderObject.Draw(rt_ID_, { quad.data.textureID });
}
