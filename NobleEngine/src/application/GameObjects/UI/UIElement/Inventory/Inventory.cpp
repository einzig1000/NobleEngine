#include "Inventory.h"
#include <GameObjects/Character/ItemInventory/ItemInventory.h>
#include <GameObjects/Character/MiningPointGauge/MiningPointGauge.h>
#include <GameObjects/UI/ItemIcon/ItemIconManager.h>
#include <System/EventBus/EventBus.h>
#include <App.h>
#include <algorithm>

namespace
{
	// スロットの中身が道具ならその情報を返す。道具以外・空ならnullptr
	const ItemInfo* GetToolInfo(const InventorySlot& slot)
	{
		if (slot.itemID == ItemID::MAX) return nullptr;
		const ItemInfo* info = App::Data::Item::Get(slot.itemID);
		if (!info || info->genre != ItemGenre::Tool) return nullptr;
		return info;
	}

}

Inventory::Inventory()
{
	BuildLayout();

	// 動的スプライト
	inventoryIcons_.resize(static_cast<size_t>(ItemInventory::kSlotCount));
	accessoryIcons_.resize(static_cast<size_t>(ItemInventory::kMaxAccessoryCount));

	// テキストオフセット
	countTextOffset_ = { 0.0f, 0.0f };
}


Inventory::~Inventory()
{}

void Inventory::Initialize()
{
	selectedSlot_ = -1;
}

void Inventory::Update(int32_t cameraID)
{
	orthographic_ = Game::Camera::Getter::GetOrthoProjectionMatrix(cameraID);
	
	// 採掘ptゲージとレベル
	if (miningGauge_)
	{
		// 塗りの幅を割合に合わせる
		ElementRenderData& gauge = GetPart(Part::GaugeFill);
		const float ratio = std::clamp(miningGauge_->GetGaugeRatio(), 0.0f, 1.0f);
		gauge.data.sizeRate = Vector2{ gaugeFullSize_.x * ratio, gaugeFullSize_.y };
		gauge.color = gaugeFillColor_;
		UpdateMatrix(gauge, orthographic_);

		// レベルの文字
		levelText_ = std::to_string(miningGauge_->GetLevel());
		levelTextPos_ = GetDigitTextPosition(levelText_, GetLength(Length::LevelCharSize), GetCenter(GetPart(Part::LevelText).data));
	}

	// 持ち物のアイコン
	if (inventory_)
	{
		// 動的スプライトの更新
		for (int32_t i = 0; i < ItemInventory::kSlotCount; ++i)
		{
			const ElementRenderData& slot = GetInventorySlotSprite(i);

			inventoryIcons_[i].data.textureID = -1;
			if (!iconManager_ || inventory_->GetInventorySlot(i).itemID == ItemID::MAX) continue;

			// アイコン(モデルから作ったアイコン)
			inventoryIcons_[i].data.textureID = iconManager_->GetIcon(inventory_->GetInventorySlot(i).itemID);
			UpdateMatrix(inventoryIcons_[i], GetLength(Length::IconSize), slot.data.rotate, GetCenter(slot.data), orthographic_);
		}
		for (int32_t i = 0; i < static_cast<int32_t>(ItemInventory::kMaxAccessoryCount); ++i)
		{
			const ElementRenderData& slot = GetPart(Part::AccessorySlots, i);

			accessoryIcons_[i].data.textureID = -1;
			if (!iconManager_ || inventory_->GetAccessorySlot(i).itemID == ItemID::MAX) continue;

			// アイコン(モデルから作ったアイコン)
			accessoryIcons_[i].data.textureID = iconManager_->GetIcon(inventory_->GetAccessorySlot(i).itemID);
			UpdateMatrix(accessoryIcons_[i], GetLength(Length::IconSize), slot.data.rotate, GetCenter(slot.data), orthographic_);
		}


		// クリック(スロットの選択)
		HandleClick();
	}

	// タブのクリック(スキルツリーへ)
	HandleTabClick();

	// 静的スプライトの更新
	UpdateStaticRenderObject(orthographic_);
}

