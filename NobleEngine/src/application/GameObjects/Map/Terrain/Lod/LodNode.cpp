#include "LodNode.h"
#include <GameObjects/Map/Terrain/FaceDataPagePool/FaceDataPagePool.h>
#include <GameObjects/Map/Terrain/ChunkGpuSlotPool/ChunkGpuSlotPool.h>
#include <GameObjects/Map/Terrain/Lod/SurfaceHeightTable.h>
#include <Utilities/Logger/Logger.h>
#include <App.h>
#include <algorithm>
#include <limits>

LodNode::LodNode(const TerrainGenerator& generator, const SurfaceHeightTable& heightTable, int32_t level, const Vector3int& nodeIndex,
	FaceDataPagePool* pagePool, ChunkGpuSlotPool* gpuPool)
	: pagePool_(pagePool), gpuPool_(gpuPool)
{
	// シェーダーには [1ブロックの大きさが 2^level倍のチャンク] として渡す
	const int32_t voxelSize = 1 << level;
	const Vector3int voxelOrigin(
		nodeIndex.x * Constexprs::kChunkBlockCountX,
		nodeIndex.y * Constexprs::kChunkBlockCountY,
		nodeIndex.z * Constexprs::kChunkBlockCountZ);
	chunkInfo_.chunkOriginBlockWorldIndex = voxelOrigin;
	chunkInfo_.blockSize = Constexprs::kBlockSize * static_cast<float>(voxelSize);

	// カリング用のAABB
	const Vector3 min(
		static_cast<float>(voxelOrigin.x) * chunkInfo_.blockSize,
		static_cast<float>(voxelOrigin.y) * chunkInfo_.blockSize,
		static_cast<float>(voxelOrigin.z) * chunkInfo_.blockSize);
	const Vector3 size(
		static_cast<float>(Constexprs::kChunkBlockCountX) * chunkInfo_.blockSize,
		static_cast<float>(Constexprs::kChunkBlockCountY) * chunkInfo_.blockSize,
		static_cast<float>(Constexprs::kChunkBlockCountZ) * chunkInfo_.blockSize);
	aabb_ = AABB(min, min + size);

	// ボクセルは別スレッドで作る
	voxelTask_ = Game::Job::Submit(
		"LODのボクセル作成",
		[&generator, &heightTable, level, voxelOrigin]() { return CreateVoxels(generator, heightTable, level, voxelOrigin);} 
	);
}

LodNode::~LodNode()
{
	if (!pages_.empty()) pagePool_->Release(pages_);
	if (gpu_) gpuPool_->Release(gpu_);
}

std::vector<uint32_t> LodNode::CreateVoxels(const TerrainGenerator& generator, const SurfaceHeightTable& heightTable, int32_t level, Vector3int voxelOrigin)
{
	constexpr int32_t kSizeX = Constexprs::kChunkBlockCountX + 2;
	constexpr int32_t kSizeY = Constexprs::kChunkBlockCountY + 2;
	const int32_t voxelSize = 1 << level;

	std::vector<uint32_t> voxels(Constexprs::kMaxBlocksPerChunkPlusHalo, static_cast<uint32_t>(BlockID::Air));

	// 1ボクセル分の柱の高さの範囲
	auto GetRange = [&](int32_t voxelX, int32_t voxelZ) -> SurfaceHeightTable::Range
		{
			if (level >= SurfaceHeightTable::kMinLevel) return heightTable.GetRange(level, voxelX, voxelZ);

			// 細かい段は表に無いので、その場で計算する
			if (!generator.IsInsideStar(voxelX * voxelSize, voxelZ * voxelSize)) return {};
			SurfaceHeightTable::Range range{ std::numeric_limits<int32_t>::max(), 0 };
			for (int32_t x = 0; x < voxelSize; ++x)
			{
				for (int32_t z = 0; z < voxelSize; ++z)
				{
					const int32_t height = generator.SurfaceHeight(voxelX * voxelSize + x, voxelZ * voxelSize + z);
					range.min = std::min(range.min, height);
					range.max = std::max(range.max, height);
				}
			}
			return range;
		};

	// 1. 地面
	for (int32_t z = -1; z <= Constexprs::kChunkBlockCountZ; ++z)
	{
		for (int32_t x = -1; x <= Constexprs::kChunkBlockCountX; ++x)
		{
			const SurfaceHeightTable::Range range = GetRange(voxelOrigin.x + x, voxelOrigin.z + z);
			const int32_t dirtBottom = range.max - static_cast<int32_t>(static_cast<float>(range.max) * 0.1f);
			const bool isSideHalo = x < 0 || x == Constexprs::kChunkBlockCountX || z < 0 || z == Constexprs::kChunkBlockCountZ;

			for (int32_t y = -1; y <= Constexprs::kChunkBlockCountY; ++y)
			{
				// このボクセルが占める高さ(bottom以上、top未満)
				const int32_t bottom = (voxelOrigin.y + y) * voxelSize;
				const int32_t top = bottom + voxelSize;
				if (bottom < 0) continue;

				BlockID id = BlockID::Air;
				if (isSideHalo || y < 0 || y == Constexprs::kChunkBlockCountY)
				{
					// となりのノード: 中が全部埋まっている時だけ「ある」ことにする(境目に穴を開けないため)
					if (top <= range.min) id = BlockID::Stone;
				}
				else if (bottom < range.max)
				{
					// 自分: 中に1個でもブロックがあれば「ある」
					if (top >= range.max)		id = BlockID::Grass;
					else if (bottom == 0)		id = BlockID::Bedrock;
					else if (top > dirtBottom)	id = BlockID::Dirt;
					else						id = BlockID::Stone;
				}

				voxels[(x + 1) + (y + 1) * kSizeX + (z + 1) * kSizeX * kSizeY] = static_cast<uint32_t>(id);
			}
		}
	}

	// 2. 木
	generator.PlaceTreesCoarse(voxelOrigin, voxelSize, voxels);

	return voxels;
}

