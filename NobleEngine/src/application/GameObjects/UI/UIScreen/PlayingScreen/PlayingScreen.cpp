#include "PlayingScreen.h"
#include <GameObjects/UI/UIElement/IUIElement.h>
#include <System/EventBus/EventBus.h>

PlayingScreen::PlayingScreen()
{
	elementTypes_.push_back(UIElementType::Hotbar);
	elementTypes_.push_back(UIElementType::MiningPointGauge);
	elementTypes_.push_back(UIElementType::ControlsGuide);
	elementTypes_.push_back(UIElementType::StarMiningProgress);
}

PlayingScreen::~PlayingScreen()
{
}

void PlayingScreen::Initialize()
{
	nextUIMode_ = UIScreenType::MAX;

	for (const auto& element : uiElements_)
	{
		element->Initialize();
		element->SetNextUIMode(&nextUIMode_);
	}

	if (eventBus_)
	{
		Event event;
		event.type = EventType::AbleMoveAllCharacters;
		event.data = true;
		eventBus_->Notify(event);
	}

	// カーソル操作有効化
	Game::IO::Mouse::ShowCursor(false);
}

void PlayingScreen::Update(int32_t cameraID)
{
	for (const auto& element : uiElements_)
	{
		element->Update(cameraID);
	}


	if (Game::IO::Key::IsJustPressed('E'))
	{
		nextUIMode_ = UIScreenType::Inventory;
	}
	if (Game::IO::Key::IsJustPressed('F'))
	{
		nextUIMode_ = UIScreenType::MiningMode;
	}
	if (Game::IO::Key::IsJustPressed(VK_ESCAPE))
	{
		nextUIMode_ = UIScreenType::Pause;
	}
}

void PlayingScreen::Draw(int32_t renderTargetID)
{
	for (const auto& element : uiElements_)
	{
		element->Draw(renderTargetID);
	}
}

void PlayingScreen::DrawImGui()
{
	for (const auto& element : uiElements_)
	{
		element->DrawImGui();
	}
}
