#pragma once
#include <Game.h>
#include <externals/MagicEnum/magic_enum.hpp>
#include <array>
#include <string>
#include <string_view>

enum class UIElementType;

// UIの位置と長さは全部画面に対する割合で持つ(横は幅、縦は高さに対して0.0〜1.0)
// 割合とpxを変換するのはここだけにする
namespace UIUtility
{
	// 割合からpx 小数上等
	Vector2 ToPx(const Vector2& rate);
	// 割合から整数のpx。整数感謝 文字とレンダーテクスチャの大きさ用
	Vector2int ToPxSize(const Vector2& rate);
	// pxから割合
	Vector2 ToRate(const Vector2& px);

	// マウスの位置(割合)
	Vector2 GetMousePosition();

	// 文字を描く(大きさと位置は割合)
	void DrawString(int32_t rt_ID, const std::string& text, const Vector2& charSize, const Vector2& pos, const Vector4& color);
	// 文字を描いたときの大きさ(割合)
	Vector2 MeasureString(const std::string& text, const Vector2& charSize);

	// UIConfig.jsonのlengthsから1つ取る
	Vector2 GetLength(UIElementType type, std::string_view name);
	// LengthEnumの順に並べて取る
	template<typename LengthEnum>
	std::array<Vector2, magic_enum::enum_count<LengthEnum>()> GetLengths(UIElementType type)
	{
		std::array<Vector2, magic_enum::enum_count<LengthEnum>()> result;
		for (LengthEnum length : magic_enum::enum_values<LengthEnum>())
		{
			result[static_cast<size_t>(length)] = GetLength(type, magic_enum::enum_name(length));
		}
		return result;
	}

	// エディタ用。割合を%で編集し、横に今の描画解像度でのpxを出す
	bool DragRate(const char* label, Vector2& rate);
}
