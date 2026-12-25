#include "UIDataSaver.h"
#include <System/ResourceLoader/Data/UI/Bank/UIDataBank.h>
#include <externals/MagicEnum/magic_enum.hpp>
#include <Utilities/Json/JsonManager.h>

UIDataSaver::UIDataSaver(UIDataBank* bank)
	: bank_(bank)
{}

UIDataSaver::~UIDataSaver()
{}

void UIDataSaver::Save(UIElementType type, const UIElementConfig& config)
{
	bank_->SetData(type, config);

	const std::string path = "assets/application/json/UIConfig.json";
	const std::string base = "/" + std::string(magic_enum::enum_name(type));

	JsonManager::AddParam(path, base, nlohmann::json::object());

	JsonManager::AddParam(path, base + "/elementsSize", config.elements.size());
	for (size_t i = 0; i < config.elements.size(); ++i)
	{
		const std::string key = base + "/elements/" + std::to_string(i);
		const ElementData& data = config.elements[i];
		JsonManager::AddParam(path, key + "/label", data.label);
		JsonManager::AddParam(path, key + "/labelIndex", data.labelIndex);
		JsonManager::AddParam(path, key + "/texturePath", data.texturePath);
		JsonManager::AddParam(path, key + "/translateRate", data.translateRate);
		JsonManager::AddParam(path, key + "/anchor", data.anchor);
		JsonManager::AddParam(path, key + "/sizeRate", data.sizeRate);
		JsonManager::AddParam(path, key + "/rotate", data.rotate);
	}
	JsonManager::AddParam(path, base + "/lengths", config.lengths);

	JsonManager::Save(path);
}
