#include "VoxelMesh.h"
#include <GameObjects/Map/Terrain/FaceDataPagePool/FaceDataPagePool.h>
#include <GameObjects/Map/Terrain/VoxelGpuPool/VoxelGpuPool.h>
#include <GameObjects/Map/Terrain/VoxelMesh/VoxelDrawList.h>
#include <Utilities/Logger/Logger.h>
#include <App.h>


namespace
{
	// ブロック単位の整数座標をワールド座標に変換する(シェーダーのBlockToWorld参照)
	Vector3 BlockToWorld(const Vector3int& blockPos, float blockSize)
	{
		return Vector3{
			static_cast<float>(blockPos.x) * blockSize,
			static_cast<float>(blockPos.y) * blockSize,
			static_cast<float>(blockPos.z) * blockSize };
	}
}

VoxelMesh::VoxelMesh(FaceDataPagePool* pagePool, VoxelGpuPool* gpuPool, const Vector3int& originBlockWorldIndex, float blockSize)
	: pagePool_(pagePool), gpuPool_(gpuPool), originBlockWorldIndex_(originBlockWorldIndex), blockSize_(blockSize)
{
	// カリング用のAABB
	const Vector3int maxBlockWorldIndex = originBlockWorldIndex + Vector3int{
		Constexprs::kChunkBlockCountX,
		Constexprs::kChunkBlockCountY,
		Constexprs::kChunkBlockCountZ };
	aabb_ = AABB(BlockToWorld(originBlockWorldIndex, blockSize), BlockToWorld(maxBlockWorldIndex, blockSize));
}

VoxelMesh::~VoxelMesh()
{
	// 作業中なら読み戻しを受け取るまで作業場を預ける
	if (workspace_) gpuPool_->AbandonWorkspace(workspace_, readbackToken_);
	gpuPool_->ReleaseRegion(bakingRegion_);

	// 切り替え待ちの区画とページを返す
	gpuPool_->ReleaseRegion(finishedRegion_);
	gpuPool_->ReleasePages(std::move(finishedPages_));

	// 描いていた区画とページを返す
	gpuPool_->ReleaseRegion(activeRegion_);
	gpuPool_->ReleasePages(std::move(pages_));
}

// 準備が整っていればDispatchCount(std::span<const uint32_t> voxels)を呼ぶ
bool VoxelMesh::TryBeginBake(std::span<const uint32_t> voxels)
{
	// 前の作業が終わっていない
	if (workspace_) return false;

	// 作業場と、面数・オフセットを書く区画を借りる
	workspace_ = gpuPool_->TryClaimWorkspace();
	if (!workspace_) return false;
	bakingRegion_ = gpuPool_->TryClaimRegion();
	if (bakingRegion_ < 0)
	{
		gpuPool_->ReleaseWorkspace(workspace_);
		workspace_ = nullptr;
		return false;
	}

	DispatchCount(voxels);
	return true;
}

// 準備が整っていればDispatchWrite(uint32_t totalFaces)を呼ぶ
VoxelMesh::BakeResult VoxelMesh::UpdateBake()
{
	if (!workspace_) return BakeResult::None;

	// 面数の計算がまだ終わっていない
	uint32_t totalFaces = 0;
	if (!Game::Resource::TryGetReadbackResult(readbackToken_, &totalFaces, sizeof(uint32_t))) return BakeResult::None;

	// ページに面を書きこむ
	const bool written = DispatchWrite(totalFaces);

	// 作業場を返す
	gpuPool_->ReleaseWorkspace(workspace_);
	workspace_ = nullptr;

	return written ? BakeResult::Finished : BakeResult::OutOfPages;
}

// 作り終わった面に切り替える
void VoxelMesh::Commit()
{
	if (!hasFinished_) return;
	hasFinished_ = false;

	// 今まで描いていた区画とページを返す
	gpuPool_->ReleaseRegion(activeRegion_);
	gpuPool_->ReleasePages(std::move(pages_));

	activeRegion_ = finishedRegion_;
	pages_ = std::move(finishedPages_);
	finishedRegion_ = -1;
	finishedPages_.clear();
}


