#pragma once
#include <EngineDefinition/EngineDefinition.h>
#include <EngineDefinition/EngineConstexprs.h>
#include <ComputeSystem/ComputeObject/ComputeObject.h>
#include <DirectX/Pipeline/RenderPipelineTypes.h>
#include <d3d12.h>
#include <cstdint>
#include <vector>

class DirectXManager;
class RootBindingManager;

class ComputeSystem
{
private:

	// 計算パケット
	struct DispatchPacket
	{
		const RootLayout* layout = nullptr; // ルートレイアウト
		ID3D12PipelineState* pso = nullptr;	// PipelineStateObject
		Vector3int size = { 1, 1, 1 };		// Dispatchするグループ数
		uint32_t rootValuePoolOffset = 0;	// rootParamValuePool_のどこからこのパケットの値が始まるか
		uint32_t rootValuePoolSize = 0;		// rootParamValuePool_のこのパケットの値の個数
	};

public:
	ComputeSystem(DirectXManager* dxManager, RootBindingManager* rootBindingManager);
	~ComputeSystem();
	void Reset();
	// ComputeObjectを追加する
	void AddComputeObject(const ComputeObject* computeObject);
	// リストに追加されたComputeObjectをすべて実行する
	void Execute();

private:
	DirectXManager* dxManager_ = nullptr;
	RootBindingManager* rootBindingManager_ = nullptr;
	UINT backBufferIndex_ = 0;

	// ComputeObjectからDispatchPacketを作る
	DispatchPacket BuildDispatchPacket(const ComputeObject* computeObject);

	// 実際にコンピュートシェーダーを実行する
	void DispatchObject(const DispatchPacket* packet);

	// このフレームに実行する計算パケット
	std::vector<DispatchPacket> packets_{};
	// 各ComputeObjectのルートパラメータの値をコピーしておくプール
	std::vector<RootParamValue> rootParamValuePool_{};
	// このフレームに書き込む出力バッファの一覧
	std::vector<int32_t> outputHandles_{};
};
