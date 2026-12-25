#pragma once
#include <GameObjects/UI/UIData.h>

class UIDataBank;

class UIDataSaver
{
public:
	UIDataSaver(UIDataBank* bank);
	~UIDataSaver();

	void Save(UIElementType type, const UIElementConfig& config);

private:
	UIDataBank* bank_;
};