void LodNode::UpdateBake()
{
	switch (state_)
	{
	case State::Generating:
	{
		// まだ作業が終わってない
		if (!voxelTask_.IsReady())
		{
			return;
		}
		// 作業が正常に終わらなかった
		if (voxelTask_.GetStatus() != Game::Job::Status::Finished)
		{
			state_ = State::Finished;
			__debugbreak();
			return;
		}
		// 作業が正常に終わった
		voxels_ = voxelTask_.Get();
		state_ = State::WaitingForSlot;
		[[fallthrough]];
	}
	case State::WaitingForSlot:
	{
		if (!gpu_) gpu_ = gpuPool_->TryGetFreeSlot();
		if (!gpu_) return;
		DispatchCount();
		break;
	}
	case State::WaitingForCount:
	{
		uint32_t totalFaces = 0;
		if (Game::Resource::TryGetReadbackResult(readbackToken_, &totalFaces, sizeof(uint32_t)))
		{
			DispatchWrite(totalFaces);
		}
		break;
	}
	case State::Finished:
		break;
	}
}

void LodNode::DispatchCount()
{
	Game::Resource::UpdateData(gpu_->blockIDsResourceID, voxels_);
	voxelsSrv_ = Game::Resource::GetSRV(gpu_->blockIDsResourceID);

	Game::Resource::ZeroFillCompute(gpu_->faceWriteCounterResourceID, sizeof(uint32_t));

	Vector4uint heapSlotTable = Vector4uint(App::Data::Item::GetBlockInfoTableHeapSlot(), voxelsSrv_, 0, 0);
	Vector4uint chunkInfo = Vector4uint(Constexprs::kChunkBlockCountX, Constexprs::kChunkBlockCountY, Constexprs::kChunkBlockCountZ, 0);
	gpu_->countCompute->SetBRegisterData(0, &heapSlotTable);
	gpu_->countCompute->SetBRegisterData(1, &chunkInfo);
	gpu_->countCompute->SetURegisterData(0, Game::Resource::GetUAV(gpu_->faceCountResourceID[0]));
	gpu_->countCompute->SetURegisterData(1, Game::Resource::GetUAV(gpu_->faceWriteCounterResourceID));
	gpu_->countCompute->SetURegisterData(2, Game::Resource::GetUAV(gpu_->groupOffsetResourceID[0]));
	gpu_->countCompute->Dispatch();

	readbackToken_ = Game::Resource::RequestReadback(gpu_->faceWriteCounterResourceID, sizeof(uint32_t));
	state_ = State::WaitingForCount;

	// GPUに送ったのでもう要らない
	voxels_.clear();
	voxels_.shrink_to_fit();
}

