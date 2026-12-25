#include "UIUtility.h"
#include <App.h>
#include <EngineDefinition/EngineConstexprs.h>
#include <Utilities/Logger/Logger.h>
#include <algorithm>
#include <cmath>


namespace UIUtility
{

	Vector2 ToPx(const Vector2& rate)
	{
		return Vector2{ rate.x * static_cast<float>(Constexprs::kRenderWidth), rate.y * static_cast<float>(Constexprs::kRenderHeight) };
	}

	Vector2int ToPxSize(const Vector2& rate)
	{
		const Vector2 px = ToPx(rate);
		return Vector2int{ std::max(static_cast<int32_t>(std::lround(px.x)), 1), std::max(static_cast<int32_t>(std::lround(px.y)), 1) };
	}

	Vector2 ToRate(const Vector2& px)
	{
		return Vector2{ px.x / static_cast<float>(Constexprs::kRenderWidth), px.y / static_cast<float>(Constexprs::kRenderHeight) };
	}

	Vector2 GetMousePosition()
	{
		return ToRate(Game::IO::Mouse::Get2DScreenPosition());
	}

	void DrawString(int32_t rt_ID, const std::string& text, const Vector2& charSize, const Vector2& pos, const Vector4& color)
	{
		Game::Asset::Font::DrawString(rt_ID, text, ToPxSize(charSize), ToPx(pos), color);
	}

	Vector2 MeasureString(const std::string& text, const Vector2& charSize)
	{
		return ToRate(Game::Asset::Font::MeasureJustTextureSize(text, ToPxSize(charSize), Vector2{ 0.0f, 0.0f }, 0.0f));
	}

	Vector2 GetLength(UIElementType type, std::string_view name)
	{
		const std::string key(name);
		if (const UIElementConfig* config = App::Data::UI::Get(type))
		{
			const auto it = config->lengths.find(key);
			if (it != config->lengths.end()) return it->second;
		}

		Logger::Error("UIConfig.jsonの%sのlengthsに%sがありません", std::string(magic_enum::enum_name(type)).c_str(), key.c_str());
		return Vector2{ 0.0f, 0.0f };
	}

	bool DragRate(const char* label, Vector2& rate)
	{
		Vector2 percent = rate * 100.0f;
		const bool changed = ImGui::DragFloat2(label, &percent.x, 0.05f, 0.0f, 0.0f, "%.2f%%");
		if (changed) rate = percent / 100.0f;

		const Vector2 px = ToPx(rate);
		ImGui::SameLine();
		ImGui::TextDisabled("%.1f x %.1f px", px.x, px.y);
		return changed;
	}

}
