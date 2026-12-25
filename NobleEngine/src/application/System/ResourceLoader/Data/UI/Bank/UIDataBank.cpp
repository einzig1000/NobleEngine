#include "UIDataBank.h"

void UIDataBank::SetData(UIElementType type, const UIElementConfig& config)
{
	dataBank_[type] = config;
}

const UIElementConfig* UIDataBank::GetData(UIElementType type) const
{
	auto it = dataBank_.find(type);
	if (it != dataBank_.end())
	{
		return &(it->second);
	}
	else
	{
		return nullptr;
	}
}
