#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/Map/Terrain/VoxelMesh/VoxelMesh.h>
#include <span>
#include <vector>

class VoxelSource;

/// <summary>
/// 地形1個分(八分木の1マス)
/// 段levelのノードは 2^level x 2^level x 2^level チャンクの範囲をチャンクと同じ32x64x32個のボクセルで表す(1ボクセル = 2^level ブロックの箱)
/// 段0はチャンク1個とちょうど同じ範囲になる
/// </summary>
class LodNode
{
public:
	LodNode(const VoxelSource& source, int32_t level, const Vector3int& nodeIndex, FaceDataPagePool* pagePool, VoxelGpuPool* gpuPool);
	~LodNode();

	/// <summary>
	/// 面を作る作業を進める
	/// </summary>
	/// <param name="chunkVoxels">読み込み済みのチャンクの中身(段0でチャンクがある時だけ)。あれば自分で作った物の代わりに使う</param>
	void UpdateBake(std::span<const uint32_t> chunkVoxels);

	// 作り直しを受け付けるか(まだ面を作り始めていなければ作り始める時にチャンクを読むので要らない)
	bool CanRebake() const { return state_ == State::Baking || state_ == State::Finished; }
	// 作り直しを始める。中身はここで写す(作り直し中も今の面を描き続ける)
	void BeginRebake(std::span<const uint32_t> voxels);
	// 作り直しを進める。終わったらtrue(切り替えはCommitRebakeで行う)
	bool UpdateRebake();
	// 作り直した面に切り替える
	void CommitRebake();

	// カメラに合わせて更新する
	void UpdateCamera(int32_t cameraID);
	// 描画リストに自分を載せる
	void Draw(VoxelDrawList& drawList);

	// 面を作り終わって描ける状態か
	bool IsReady() const { return state_ == State::Finished; }
	// 削除の準備。削除してよければtrue
	bool PrepareUnload();

private:
	enum class State
	{
		Generating,			// 別スレッドでボクセルを作っている
		WaitingForSlot,		// GPUスロットが空くのを待っている
		Baking,				// 面を作っている
		Finished,			// 完成
	};
	// 作り直しの状態
	enum class RebakeState
	{
		None,				// 作り直していない
		WaitingForSlot,		// GPUスロットが空くのを待っている
		Baking,				// 面を作っている
		Finished,			// 作り終わって切り替えを待っている
	};

private:

	State state_ = State::Generating;
	RebakeState rebakeState_ = RebakeState::None;
	std::vector<uint32_t> voxels_;

	// 面を作って描く
	VoxelMesh mesh_;

	// 別スレッドでボクセルを作るためのFuture
	Game::Job::Future<std::vector<uint32_t>> voxelTask_;
};