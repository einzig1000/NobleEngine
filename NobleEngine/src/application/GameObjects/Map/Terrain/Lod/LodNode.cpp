#include "LodNode.h"
#include <GameObjects/Map/Terrain/VoxelSource/VoxelSource.h>

namespace
{
	// ノードの最小の角(ワールドのボクセル番号)
	Vector3int GetVoxelOrigin(const Vector3int& nodeIndex)
	{
		return Vector3int(
			nodeIndex.x * Constexprs::kChunkBlockCountX,
			nodeIndex.y * Constexprs::kChunkBlockCountY,
			nodeIndex.z * Constexprs::kChunkBlockCountZ);
	}
}

// シェーダーには [1ブロックの大きさが 2^level倍のチャンク] として渡す
LodNode::LodNode(const VoxelSource& source, int32_t level, const Vector3int& nodeIndex, FaceDataPagePool* pagePool, VoxelGpuPool* gpuPool)
	: mesh_(pagePool, gpuPool, GetVoxelOrigin(nodeIndex), Constexprs::kBlockSize* static_cast<float>(1 << level))
{
	// ボクセルは別スレッドで作る
	voxelTask_ = Game::Job::Submit(
		"LODのボクセル作成",
		[&source, level, nodeIndex]() { return source.Create(level, nodeIndex); }
	);
}

LodNode::~LodNode() {}

void LodNode::UpdateBake(std::span<const uint32_t> chunkVoxels)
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
		// チャンクが読み込まれていれば、掘った跡が入っているそちらを使う
		const std::span<const uint32_t> voxels = chunkVoxels.empty() ? std::span<const uint32_t>(voxels_) : chunkVoxels;

		// GPUスロットを借りられたら面を作り始める
		if (!mesh_.TryBeginBake(voxels)) return;

		// GPUに送ったのでもう要らない
		voxels_.clear();
		voxels_.shrink_to_fit();
		state_ = State::Baking;
		break;
	}
	case State::Baking:
	{
		mesh_.UpdateBake();
		if (mesh_.IsBaking()) break;

		// 作り終わったらすぐ切り替える(まだ何も描いていないので、となりを待たなくてよい)
		// 面ページが足りなかった時もやり直さない
		mesh_.Commit();
		state_ = State::Finished;
		break;
	}
	case State::Finished:
		break;
	}
}

void LodNode::BeginRebake(std::span<const uint32_t> voxels)
{
	voxels_.assign(voxels.begin(), voxels.end());
	rebakeState_ = RebakeState::WaitingForSlot;
}

bool LodNode::UpdateRebake()
{
	switch (rebakeState_)
	{
	case RebakeState::WaitingForSlot:
	{
		// 最初の面ができるまで待つ
		if (state_ != State::Finished) return false;
		// GPUスロットを借りられたら面を作り始める
		if (!mesh_.TryBeginBake(voxels_)) return false;

		voxels_.clear();
		voxels_.shrink_to_fit();
		rebakeState_ = RebakeState::Baking;
		return false;
	}
	case RebakeState::Baking:
	{
		// 面ページが足りなかった時は今の面のまま
		if (mesh_.UpdateBake() == VoxelMesh::BakeResult::None) return false;
		rebakeState_ = RebakeState::Finished;
		return true;
	}
	default:
		return true;
	}
}

void LodNode::CommitRebake()
{
	if (rebakeState_ != RebakeState::Finished) return;
	mesh_.Commit();
	rebakeState_ = RebakeState::None;
}

bool LodNode::PrepareUnload()
{
	// 別スレッドの作業が終わるまで待つ
	if (state_ == State::Generating)
	{
		return voxelTask_.IsReady();
	}

	return true;
}


void LodNode::UpdateCamera(int32_t cameraID)
{
	mesh_.Update(cameraID);
}

void LodNode::Draw(VoxelDrawList& drawList)
{
	mesh_.Draw(drawList);
}
