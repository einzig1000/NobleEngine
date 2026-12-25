#pragma once
#include <GameObjects/UI/UIData.h>
#include <unordered_map>

class UIDataBank
{
public:

	void SetData(UIElementType type, const UIElementConfig& config);

	const UIElementConfig* GetData(UIElementType type) const;

private:

	std::unordered_map<UIElementType, UIElementConfig> dataBank_;

};

