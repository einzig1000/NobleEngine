#include <GameObjects/UI/UIElement/IUIElement.h>
#include <App.h>
#include <cmath>

namespace
{
	// DotGothic16で行の上端から数字の縦の中心までの割合
	// (ascent 1160 - 数字の中心の高さ (787 - 28) / 2) / (ascent - descent = 1448)
	constexpr float kDigitCenterRatio = (1160.0f - (787.0f - 28.0f) * 0.5f) / 1448.0f;


	// 大きさ・回転・中心からworldを作る(大きさと中心は割合)
	Matrix4x4 MakeWorldMatrix(const Vector2& size, const Vector3& rotate, const Vector2& center)
	{
		// 割合のまま回すと形が変わるので先にpxに直す
		const Vector2 sizePx = UIUtility::ToPx(size);
		const Vector2 centerPx = UIUtility::ToPx(center);

		// 板ポリは-1〜1なので半分の大きさを掛ける
		return Matrix4x4::MakeAffineMatrix(Vector3{ sizePx.x * 0.5f, sizePx.y * 0.5f, 1.0f }, rotate, Vector3{ centerPx.x, centerPx.y, 0.0f });
	}
}

// sprites_にJsonのデータを入れてrenderObjectを生成する
void IUIElement::BuildSprites(UIElementType type)
{
	sprites_.clear();

	const UIElementConfig* config = App::Data::UI::Get(type);
	if (!config)
	{
		Logger::Error("UIデータがありません: %s", std::string(magic_enum::enum_name(type)).c_str());
		return;
	}

	sprites_.reserve(config->elements.size());
	for (const ElementData& data : config->elements)
	{
		ElementRenderData renderData;
		renderData.data = data;
		// 静的スプライトは動かないためworldはここで1回だけ作る
		renderData.world = MakeWorldMatrix(data.sizeRate, data.rotate, GetCenter(data));
		sprites_.push_back(std::move(renderData));
	}
}

// 静的スプライトの全更新
void IUIElement::UpdateStaticRenderObject(const Matrix4x4& orthographic)
{
	for (ElementRenderData& sprite : sprites_)
	{
		sprite.wvp = sprite.world * orthographic;
	}
}
// 静的スプライトの全描画
void IUIElement::DrawStaticRenderObject(int32_t rt_ID)
{
	for (ElementRenderData& sprite : sprites_)
	{
		DrawRenderObject(rt_ID, sprite);
	}
}
// スプライトの描画
void IUIElement::DrawRenderObject(int32_t rt_ID,  ElementRenderData& renderData)
{
	if (renderData.data.textureID < 0) return;

	renderData.renderObject.SetBRegisterData(0, ShaderType::VertexShader, &renderData.wvp);
	renderData.renderObject.SetBRegisterData(1, ShaderType::VertexShader, &renderData.world);
	renderData.renderObject.SetBRegisterData(0, ShaderType::PixelShader, &renderData.color);
	renderData.renderObject.SetBRegisterData(1, ShaderType::PixelShader, &renderData.data.textureID);
	renderData.renderObject.Draw(rt_ID, { renderData.data.textureID });
}

void IUIElement::UpdateMatrix(ElementRenderData& sprite, const Vector2& size, const Vector3& rotate, const Vector2& center, const Matrix4x4& orthographic)
{
	sprite.world = MakeWorldMatrix(size, rotate, center);
	sprite.wvp = sprite.world * orthographic;
}

void IUIElement::UpdateMatrix(ElementRenderData& sprite, const Matrix4x4& orthographic)
{
	UpdateMatrix(sprite, sprite.data.sizeRate, sprite.data.rotate, GetCenter(sprite.data), orthographic);
}

Vector2 IUIElement::GetCenter(const ElementData& data)
{
	// anchorの分だけ中心をずらす
	return Vector2{ data.translateRate.x + (0.5f - data.anchor.x) * data.sizeRate.x, data.translateRate.y + (0.5f - data.anchor.y) * data.sizeRate.y };
}

bool IUIElement::IsMouseOver(const ElementData& data, const Vector2& mouse)
{
	const Vector2 center = GetCenter(data);
	return std::abs(mouse.x - center.x) < std::abs(data.sizeRate.x) * 0.5f
		&& std::abs(mouse.y - center.y) < std::abs(data.sizeRate.y) * 0.5f;
}

Vector2 IUIElement::GetDigitTextPosition(const std::string& text, const Vector2& charSize, const Vector2& center)
{
	const Vector2 textSize = UIUtility::MeasureString(text, charSize);
	return Vector2{ center.x - textSize.x * 0.5f, center.y - charSize.y * kDigitCenterRatio };
}

void IUIElement::DrawOutlinedString(int32_t rt_ID, const std::string& text, const Vector2& charSize, const Vector2& pos, const Vector4& color, const Vector2& outlineWidth)
{
	const Vector4 outlineColor = Vector4{ 0.0f, 0.0f, 0.0f, 1.0f };
	const Vector2 outlineOffsets[] =
	{
		Vector2{ -outlineWidth.x, 0.0f },
		Vector2{ outlineWidth.x, 0.0f },
		Vector2{ 0.0f, -outlineWidth.y },
		Vector2{ 0.0f, outlineWidth.y },
	};
	for (const Vector2& offset : outlineOffsets)
	{
		UIUtility::DrawString(rt_ID, text, charSize, pos + offset, outlineColor);
	}
	UIUtility::DrawString(rt_ID, text, charSize, pos, color);
}
