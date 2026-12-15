#include "TextureManager.h"
#include <Utilities/Logger/Logger.h>

TextureManager::TextureManager(DirectXManager* dxManager)
{
    Logger::Info("コンストラクタ実行開始 : TextureManager");

    // テクスチャバンク作成
    bank_ = std::make_unique<TextureBank>();
	// テクスチャローダー作成
	loader_ = std::make_unique<TextureLoader>(dxManager, bank_.get());

    Logger::Info("成功");
}

TextureManager::~TextureManager()
{
    Logger::Info("デストラクタ実行成功 : TextureManager");
}
