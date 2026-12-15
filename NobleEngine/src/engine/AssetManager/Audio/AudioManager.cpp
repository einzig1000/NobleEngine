#include "AudioManager.h"
#include <Utilities/Logger/Logger.h>

AudioManager::AudioManager()
{
    Logger::Info("コンストラクタ実行開始 : AudioManager");

	bank_ = std::make_unique<AudioBank>();
	player_ = std::make_unique<AudioPlayer>(bank_.get());
	loader_ = std::make_unique<AudioLoader>(bank_.get());

	Logger::Info("成功");
}

AudioManager::~AudioManager()
{
    Logger::Info("デストラクタ実行成功 : AudioManager");
}

void AudioManager::Update()
{
	player_->Update();
}