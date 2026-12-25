#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <vector>
#include <memory>

/// <summary>
/// アイテムのアイコンを、モデルをレンダーテクスチャに描いて作る
/// UIが初めてそのアイテムのアイコンを頼んだときに作る
/// </summary>
class ItemIconManager
{
public:
	ItemIconManager();
	~ItemIconManager();

	// アイコンの絵のrt_IDを取得。まだ無ければ作る
	int32_t GetIcon(ItemID id);
	// 描く必要のあるアイコンを描く。UIを描く前に毎フレーム呼ぶ
	void Draw();
	
	// アイコン用のRenderObjectを作る(ItemEditorのプレビューでも使う)
	static std::unique_ptr<RenderObject> CreateRenderObject();
	// アイテム1つを、アイコンのカメラで指定のレンダーテクスチャに描く(ItemEditorのプレビューでも使う)
	static void DrawItem(RenderObject& renderObject, const ItemInfo& info, int32_t renderTextureID);

private:

	// アイコン1つ分
	struct Icon
	{
		// 絵を描き込むレンダーテクスチャ
		int32_t renderTextureID = -1;
		// まだ描いていないか
		bool needsDraw = false;
	};


	// モデルが画面に収まるようにカメラを置いてビュープロジェクション行列を作る
	static Matrix4x4 MakeViewProjection(const ItemInfo& info, const ModelData& model);

	// icons_[アイテム]
	std::array<Icon, static_cast<size_t>(ItemID::MAX)> icons_;
	// 描くときに使う(全アイコンで使い回す)
	std::unique_ptr<RenderObject> renderObject_;
};
