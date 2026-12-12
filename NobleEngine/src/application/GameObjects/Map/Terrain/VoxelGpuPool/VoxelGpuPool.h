#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <memory>
#include <vector>
#include <cstdint>

class FaceDataPagePool;

// 面を作る作業1回分の作業場
struct BakeWorkspace
{
	// ブロックID配列のリソースID
	int32_t blockIDsResourceID = -1;
	// 面カウンタ(InterlockedAdd用、1要素だけ)のリソースID
	int32_t faceWriteCounterResourceID = -1;
	// Write.CSに渡すページ番号一覧のリソースID
	int32_t pagesResourceID = -1;

	// Count.CS用の計算オブジェクト
	std::unique_ptr<ComputeObject> countCompute;
	// Write.CS用の計算オブジェクト
	std::unique_ptr<ComputeObject> writeCompute;
};

/// <summary>
/// 面を作る(Count.CS・Write.CS)・描く(Block.AS・Block.MS)ためのGPUリソースをまとめて持つクラス
/// </summary>
class VoxelGpuPool
{
public:
	VoxelGpuPool(FaceDataPagePool* pagePool, uint32_t regionCount, uint32_t workspaceCount);
	~VoxelGpuPool();
	VoxelGpuPool(const VoxelGpuPool&) = delete;
	VoxelGpuPool& operator=(const VoxelGpuPool&) = delete;

	// 毎フレーム最初に呼ぶ(返された物を貸せる状態に戻す)
	void Update();

	// 区画を借りる。空きが無ければ-1
	int32_t TryClaimRegion();
	// 区画を返す
	void ReleaseRegion(int32_t region);
	// 面ページを返す
	void ReleasePages(std::vector<uint32_t>&& pages);

	// 作業場を借りる。空きが無ければnullptr
	BakeWorkspace* TryClaimWorkspace();
	// 作業場を返す
	void ReleaseWorkspace(BakeWorkspace* workspace);
	// ReadBackまだだけどもう要らない作業場を待機リストに追加する
	void AbandonWorkspace(BakeWorkspace* workspace, int32_t readbackToken);

	// 区画の先頭が面数・オフセットの表の何番目か
	static uint32_t GetRegionBase(int32_t region) { return static_cast<uint32_t>(region) * Constexprs::kGroupCount; }

	// グループごとの面数とオフセット(全区画)のリソースID。下位6ビットが面数、上位26ビットがオフセット
	int32_t GetGroupInfoResourceID() const { return groupInfoResourceID_; }

	// 区画の総数
	uint32_t GetRegionCount() const { return regionCount_; }
	// 使っている区画の数(返却待ちも含む)
	uint32_t GetUsedRegionCount() const { return regionCount_ - static_cast<uint32_t>(freeRegions_.size()); }
	// 作業場の総数
	size_t GetWorkspaceCount() const { return workspaces_.size(); }
	// 空いている作業場の数
	size_t GetFreeWorkspaceCount() const { return freeWorkspaces_.size(); }

private:
	// 返却待ちの区画
	struct PendingRegion
	{
		int32_t region;
		uint32_t frame;
	};
	// 返却待ちの面ページ
	struct PendingPages
	{
		std::vector<uint32_t> pages;
		uint32_t frame;
	};
	// 返却待ちの作業場
	struct PendingWorkspace
	{
		BakeWorkspace* workspace;
		uint32_t frame;
	};
	// 読み戻し待ちの作業場
	struct AbandonedWorkspace
	{
		BakeWorkspace* workspace;
		int32_t readbackToken;
	};

	// 作業場を1個作る
	std::unique_ptr<BakeWorkspace> CreateWorkspace();

private:
	// 面データページプール参照
	FaceDataPagePool* pagePool_ = nullptr;

	// 区画の総数
	uint32_t regionCount_ = 0;
	// グループごとの面数とオフセット(全区画)のリソースID
	int32_t groupInfoResourceID_ = -1;
	// 空き区画リスト
	std::vector<int32_t> freeRegions_;

	// 作成済み作業場リスト
	std::vector<std::unique_ptr<BakeWorkspace>> workspaces_;
	// 空き作業場リスト
	std::vector<BakeWorkspace*> freeWorkspaces_;

	// GPUが使い終わるのを待っている物
	std::vector<PendingRegion> pendingRegions_;
	std::vector<PendingPages> pendingPages_;
	std::vector<PendingWorkspace> pendingWorkspaces_;
	std::vector<AbandonedWorkspace> abandonedWorkspaces_;
};
