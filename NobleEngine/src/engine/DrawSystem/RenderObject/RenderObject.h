#pragma once
#include <vector>
#include <unordered_map>
#include <DirectX/Pipeline/RenderPipelineTypes.h>
#include <EngineDefinition/EngineConstexprs.h>

/// <summary>
// ・PSO 設定（どのシェーダー・どのブレンド・どのラスタライザか）
// ・ルートパラメータ（CBV / SRV）とその中身
// だけを持つ描画オブジェクト。描画に必要な情報はここに集約するイメージ。
/// </summary>
class RenderObject
{
public:
	/// <summary>
	/// 描画コール
	/// </summary>
	/// <param name="renderTargetID">このオブジェクトを描画するRTのID</param>
	/// <param name="deps">描画前に完了している必要があるRTのID一覧</param>
	void Draw(int32_t renderTargetID = -1, std::vector<int32_t> deps = {}) const;

	void SetupFromShaders();

	void SetBRegisterData(const uint32_t key, ShaderType shaderType, const void* data, uint32_t space = 0);
	void SetTRegisterData(const uint32_t key, ShaderType shaderType, const uint32_t allocIndex, uint32_t space = 0);

	const RootLayout* GetRootLayout() const { return layout_; }
	const std::vector<RootParamValue>& GetRootValues() const { return rootValues_; }

public:
	// PSO設定
	GraphicsPSOConfig psoConfig_{};
	// インスタンス数(メッシュシェーダーの時はDispatchMeshのX)
	uint32_t instanceNum_ = 1;
	// メッシュシェーダーの時のDispatchMeshのY
	uint32_t meshGroupCountY_ = 1;
	// モデルID
	int32_t modelID_ = -1;

	std::string name_ = "RenderObject";

private:
	// ルートパラメータの形
	const RootLayout* layout_ = nullptr;
	// ルートパラメータの値(layout_->params と同じ並び)
	std::vector<RootParamValue> rootValues_{};
};
