#include "ItemDataLoader.h"
#include <Utilities/Json/JsonManager.h>
#include <System/ResourceLoader/Data/Item/Bank/ItemDataBank.h>
#include <Utilities/Logger/Logger.h>
#include <Game.h>

ItemDataLoader::ItemDataLoader(ItemDataBank* bank)
	: bank_(bank)
{
	Load();
}

ItemDataLoader::~ItemDataLoader()
{}

void ItemDataLoader::Load()
{
	// ブロック情報の読み込み
	for (BlockID id : magic_enum::enum_values<BlockID>())
	{
		if (id == BlockID::MAX) continue;
		Load(id);
	}
	bank_->CreateBlockInfoTable();

	// ツール情報の読み込み
	for (ToolID id : magic_enum::enum_values<ToolID>())
	{
		if (id == ToolID::MAX) continue;
		Load(id);
	}

	// オブジェクト情報の読み込み
	for (ObjectID id : magic_enum::enum_values<ObjectID>())
	{
		if (id == ObjectID::MAX) continue;
		Load(id);
	}

	// アイテム情報の読み込み
	for (ItemID id : magic_enum::enum_values<ItemID>())
	{
		if (id == ItemID::MAX) continue;
		Load(id);
	}
}

void ItemDataLoader::Load(ToolID id)
{
	const std::string path = "assets/application/json/ToolConfig.json";
	const std::string idStr = std::string(magic_enum::enum_name(id));

	ToolInfo info;
	info.ID = id;

	JsonManager::Load(path, "/" + idStr + "/miningPower", info.miningPower);
	JsonManager::Load(path, "/" + idStr + "/miningSpeed", info.miningSpeed);

	bank_->SetToolInfo(id, info);
}

void ItemDataLoader::Load(BlockID id)
{
	const std::string path = "assets/application/json/BlockConfig.json";
	const std::string idStr = std::string(magic_enum::enum_name(id));

	BlockInfo info;
	info.ID = id;

	JsonManager::Load(path, "/" + idStr + "/color", info.color);
	JsonManager::Load(path, "/" + idStr + "/durability", info.durability);
	JsonManager::Load(path, "/" + idStr + "/miningPoint", info.miningPoint);
	JsonManager::Load(path, "/" + idStr + "/isTransparent", info.isTransparent);

	bank_->SetBlockInfo(id, info);
}

void ItemDataLoader::Load(ObjectID id)
{
	ObjectInfo info;
	info.ID = id;

	bank_->SetObjectInfo(id, info);
}

void ItemDataLoader::Load(ItemID id)
{
	const std::string path = "assets/application/json/ItemConfig.json";
	const std::string idStr = std::string(magic_enum::enum_name(id));

	ItemInfo info;
	info.id = id;

	std::string itemGenreStr;
	std::string blockIDStr;
	std::string toolIDStr;
	std::string objectIDStr;
	std::string modelPath;
	std::string texturePath;

	JsonManager::Load(path, "/" + idStr + "/itemGenre", itemGenreStr);
	JsonManager::Load(path, "/" + idStr + "/blockID", blockIDStr);
	JsonManager::Load(path, "/" + idStr + "/toolID", toolIDStr);
	JsonManager::Load(path, "/" + idStr + "/objectID", objectIDStr);
	JsonManager::Load(path, "/" + idStr + "/maxStackCount", info.maxStackCount);
	JsonManager::Load(path, "/" + idStr + "/modelPath", modelPath);
	info.modelID = Game::Asset::Model::Load(modelPath);
	JsonManager::Load(path, "/" + idStr + "/texturePath", texturePath);
	info.textureID = Game::Asset::Texture::Load(texturePath);
	JsonManager::Load(path, "/" + idStr + "/iconCamera/theta", info.iconCamera.theta);
	JsonManager::Load(path, "/" + idStr + "/iconCamera/phi", info.iconCamera.phi);
	JsonManager::Load(path, "/" + idStr + "/iconCamera/radius", info.iconCamera.radius);
	JsonManager::Load(path, "/" + idStr + "/iconCamera/pos", info.cameraPos);


	auto genreEnum = magic_enum::enum_cast<ItemGenre>(itemGenreStr);
	if (genreEnum.has_value())
	{
		info.genre = genreEnum.value();
	}
	else
	{
		Logger::Warning("アイテムID:%s のジャンルが不正です。デフォルト値を使用します。", idStr.c_str());
	}

	auto blockEnum = magic_enum::enum_cast<BlockID>(blockIDStr);
	if (blockEnum.has_value())
	{
		info.blockID = blockEnum.value();
	}
	else
	{
		Logger::Warning("アイテムID:%s のブロックIDが不正です。デフォルト値を使用します。", idStr.c_str());
	}

	auto toolEnum = magic_enum::enum_cast<ToolID>(toolIDStr);
	if (toolEnum.has_value())
	{
		info.toolID = toolEnum.value();
	}
	else
	{
		Logger::Warning("アイテムID:%s のツールIDが不正です。デフォルト値を使用します。", idStr.c_str());
	}

	auto objectEnum = magic_enum::enum_cast<ObjectID>(objectIDStr);
	if (objectEnum.has_value())
	{
		info.objectID = objectEnum.value();
	}
	else
	{
		Logger::Warning("アイテムID:%s のオブジェクトIDが不正です。デフォルト値を使用します。", idStr.c_str());
	}

	bank_->SetItemInfo(id, info);
}