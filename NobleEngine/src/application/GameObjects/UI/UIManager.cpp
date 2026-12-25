#include "UIManager.h"
#include "ItemIcon/ItemIconManager.h"

#include "UIScreen/PlayingScreen/PlayingScreen.h"
#include "UIScreen/InventoryScreen/InventoryScreen.h"
#include "UIScreen/CraftScreen/CraftScreen.h"
#include "UIScreen/PauseScreen/PauseScreen.h"
#include "UIScreen/MiningModeScreen/MiningModeScreen.h"
#include "UIScreen/EmptyScreen/EmptyScreen.h"
#include "UIScreen/SkillTreeScreen/SkillTreeScreen.h"

#include "UIElement/Craft/Craft.h"
#include "UIElement/Hotbar/Hotbar.h"
#include "UIElement/Inventory/Inventory.h"
#include "UIElement/Pause/Pause.h"
#include "UIElement/MiningMode/MiningMode.h"
#include "UIElement/MiningPointGauge/MiningPointGaugeUI.h"
#include "UIElement/SkillTree/SkillTree.h"
#include "UIElement/ControlsGuide/ControlsGuide.h"
#include "UIElement/StarMiningProgress/StarMiningProgress.h"


UIManager::UIManager()
{
	iconManager_ = std::make_unique<ItemIconManager>();


	elements_.resize(static_cast<size_t>(UIElementType::MAX));
	elements_[static_cast<size_t>(UIElementType::Inventory)] = std::make_unique<Inventory>();
	elements_[static_cast<size_t>(UIElementType::Craft)] = std::make_unique<Craft>();
	elements_[static_cast<size_t>(UIElementType::Pause)] = std::make_unique<Pause>();
	elements_[static_cast<size_t>(UIElementType::Hotbar)] = std::make_unique<Hotbar>();
	elements_[static_cast<size_t>(UIElementType::MiningMode)] = std::make_unique<MiningMode>();
	elements_[static_cast<size_t>(UIElementType::MiningPointGauge)] = std::make_unique<MiningPointGaugeUI>();
	elements_[static_cast<size_t>(UIElementType::SkillTree)] = std::make_unique<SkillTree>();
	elements_[static_cast<size_t>(UIElementType::ControlsGuide)] = std::make_unique<ControlsGuide>();
	elements_[static_cast<size_t>(UIElementType::StarMiningProgress)] = std::make_unique<StarMiningProgress>();



	screens_.resize(static_cast<size_t>(UIScreenType::MAX));
	screens_[static_cast<size_t>(UIScreenType::Playing)] = std::make_unique<PlayingScreen>();
	screens_[static_cast<size_t>(UIScreenType::Inventory)] = std::make_unique<InventoryScreen>();
	screens_[static_cast<size_t>(UIScreenType::Crafting)] = std::make_unique<CraftScreen>();
	screens_[static_cast<size_t>(UIScreenType::Pause)] = std::make_unique<PauseScreen>();
	screens_[static_cast<size_t>(UIScreenType::MiningMode)] = std::make_unique<MiningModeScreen>();
	screens_[static_cast<size_t>(UIScreenType::EmptyScreen)] = std::make_unique<EmptyScreen>();
	screens_[static_cast<size_t>(UIScreenType::SkillTree)] = std::make_unique<SkillTreeScreen>();

	for (size_t i = 0; i < screens_.size(); ++i)
	{
		const auto& requiredElements = screens_[i]->GetRequiredElements();
		for (const auto& elementType : requiredElements)
		{
			screens_[i]->AddElement(elements_[static_cast<size_t>(elementType)].get());
		}
	}

	for (const auto& element : elements_)
	{
		element->SetIconManager(iconManager_.get());
	}
}

void UIManager::SetEventBus(EventBus* eventBus)
{
	eventBus_ = eventBus;

	for (const auto& element : elements_)
	{
		element->SetEventBus(eventBus_);
	}

	for (const auto& screen : screens_)
	{
		screen->SetEventBus(eventBus_);
	}
}

void UIManager::SetInventory(const ItemInventory* inventory)
{
	elements_[static_cast<size_t>(UIElementType::Hotbar)]->SetInventory(inventory);
	elements_[static_cast<size_t>(UIElementType::Inventory)]->SetInventory(inventory);
	elements_[static_cast<size_t>(UIElementType::SkillTree)]->SetInventory(inventory);
}

void UIManager::SetMiningGauge(const MiningPointGauge* miningGauge)
{
	elements_[static_cast<size_t>(UIElementType::MiningPointGauge)]->SetMiningGauge(miningGauge);
	elements_[static_cast<size_t>(UIElementType::Inventory)]->SetMiningGauge(miningGauge);
	elements_[static_cast<size_t>(UIElementType::SkillTree)]->SetMiningGauge(miningGauge);
}

void UIManager::SetSkillState(const SkillState* skillState)
{
	elements_[static_cast<size_t>(UIElementType::SkillTree)]->SetSkillState(skillState);
}

UIManager::~UIManager(){}

void UIManager::Initialize()
{
}

void UIManager::Update(int32_t cameraID)
{
	// 今の画面に関係なく、全要素にイベントを読ませる
	for (const auto& element : elements_)
	{
		element->ReadEvents();
	}

	if (currentScreen_)
	{
		currentScreen_->Update(cameraID);

		// 画面遷移確認
		UIScreenType nextMode = currentScreen_->GetNextUIMode();
		if (nextMode != UIScreenType::MAX)
		{
			// 新画面生成
			ChangeScreen(nextMode);
		}
	}
}

void UIManager::Draw(int32_t renderTargetID)
{
	iconManager_->Draw();

	if (currentScreen_)
	{
		currentScreen_->Draw(renderTargetID);
	}
}

void UIManager::DrawImGui()
{
	if (currentScreen_)
	{
		currentScreen_->DrawImGui();
	}
}

void UIManager::ChangeScreen(UIScreenType mode)
{
	currentUIMode_ = static_cast<size_t>(mode);
	currentScreen_ = screens_[currentUIMode_].get();

	if (currentScreen_)
	{
		currentScreen_->Initialize();
	}
}