// Count.CSの起動・ReadBack申請
void VoxelMesh::DispatchCount(std::span<const uint32_t> voxels)
{
	// ボクセルをGPUへ送る
	Game::Resource::UpdateData(workspace_->blockIDsResourceID, voxels);
	// このベイクで使うボクセルのSRVを記録
	voxelsSrv_ = Game::Resource::GetSRV(workspace_->blockIDsResourceID);

	// 面カウンタを0にリセット
	Game::Resource::ZeroFillCompute(workspace_->faceWriteCounterResourceID, sizeof(uint32_t));

	// 総面数を計算
	Vector4uint heapSlotTable = Vector4uint(App::Data::Item::GetBlockInfoTableHeapSlot(), voxelsSrv_, 0, 0);
	Vector4uint chunkInfo = Vector4uint(
		Constexprs::kChunkBlockCountX,
		Constexprs::kChunkBlockCountY,
		Constexprs::kChunkBlockCountZ,
		VoxelGpuPool::GetRegionBase(bakingRegion_));
	workspace_->countCompute->SetBRegisterData(0, &heapSlotTable);
	workspace_->countCompute->SetBRegisterData(1, &chunkInfo);
	workspace_->countCompute->SetURegisterData(0, Game::Resource::GetUAV(gpuPool_->GetGroupInfoResourceID()));
	workspace_->countCompute->SetURegisterData(1, Game::Resource::GetUAV(workspace_->faceWriteCounterResourceID));
	workspace_->countCompute->Dispatch();

	// カウントした総面数をReadBack要請
	readbackToken_ = Game::Resource::RequestReadback(workspace_->faceWriteCounterResourceID, sizeof(uint32_t));
}

// Write.CSの起動・ページ確保 ページが足りなければfalse
bool VoxelMesh::DispatchWrite(uint32_t totalFaces)
{
	// 描く面が無い
	if (totalFaces == 0)
	{
		gpuPool_->ReleaseRegion(bakingRegion_);
		bakingRegion_ = -1;
		SetFinished(-1, {});
		return true;
	}

	// 必要なページ数を確保
	const uint32_t needPages = (totalFaces + FaceDataPagePool::kPageSize - 1) / FaceDataPagePool::kPageSize;
	std::vector<uint32_t> pages = pagePool_->ClaimPages(needPages);
	if (pages.empty())
	{
		Logger::Error("面ページが足りません。FaceDataPagePoolのページ数を増やしてください。");
		gpuPool_->ReleaseRegion(bakingRegion_);
		bakingRegion_ = -1;
		return false;
	}

	// ページ番号一覧をWrite.CS用に送る
	Game::Resource::UpdateData(workspace_->pagesResourceID, pages);

	// 取得したページに面を書きこむ
	Vector4uint heapSlotTable = Vector4uint(
		App::Data::Item::GetBlockInfoTableHeapSlot(),
		voxelsSrv_,
		Game::Resource::GetSRV(workspace_->pagesResourceID),
		0);
	Vector4uint chunkInfo = Vector4uint(
		Constexprs::kChunkBlockCountX,
		Constexprs::kChunkBlockCountY,
		Constexprs::kChunkBlockCountZ,
		FaceDataPagePool::kPageSize);
	Vector4uint regionInfo = Vector4uint(VoxelGpuPool::GetRegionBase(bakingRegion_), 0, 0, 0);
	workspace_->writeCompute->SetBRegisterData(0, &heapSlotTable);
	workspace_->writeCompute->SetBRegisterData(1, &chunkInfo);
	workspace_->writeCompute->SetBRegisterData(2, &regionInfo);
	workspace_->writeCompute->SetURegisterData(0, Game::Resource::GetUAV(pagePool_->GetSharedResourceID()));
	workspace_->writeCompute->SetURegisterData(1, Game::Resource::GetUAV(gpuPool_->GetGroupInfoResourceID()));
	workspace_->writeCompute->Dispatch();

	// 切り替えはCommitで行う
	const int32_t region = bakingRegion_;
	bakingRegion_ = -1;
	SetFinished(region, std::move(pages));
	return true;
}

// 作り終わった区画とページを切り替え待ちとして持つ
void VoxelMesh::SetFinished(int32_t region, std::vector<uint32_t>&& pages)
{
	// 切り替えずに次を作った時は、前の分を返す
	gpuPool_->ReleaseRegion(finishedRegion_);
	gpuPool_->ReleasePages(std::move(finishedPages_));

	hasFinished_ = true;
	finishedRegion_ = region;
	finishedPages_ = std::move(pages);
}

void VoxelMesh::Update(int32_t cameraID)
{
	inCamera_ = Game::Camera::InCamera(aabb_, cameraID);
}

void VoxelMesh::Draw(VoxelDrawList& drawList) const
{
	// 画面外 || 面が無い
	if (!inCamera_ || pages_.empty()) return;

	drawList.Add(originBlockWorldIndex_, blockSize_, VoxelGpuPool::GetRegionBase(activeRegion_), pages_);
}