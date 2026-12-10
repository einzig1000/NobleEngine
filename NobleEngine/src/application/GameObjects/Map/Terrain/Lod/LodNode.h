#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/Map/Terrain/Chunk/Chunk.h>
#include <vector>

class SurfaceHeightTable;

/// <summary>
/// 粗い地形1個分
/// 段levelのノードは 2^level x 2^level x 2^level チャンクの範囲を、チャンクと同じ 32x64x32 個のボクセルで表す(1ボクセル = 2^level ブロックの箱)
/// 中身の形がチャンクと同じなので、面を作る・捨てる・描くシェーダーはチャンクと同じものを使う
/// </summary>
class LodNode
{
public:
	LodNode(const TerrainGenerator& generator, const SurfaceHeightTable& heightTable, int32_t level, const Vector3int& nodeIndex,
		FaceDataPagePool* pagePool, ChunkGpuSlotPool* gpuPool);
	~LodNode();

	// 面を作る作業を進める
	void UpdateBake();
	// カメラに合わせて更新する
	void UpdateCamera(int32_t cameraID);
	void Draw(int32_t renderTargetID);

	// 面を作り終わって描ける状態か
	bool IsReady() const { return state_ == State::Finished; }
	// 削除の準備。削除してよければtrue
	bool PrepareUnload();

private:
	enum class State
	{
		Generating,			// 別スレッドでボクセルを作っている
		WaitingForSlot,		// GPUスロットが空くのを待っている
		WaitingForCount,	// Count.CSの総面数ReadBack待ち
		Finished,			// 完成
	};

	// ボクセルを作る
	static std::vector<uint32_t> CreateVoxels(const TerrainGenerator& generator, const SurfaceHeightTable& heightTable, int32_t level, Vector3int voxelOrigin);

	void DispatchCount();
	void DispatchWrite(uint32_t totalFaces);
	bool IsLastWriteFinished() const;

private:
	FaceDataPagePool* pagePool_ = nullptr;
	ChunkGpuSlotPool* gpuPool_ = nullptr;
	ChunkGpuSlot* gpu_ = nullptr;

	State state_ = State::Generating;
	std::vector<uint32_t> voxels_;

	ChunkInfo chunkInfo_;
	AABB aabb_;
	Matrix4x4 viewProjectionMatrix_;
	bool inCamera_ = false;

	int32_t readbackToken_ = -1;
	uint32_t voxelsSrv_ = UINT32_MAX;
	uint32_t lastWriteFrame_ = 0;
	std::vector<uint32_t> pages_;

	// 別スレッドでボクセルを作るためのFuture
	Game::Job::Future<std::vector<uint32_t>> voxelTask_;
};
