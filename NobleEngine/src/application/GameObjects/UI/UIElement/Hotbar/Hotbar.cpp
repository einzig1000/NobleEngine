#include "Hotbar.h"
#include <GameObjects/Character/ItemInventory/ItemInventory.h>
#include <GameObjects/UI/ItemIcon/ItemIconManager.h>
#include <GameObjects/UI/UIUtility.h>

Hotbar::Hotbar()
{
	BuildLayout();

	// 動的スプライト
	icons_.resize(static_cast<size_t>(ItemInventory::kHotbarSlotCount));

	countTextOffset_ = { 0.0f, 0.0f };
}

Hotbar::~Hotbar()
{}

void Hotbar::Initialize()
{}

void Hotbar::Update(int32_t cameraID)
{
	orthographic_ = Game::Camera::Getter::GetOrthoProjectionMatrix(cameraID);

	// ホットバーのアイコン
	if (inventory_)
	{
		for (int32_t i = 0; i < ItemInventory::kHotbarSlotCount; ++i)
		{
			const ElementRenderData& slot = GetPart(Part::Slots, i);

			icons_[i].data.textureID = -1;
			if (!iconManager_ || inventory_->GetInventorySlot(i).itemID == ItemID::MAX) continue;

			// アイコン(モデルから作ったアイコン)
			icons_[i].data.textureID = iconManager_->GetIcon(inventory_->GetInventorySlot(i).itemID);
			UpdateMatrix(icons_[i], GetLength(Length::IconSize), slot.data.rotate, GetCenter(slot.data), orthographic_);
		}
	}

	// 静的スプライトの更新
	UpdateStaticRenderObject(orthographic_);
}

void Hotbar::Draw(int32_t rt_ID)
{
	// 静的スプライトの描画
	DrawStaticRenderObject(rt_ID);

	if (inventory_)
	{
		// アイコン
		for (ElementRenderData& icon : icons_)
		{
			if (icon.data.textureID < 0) continue;

			DrawRenderObject(rt_ID, icon);
		}

		// 個数
		for (int32_t i = 0; i < ItemInventory::kHotbarSlotCount; ++i)
		{
			const InventorySlot& item = inventory_->GetInventorySlot(i);
			const ElementRenderData& slot = GetPart(Part::Slots, i);
			if (item.itemID == ItemID::MAX || item.count <= 1) continue;

			UIUtility::DrawString(rt_ID, std::to_string(item.count), GetLength(Length::CountCharSize), GetCenter(slot.data) + countTextOffset_, Vector4{ 0.0f, 0.0f, 0.0f, 1.0f });
		}
	}
}

void Hotbar::BuildLayout()
{
	BuildSprites(UIElementType::Hotbar);
	parts_ = FindParts<Part>({ { Part::Slots, ItemInventory::kHotbarSlotCount } });
	lengths_ = UIUtility::GetLengths<Length>(UIElementType::Hotbar);
}

void Hotbar::DrawImGui()
{
	ImGui::Begin("Hotbar");
	if (ImGui::Button("UIデータを読み直す"))
	{
		BuildLayout();
	}
	ImGui::End();
}



ElementRenderData& Hotbar::GetPart(Part part, int32_t labelIndex)
{
	return GetSprite(parts_[static_cast<size_t>(part)][labelIndex]);
}
