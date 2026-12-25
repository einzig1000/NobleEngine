#pragma once
#include <Game.h>
#include <externals/MagicEnum/magic_enum.hpp>
#include <GameObjects/UI/UIData.h>
#include <GameObjects/UI/UIUtility.h>
#include <Utilities/Logger/Logger.h>
#include <array>
#include <string>
#include <map>
#include <vector>

class EventBus;
class ItemInventory;
class MiningPointGauge;
class ItemIconManager;
class SkillState;

class IUIElement
{
public:
	IUIElement() = default;
	virtual ~IUIElement() = default;
	// UI要素の初期化
	virtual void Initialize() = 0;
	// UI要素の更新
	virtual void Update(int32_t cameraID) = 0;
	// UI要素の描画
	virtual void Draw(int32_t rt_ID) = 0;

	virtual void DrawImGui() = 0;

	virtual void ReadEvents() {}

	virtual void SetEventBus(EventBus* eventBus) { eventBus_ = eventBus; }
	virtual void SetInventory(const ItemInventory* inventory) { inventory_ = inventory; }
	virtual void SetMiningGauge(const MiningPointGauge* miningGauge) { miningGauge_ = miningGauge; }
	virtual void SetIconManager(ItemIconManager* iconManager) { iconManager_ = iconManager; }
	virtual void SetNextUIMode(UIScreenType* nextUIMode) { nextUIMode_ = nextUIMode; }
	virtual void SetSkillState(const SkillState* skillState) { skillState_ = skillState; }

protected:

	// sprites_にJsonのデータを入れてrenderObjectを生成する
	void BuildSprites(UIElementType type);
	// Partで分類しlabelIndex順に並べたarrayを生成する
	template<typename PartEnum>
	std::array<std::vector<int32_t>, magic_enum::enum_count<PartEnum>()> FindParts(const std::map<PartEnum, int32_t>& counts = {})
	{
		std::array<std::vector<int32_t>, magic_enum::enum_count<PartEnum>()> result;

		for (PartEnum part : magic_enum::enum_values<PartEnum>())
		{
			const std::string name(magic_enum::enum_name(part));
			const auto it = counts.find(part);
			const int32_t count = (it != counts.end()) ? it->second : 1;

			// 必要な個数だけ席を作り、labelIndexの席にsprites_の要素番号を入れる
			std::vector<int32_t>& indices = result[static_cast<size_t>(part)];
			indices.assign(count, -1);
			for (size_t i = 0; i < sprites_.size(); ++i)
			{
				if (sprites_[i].data.label != name) continue;

				const int32_t labelIndex = sprites_[i].data.labelIndex;
				if (labelIndex < 0 || labelIndex >= count)
				{
					Logger::Error("%s の labelIndex %d は範囲外です(0〜%d)", name, labelIndex, count - 1);
					continue;
				}
				if (indices[labelIndex] >= 0)
				{
					Logger::Error("%s の %d 番が重複しています", name, labelIndex);
					continue;
				}
				indices[labelIndex] = static_cast<int32_t>(i);
			}

			// 空いている席には何も描かれないスプライトを入れておく
			for (int32_t k = 0; k < count; ++k)
			{
				if (indices[k] >= 0) continue;

				Logger::Error("UIConfig.json に %s の %d 番がありません", name, k);
				indices[k] = static_cast<int32_t>(sprites_.size());
				sprites_.emplace_back();
			}
		}
		return result;
	}
	// FindPartsが返した番号のスプライト
	ElementRenderData& GetSprite(int32_t spriteIndex) { return sprites_[spriteIndex]; }

	// 静的スプライトの全更新
	void UpdateStaticRenderObject(const Matrix4x4& orthographic);
	// 静的スプライトの全描画
	void DrawStaticRenderObject(int32_t rt_ID);

	// スプライトの描画
	void DrawRenderObject(int32_t rt_ID, ElementRenderData& renderData);


	// 大きさ・回転・中心から行列を作る(大きさと中心は割合)
	void UpdateMatrix(ElementRenderData& sprite, const Vector2& size, const Vector3& rotate, const Vector2& center, const Matrix4x4& orthographic);
	// sprite.dataの中身から行列を作る
	void UpdateMatrix(ElementRenderData& sprite, const Matrix4x4& orthographic);

	// 描画したときの中心(割合)
	Vector2 GetCenter(const ElementData& data);
	// マウスが四角の中にあるか
	bool IsMouseOver(const ElementData& data, const Vector2& mouse);

	// 数字の文字列を、centerが数字の中心になるように置いたときの左上(DotGothic16用)
	Vector2 GetDigitTextPosition(const std::string& text, const Vector2& charSize, const Vector2& center);
	// 黒で上下左右にずらして縁取りしてから本体を描く(DrawStringを5回呼ぶ)
	void DrawOutlinedString(int32_t rt_ID, const std::string& text, const Vector2& charSize, const Vector2& pos, const Vector4& color, const Vector2& outlineWidth);



protected:

	EventBus* eventBus_ = nullptr;
	UIScreenType* nextUIMode_ = nullptr;

	const MiningPointGauge* miningGauge_ = nullptr;
	const ItemInventory* inventory_ = nullptr;
	ItemIconManager* iconManager_ = nullptr;
	const SkillState* skillState_ = nullptr;

private:

	// UIConfig.json から作ったスプライト(並び順 = 描画順)
	std::vector<ElementRenderData> sprites_;
};
