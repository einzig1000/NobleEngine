#pragma once
#include <cstdint>
#include <string>
#include <EngineDefinition/EngineDefinition.h>
#include <DrawSystem/RenderObject/RenderObject.h>
#include <map>
#include <vector>
#include <Game.h>

// UIモード
enum class UIScreenType
{
	Playing,	// プレイ中　(手持ちアイテムのみ表示)
	Inventory,	// インベントリ表示中
	SkillTree,	// スキルツリー画面
	Crafting,	// クラフト画面
	Pause,		// ポーズ画面
	MiningMode,	// 採掘モード選択画面
	EmptyScreen,	// なにもない画面

	MAX
};

// UI要素
enum class UIElementType
{
	Inventory,
	SkillTree,
	Hotbar,
	Craft,
	Pause,
	MiningMode,
	MiningPointGauge,
	ControlsGuide,
	StarMiningProgress,

	MAX
};

// ゲーム中不変のデータ。Jsonで保存するのはこいつ(textureID/textureSizeはLoad時にいれる)
struct ElementData
{
	// コードがパーツを探すための名前(同じ種類のパーツは同じ名前)。飾りなら空でよい
	std::string label;
	// 同じlabelの中での番号(0から)
	int32_t labelIndex = 0;

	// テクスチャ(パスが空なら描かない。文字の位置などの目印に使える)
	std::string texturePath;
	int32_t textureID = -1;
	// 元画像の大きさ(px)。UIEditorで比率を合わせるときだけ使う
	Vector2 textureSize;

	// 画面のどこに表示するか。画面左上が0.0、右下が1.0
	Vector2 translateRate;
	// どこを中心にするか。UI左上が0.0、右下が1.0
	Vector2 anchor = { 0.5f, 0.5f };
	// 大きさ。横は画面の幅、縦は画面の高さに対する割合。負で反転
	Vector2 sizeRate;
	// 回転
	Vector3 rotate;
};

// UIElement1つ分のデータ
struct UIElementConfig
{
	// 並び順(奥から手前)
	std::vector<ElementData> elements;
	// 文字の大きさや余白など。名前は各UIElementのenum class。割合はsizeRateと同じ
	std::map<std::string, Vector2> lengths;
};


// 実際の描画に使うデータ
struct ElementRenderData
{
	ElementData data;

	RenderObject renderObject;
	Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
	Matrix4x4 world;
	Matrix4x4 wvp;

	ElementRenderData()
	{
		renderObject.psoConfig_.vs = "assets/shaders/SimpleModel/SimpleModel.VS.hlsl";
		renderObject.psoConfig_.ps = "assets/shaders/SimpleModel/SimpleModel.PS.hlsl";
		renderObject.psoConfig_.depthStencilID = DepthStencilID::Disable;
		renderObject.modelID_ = Game::Asset::Model::Load("assets/engine/model/plane/plane.obj");
		renderObject.name_ = "SpriteRender";
		renderObject.SetupFromShaders();
	}
};