void Inventory::Draw(int32_t rt_ID)
{
	// 静的スプライトの描画
	DrawStaticRenderObject(rt_ID);

	if (inventory_)
	{
		// 動的スプライトの描画

		// アイコン
		for (ElementRenderData& icon : inventoryIcons_)
		{
			DrawRenderObject(rt_ID, icon);
		}
		for (ElementRenderData& icon : accessoryIcons_)
		{
			DrawRenderObject(rt_ID, icon);
		}

		// 個数
		for (int32_t i = 0; i < ItemInventory::kSlotCount; ++i)
		{
			const InventorySlot& item = inventory_->GetInventorySlot(i);
			const ElementRenderData& slot = GetInventorySlotSprite(i);
			if (item.itemID == ItemID::MAX || item.count <= 1) continue;

			UIUtility::DrawString(rt_ID, std::to_string(item.count), GetLength(Length::CountCharSize), GetCenter(slot.data) + countTextOffset_, Vector4{ 0.0f, 0.0f, 0.0f, 1.0f });
		}
	}

	// レベル
	if (miningGauge_ && !levelText_.empty())
	{
		DrawOutlinedString(rt_ID, levelText_, GetLength(Length::LevelCharSize), levelTextPos_, gaugeFillColor_, GetLength(Length::LevelOutlineWidth));
	}
}

void Inventory::DrawImGui()
{
	ImGui::Begin("Inventory");
	if (ImGui::Button("UIデータを読み直す"))
	{
		BuildLayout();
	}
	ImGui::Text("選んでいるスロット: %d", selectedSlot_);
	UIUtility::DragRate("countTextOffset_", countTextOffset_);
	ImGui::End();
}

void Inventory::BuildLayout()
{
	// sprites_にJsonのデータを入れてrenderObjectを生成する
	BuildSprites(UIElementType::Inventory);
	// Partで分類しlabelIndex順に並べたarrayを生成する
	parts_ = FindParts<Part>({
		{ Part::MainSlots, ItemInventory::kSlotCount - ItemInventory::kHotbarSlotCount },
		{ Part::HotbarSlots, ItemInventory::kHotbarSlotCount },
		{ Part::AccessorySlots, static_cast<int32_t>(ItemInventory::kMaxAccessoryCount) } });
	lengths_ = UIUtility::GetLengths<Length>(UIElementType::Inventory);

	// ゲージの塗りは、JsonのsizeRateを満タンの大きさとして覚えておく
	gaugeFullSize_ = GetPart(Part::GaugeFill).data.sizeRate;
}

ElementRenderData& Inventory::GetPart(Part part, int32_t labelIndex)
{
	return GetSprite(parts_[static_cast<size_t>(part)][labelIndex]);
}

ElementRenderData& Inventory::GetInventorySlotSprite(int32_t index)
{
	// ホットバー段のスロットは、labelIndex 0〜8 = インベントリの0〜8番
	if (index < ItemInventory::kHotbarSlotCount)
	{
		return GetPart(Part::HotbarSlots, index);
	}
	// メイン3段のスロットは、labelIndex 0〜26 = インベントリの9〜35番
	return GetPart(Part::MainSlots, index - ItemInventory::kHotbarSlotCount);
}

void Inventory::HandleClick()
{
	if (!Game::IO::Mouse::IsJustPressed(0)) return;

	// スロットをクリックしたら、道具なら選ぶ。道具以外・空なら選択を外す
	for (int32_t i = 0; i < ItemInventory::kSlotCount; ++i)
	{
		const ElementRenderData& slot = GetInventorySlotSprite(i);
		if (!IsMouseOver(slot.data, UIUtility::GetMousePosition())) continue;

		selectedSlot_ = GetToolInfo(inventory_->GetInventorySlot(i)) ? i : -1;
		return;
	}
}

void Inventory::HandleTabClick()
{
	if (!Game::IO::Mouse::IsJustPressed(0) || !nextUIMode_) return;

	if (IsMouseOver(GetPart(Part::SkillTreeTab).data, UIUtility::GetMousePosition()))
	{
		*nextUIMode_ = UIScreenType::SkillTree;
	}
}
