#include "ComputeSystem.h"
#include <DirectX/DirectXManager.h>
#include <DirectX/RootBinding/RootBindingManager.h>
#include <DirectX/RenderTarget/SwapChainManager/SwapChainManager.h>
#include <DirectX/CommandContextManager/CommandContextManager.h>
#include <DirectX/Pipeline/PipelineStateManager/PipelineStateManager.h>
#include <Utilities/Logger/Logger.h>

ComputeSystem::ComputeSystem(DirectXManager* dxManager, RootBindingManager* rootBindingManager)
	: dxManager_(dxManager), rootBindingManager_(rootBindingManager) {}

ComputeSystem::~ComputeSystem()
{}

void ComputeSystem::Reset()
{
	backBufferIndex_ = dxManager_->GetSwapChainManager()->GetCurrentBackBufferIndex();

	packets_.clear();
	rootParamValuePool_.clear();
	outputHandles_.clear();
}

// 計算リストに追加
void ComputeSystem::AddComputeObject(const ComputeObject* computeObject)
{
	// SetupFromShadersを呼び忘れたオブジェクトは実行しない
	if (!computeObject->GetRootLayout())
	{
		Logger::Error("%s : SetupFromShaders()が呼ばれていません", computeObject->psoConfig_.cs);
#ifdef _DEBUG
		DebugBreak();
#endif
		return;
	}

	packets_.push_back(BuildDispatchPacket(computeObject));

	// 書き込む出力バッファを保存
	const auto& outputs = computeObject->GetOutputHandles();
	outputHandles_.insert(outputHandles_.end(), outputs.begin(), outputs.end());
}

// 計算パケットを作成
ComputeSystem::DispatchPacket ComputeSystem::BuildDispatchPacket(const ComputeObject* computeObject)
{
	const RootLayout* layout = computeObject->GetRootLayout();
	assert(layout);
	const auto& values = computeObject->GetRootValues();

	DispatchPacket packet{};
	packet.layout = layout;
	packet.pso = dxManager_->GetPipelineStateManager()->GetComputePipelineState(computeObject->psoConfig_, *layout);
	packet.size = computeObject->size;
	packet.rootValuePoolOffset = static_cast<uint32_t>(rootParamValuePool_.size());
	packet.rootValuePoolSize = static_cast<uint32_t>(values.size());

	rootParamValuePool_.insert(rootParamValuePool_.end(), values.begin(), values.end());

	return packet;
}

// 一斉実行
void ComputeSystem::Execute()
{
	auto* cmdList = dxManager_->GetCommandContextManager()->GetCommandList(backBufferIndex_);
	auto* sBufferManager = rootBindingManager_->GetStructuredBufferManager();

	// 1) Dispatch前：これから書き込むすべての出力バッファをUAV状態へ遷移
	for (int32_t handle : outputHandles_)
	{
		sBufferManager->TransitionToUAV(handle, cmdList);
	}

	// 2) 全Dispatch
	for (const auto& packet : packets_)
	{
		DispatchObject(&packet);
	}

	// 3) Dispatch後：全出力バッファをまとめてSRV読み取り状態へ遷移
	for (int32_t handle : outputHandles_)
	{
		sBufferManager->TransitionToSRV(handle, cmdList);
	}
}

// 実行
void ComputeSystem::DispatchObject(const DispatchPacket* packet)
{
	auto* cmdList = dxManager_->GetCommandContextManager()->GetCommandList(backBufferIndex_);
	auto* srvUavManager = dxManager_->GetDescriptorHeapManager()->GetSRV_UAVManager();

	// 1) RootSignatureセット
	cmdList->SetComputeRootSignature(packet->layout->rootSignature);
	// 2) PSOセット
	cmdList->SetPipelineState(packet->pso);
	// 3) CBV・SRV・UAVセット
	const RootParamValue* values = rootParamValuePool_.data() + packet->rootValuePoolOffset;
	for (uint32_t i = 0; i < packet->rootValuePoolSize; ++i)
	{
		const auto& param = packet->layout->params[i];
		const auto& value = values[i];

		if (param.paramType == ParamType::CBV)
		{
			assert(value.gpuAddress != 0);
			cmdList->SetComputeRootConstantBufferView(static_cast<UINT>(i), value.gpuAddress);
		}
		else if (param.paramType == ParamType::SRV || param.paramType == ParamType::UAV)
		{
			assert(value.allocIndex != UINT32_MAX);
			cmdList->SetComputeRootDescriptorTable(static_cast<UINT>(i), srvUavManager->GetGPUHandleAt(value.allocIndex));
		}
	}

	cmdList->Dispatch(UINT(packet->size.x), UINT(packet->size.y), UINT(packet->size.z));
}
