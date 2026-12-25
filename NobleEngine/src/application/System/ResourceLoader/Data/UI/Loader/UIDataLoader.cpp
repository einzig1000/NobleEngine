#include "UIDataLoader.h"
#include <System/ResourceLoader/Data/UI/Bank/UIDataBank.h>
#include <externals/MagicEnum/magic_enum.hpp>
#include <Utilities/Json/JsonManager.h>
#include <Game.h>

UIDataLoader::UIDataLoader(UIDataBank* bank)
	: bank_(bank)
{
	Load();
}

UIDataLoader::~UIDataLoader()
{}

void UIDataLoader::Load()
{
	for (UIElementType type : magic_enum::enum_values<UIElementType>())
	{
		if (type == UIElementType::MAX) continue;
		Load(type);
	}
}

void UIDataLoader::Load(UIElementType type)
{
	const std::string path = "assets/application/json/UIConfig.json";
	const std::string base = "/" + std::string(magic_enum::enum_name(type));

	UIElementConfig config;

	size_t elementsSize = 0;
	JsonManager::Load(path, base + "/elementsSize", elementsSize);
	config.elements.resize(elementsSize);
	for (size_t i = 0; i < elementsSize; ++i)
	{
		const std::string key = base + "/elements/" + std::to_string(i);
		ElementData& data = config.elements[i];

		JsonManager::Load(path, key + "/label", data.label);
		JsonManager::Load(path, key + "/labelIndex", data.labelIndex);
		JsonManager::Load(path, key + "/texturePath", data.texturePath);
		JsonManager::Load(path, key + "/translateRate", data.translateRate);
		JsonManager::Load(path, key + "/anchor", data.anchor);
		JsonManager::Load(path, key + "/sizeRate", data.sizeRate);
		JsonManager::Load(path, key + "/rotate", data.rotate);

		if (data.texturePath.empty()) continue;

		data.textureID = Game::Asset::Texture::Load(data.texturePath);
		if (const TextureData* textureData = Game::Asset::Texture::GetData(data.textureID))
		{
			data.textureSize = Vector2{ static_cast<float>(textureData->metadata.width), static_cast<float>(textureData->metadata.height) };
		}
	}

	// 文字の大きさや余白など
	JsonManager::Load(path, base + "/lengths", config.lengths);

	bank_->SetData(type, config);
}