void LodNode::DispatchWrite(uint32_t totalFaces)
{
	state_ = State::Finished;
	if (totalFaces == 0) return;

	const uint32_t needPages = (totalFaces + FaceDataPagePool::kPageSize - 1) / FaceDataPagePool::kPageSize;
	pages_ = pagePool_->ClaimPages(needPages);
	if (pages_.empty())
	{
		Logger::Log("面ページが足りません。FaceDataPagePoolのページ数を増やしてください。");
		return;
	}

	Game::Resource::UpdateData(gpu_->myPagesResourceID[0], pages_);

	Vector4uint heapSlotTable = Vector4uint(
		App::Data::Item::GetBlockInfoTableHeapSlot(),
		voxelsSrv_,
		Game::Resource::GetSRV(gpu_->groupOffsetResourceID[0]),
		Game::Resource::GetSRV(gpu_->myPagesResourceID[0]));
	Vector4uint chunkInfo = Vector4uint(
		Constexprs::kChunkBlockCountX,
		Constexprs::kChunkBlockCountY,
		Constexprs::kChunkBlockCountZ,
		FaceDataPagePool::kPageSize);
	gpu_->writeCompute->SetBRegisterData(0, &heapSlotTable);
	gpu_->writeCompute->SetBRegisterData(1, &chunkInfo);
	gpu_->writeCompute->SetURegisterData(0, Game::Resource::GetUAV(pagePool_->GetSharedResourceID()));
	gpu_->writeCompute->Dispatch();

	lastWriteFrame_ = Game::Time::GetElapsedFrameTime();
}

bool LodNode::IsLastWriteFinished() const
{
	return Game::Time::GetElapsedFrameTime() - lastWriteFrame_ >= Constexprs::kFrameCount;
}

bool LodNode::PrepareUnload()
{
	// 別スレッドの作業が終わるまで待つ
	if (state_ == State::Generating)
	{
		return voxelTask_.IsReady();
	}
	// 読み戻しを受け取るまで待つ
	if (state_ == State::WaitingForCount)
	{
		uint32_t discarded = 0;
		if (!Game::Resource::TryGetReadbackResult(readbackToken_, &discarded, sizeof(uint32_t))) return false;
		state_ = State::Finished;
	}
	// GPUがWrite.CSを実行し終わるまで待つ
	return IsLastWriteFinished();
}

void LodNode::UpdateCamera(int32_t cameraID)
{
	viewProjectionMatrix_ = Game::Camera::Getter::GetViewProjectionMatrix(cameraID);
	inCamera_ = Game::Camera::InCamera(aabb_, cameraID);
}

void LodNode::Draw(int32_t renderTargetID)
{
	if (!gpu_ || !inCamera_ || pages_.empty()) return;

	Game::Resource::UpdateData(gpu_->myPagesResourceID[0], pages_);

	uint32_t asHeapSlotTable = Game::Resource::GetSRV(gpu_->faceCountResourceID[0]);
	gpu_->render->SetBRegisterData(0, ShaderType::AmplificationShader, &asHeapSlotTable);
	gpu_->render->SetBRegisterData(1, ShaderType::AmplificationShader, &chunkInfo_);
	gpu_->render->SetBRegisterData(2, ShaderType::AmplificationShader, &viewProjectionMatrix_);

	Vector4uint msSrvIndexTable = Vector4uint(
		App::Data::Item::GetBlockInfoTableHeapSlot(),
		Game::Resource::GetSRV(pagePool_->GetSharedResourceID()),
		Game::Resource::GetSRV(gpu_->faceCountResourceID[0]),
		Game::Resource::GetSRV(gpu_->groupOffsetResourceID[0]));
	Vector2uint msPagePoolTable = Vector2uint(
		Game::Resource::GetSRV(gpu_->myPagesResourceID[0]),
		FaceDataPagePool::kPageSize);
	gpu_->render->SetBRegisterData(0, ShaderType::MeshShader, &msSrvIndexTable);
	gpu_->render->SetBRegisterData(1, ShaderType::MeshShader, &chunkInfo_);
	gpu_->render->SetBRegisterData(2, ShaderType::MeshShader, &viewProjectionMatrix_);
	gpu_->render->SetBRegisterData(3, ShaderType::MeshShader, &msPagePoolTable);

	gpu_->render->Draw(renderTargetID);
}
