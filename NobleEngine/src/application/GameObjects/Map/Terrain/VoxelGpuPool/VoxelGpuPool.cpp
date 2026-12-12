#include "VoxelGpuPool.h"
#include <GameObjects/Map/Terrain/FaceDataPagePool/FaceDataPagePool.h>
#include <algorithm>

namespace
{
	// 返されてからGPUが使い終わるまでのフレーム数がたったか
	bool IsGpuFinished(uint32_t releasedFrame)
	{
		return Game::Time::GetElapsedFrameTime() - releasedFrame >= Constexprs::kFrameCount;
	}
}

VoxelGpuPool::VoxelGpuPool(FaceDataPagePool* pagePool, uint32_t regionCount, uint32_t workspaceCount)
	: pagePool_(pagePool), regionCount_(regionCount)
{
	// グループごとの面数とオフセットを全区画分まとめて確保(1グループ1個のuintにまとめる)
	const size_t elementCount = static_cast<size_t>(regionCount_) * Constexprs::kGroupCount;
	groupInfoResourceID_ = Game::Resource::CreateCompute(sizeof(uint32_t), elementCount);

	// フリーリストに追加。若い番号から使うようにする
	freeRegions_.resize(regionCount_);
	for (uint32_t i = 0; i < regionCount_; ++i)
	{
		freeRegions_[i] = static_cast<int32_t>(regionCount_ - 1 - i);
	}

	// 作業場も作る
	for (uint32_t i = 0; i < workspaceCount; ++i)
	{
		workspaces_.push_back(CreateWorkspace());
		freeWorkspaces_.push_back(workspaces_.back().get());
	}
}

VoxelGpuPool::~VoxelGpuPool()
{
	for (const auto& workspace : workspaces_)
	{
		Game::Resource::Destroy(workspace->blockIDsResourceID);
		Game::Resource::Destroy(workspace->faceWriteCounterResourceID);
		Game::Resource::Destroy(workspace->pagesResourceID);
	}
	Game::Resource::Destroy(groupInfoResourceID_);
}

void VoxelGpuPool::Update()
{
	// ReadBackを受け取れた作業場は返却待ちに回す
	std::erase_if(abandonedWorkspaces_, [&](const AbandonedWorkspace& abandoned)
		{
			uint32_t discarded = 0;
			if (!Game::Resource::TryGetReadbackResult(abandoned.readbackToken, &discarded, sizeof(uint32_t))) return false;
			pendingWorkspaces_.push_back({ abandoned.workspace, Game::Time::GetElapsedFrameTime() });
			return true;
		});

	// GPUが使い終わった物を貸せる状態に戻す
	std::erase_if(pendingRegions_, [&](const PendingRegion& pending)
		{
			if (!IsGpuFinished(pending.frame)) return false;
			freeRegions_.push_back(pending.region);
			return true;
		});
	std::erase_if(pendingPages_, [&](const PendingPages& pending)
		{
			if (!IsGpuFinished(pending.frame)) return false;
			pagePool_->Release(pending.pages);
			return true;
		});
	std::erase_if(pendingWorkspaces_, [&](const PendingWorkspace& pending)
		{
			if (!IsGpuFinished(pending.frame)) return false;
			freeWorkspaces_.push_back(pending.workspace);
			return true;
		});
}

// 区画を借りる。空きが無ければ-1
int32_t VoxelGpuPool::TryClaimRegion()
{
	if (freeRegions_.empty()) return -1;
	const int32_t region = freeRegions_.back();
	freeRegions_.pop_back();
	return region;
}
// 区画を返す
void VoxelGpuPool::ReleaseRegion(int32_t region)
{
	if (region < 0) return;
	pendingRegions_.push_back({ region, Game::Time::GetElapsedFrameTime() });
}
// 面ページを返す
void VoxelGpuPool::ReleasePages(std::vector<uint32_t>&& pages)
{
	if (pages.empty()) return;
	pendingPages_.push_back({ std::move(pages), Game::Time::GetElapsedFrameTime() });
}

// 作業場を借りる。空きが無ければnullptr
BakeWorkspace* VoxelGpuPool::TryClaimWorkspace()
{
	if (freeWorkspaces_.empty()) return nullptr;
	BakeWorkspace* workspace = freeWorkspaces_.back();
	freeWorkspaces_.pop_back();
	return workspace;
}
// 作業場を返す
void VoxelGpuPool::ReleaseWorkspace(BakeWorkspace* workspace)
{
	if (!workspace) return;
	pendingWorkspaces_.push_back({ workspace, Game::Time::GetElapsedFrameTime() });
}
// ReadBackまだだけどもう要らない作業場を待機リストに追加する
void VoxelGpuPool::AbandonWorkspace(BakeWorkspace* workspace, int32_t readbackToken)
{
	if (!workspace) return;
	abandonedWorkspaces_.push_back({ workspace, readbackToken });
}

// 作業場を1個作る
std::unique_ptr<BakeWorkspace> VoxelGpuPool::CreateWorkspace()
{
	auto workspace = std::make_unique<BakeWorkspace>();

	// リソース作成
	workspace->blockIDsResourceID = Game::Resource::CreateDynamic();
	workspace->faceWriteCounterResourceID = Game::Resource::CreateCompute(sizeof(uint32_t), 1);
	workspace->pagesResourceID = Game::Resource::CreateDynamic();

	// 露出面カウント用の計算オブジェクト
	workspace->countCompute = std::make_unique<ComputeObject>();
	workspace->countCompute->psoConfig_.cs = "assets/shaders/Block/4.5.1/Block.CreateMesh.Count.CS.hlsl";
	workspace->countCompute->SetupFromShaders();
	workspace->countCompute->size = { static_cast<int32_t>(Constexprs::kGroupCount), 1, 1 };
	workspace->countCompute->RegisterOutput(groupInfoResourceID_);
	workspace->countCompute->RegisterOutput(workspace->faceWriteCounterResourceID);

	// 露出面書き込み用の計算オブジェクト
	workspace->writeCompute = std::make_unique<ComputeObject>();
	workspace->writeCompute->psoConfig_.cs = "assets/shaders/Block/4.5.1/Block.CreateMesh.Write.CS.hlsl";
	workspace->writeCompute->SetupFromShaders();
	workspace->writeCompute->size = { static_cast<int32_t>(Constexprs::kGroupCount), 1, 1 };
	workspace->writeCompute->RegisterOutput(pagePool_->GetSharedResourceID());
	workspace->writeCompute->RegisterOutput(groupInfoResourceID_);

	return workspace;
}
