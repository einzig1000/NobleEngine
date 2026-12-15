#include "LodTerrain.h"
#include <GameObjects/Map/Terrain/Chunk/Chunk.h>
#include <GameObjects/Map/Terrain/Lod/LodNode.h>
#include <algorithm>
#include <limits>

namespace
{
	// 同時に作業中にするノードの数
	constexpr int32_t kMaxWorkingNodes = 16;
	// 掘れるように、地中でも必ず読み込むチャンクの範囲
	constexpr int32_t kGameplayRadiusXZ = 3;
	constexpr int32_t kGameplayRadiusY = 2;

	// 範囲 [min, min + size) と位置pの離れ具合
	int32_t GetGap(int32_t min, int32_t size, int32_t p)
	{
		return std::max({ min - p, p - (min + size - 1), 0 });
	}
}

LodTerrain::LodTerrain(const TerrainGenerator& generator, FaceDataPagePool* pagePool, VoxelGpuPool* gpuPool)
	: generator_(generator), pagePool_(pagePool), gpuPool_(gpuPool), heightTable_(generator), source_(generator, heightTable_)
{}

LodTerrain::~LodTerrain()
{
	// 別スレッドの作業が heightTable_ を読むので先に消す
	nodes_.clear();
}

void LodTerrain::Update(int32_t cameraID, const Vector3int& centerChunk, const ChunkMap& chunks)
{
	if (!hasCenter_ || centerChunk != centerChunk_)
	{
		hasCenter_ = true;
		centerChunk_ = centerChunk;
		isDirty_ = true;
		RebuildWanted();
	}

	// 面を作る作業を進める
	for (auto& [key, node] : nodes_)
	{
		if (node->IsReady()) continue;
		node->UpdateBake(FindChunkVoxels(key, chunks));
		if (node->IsReady()) isDirty_ = true;
	}

	// 書き換わったチャンクの作り直しを進める
	UpdateRebake();

	// 変化があった時だけ選び直す
	if (isDirty_)
	{
		isDirty_ = false;
		RebuildVisible();
	}

	RemoveNodes();
	CreateNodes();

	for (const NodeKey& key : visibleNodes_)
	{
		nodes_.at(key)->UpdateCamera(cameraID);
	}
}

void LodTerrain::Draw(VoxelDrawList& drawList)
{
	for (const NodeKey& key : visibleNodes_)
	{
		nodes_.at(key)->Draw(drawList);
	}
}

void LodTerrain::DrawImGui()
{
	ImGui::SeparatorText("LOD");
	ImGui::Text("高さの表 : %s", IsReady() ? "完成" : "作成中");
	ImGui::Text("ノード : 描画 %zu / 作成済み %zu / 作成待ち %zu", visibleNodes_.size(), nodes_.size(), pendingNodes_.size());
	ImGui::Text("作り直し中のノード : %zu", rebakingNodes_.size());
	ImGui::Text("読み込むチャンク : %zu", activeChunks_.size());

	int32_t countByLevel[Constexprs::kLodMaxLevel + 1] = {};
	for (const NodeKey& key : visibleNodes_) ++countByLevel[key.level];
	for (int32_t level = 0; level <= Constexprs::kLodMaxLevel; ++level)
	{
		ImGui::Text("  段%d (1個 = %dブロック) : %d", level, 1 << level, countByLevel[level]);
	}
}

LodTerrain::NodeKey LodTerrain::GetChild(const NodeKey& key, int32_t i)
{
	return NodeKey{ key.level - 1, Vector3int(
		key.index.x * 2 + (i & 1),
		key.index.y * 2 + ((i >> 1) & 1),
		key.index.z * 2 + ((i >> 2) & 1)) };
}

LodTerrain::NodeKey LodTerrain::GetParent(const NodeKey& key)
{
	// 負の番号でも小さい方へ切り捨てるために、割り算ではなくシフトを使う
	return NodeKey{ key.level + 1, Vector3int(key.index.x >> 1, key.index.y >> 1, key.index.z >> 1) };
}

bool LodTerrain::IsInsideStar(const NodeKey& key)
{
	const int32_t size = 1 << key.level;
	constexpr int32_t kHalf = Constexprs::kStarChunkCount / 2;
	return
		key.index.x * size >= -kHalf && key.index.x * size < kHalf &&
		key.index.z * size >= -kHalf && key.index.z * size < kHalf &&
		key.index.y >= 0 && key.index.y * size < Constexprs::kChunkStackHeight;
}

bool LodTerrain::ShouldSplit(const NodeKey& key) const
{
	if (key.level == 0) return false;

	// 段kのマスを分けるのは、プレイヤーから 半径 x 2^(k-1) チャンク以内の時
	const int32_t size = 1 << key.level;
	const int64_t radiusXZ = static_cast<int64_t>(Constexprs::kLodRadiusXZ) << (key.level - 1);
	const int64_t radiusY = static_cast<int64_t>(Constexprs::kLodRadiusY) << (key.level - 1);
	const int64_t dx = GetGap(key.index.x * size, size, centerChunk_.x);
	const int64_t dy = GetGap(key.index.y * size, size, centerChunk_.y);
	const int64_t dz = GetGap(key.index.z * size, size, centerChunk_.z);
	return dx * dx + dz * dz <= radiusXZ * radiusXZ && dy <= radiusY;
}

bool LodTerrain::HasSurface(const NodeKey& key) const
{
	auto [it, isNew] = surfaceCache_.try_emplace(key, false);
	if (isNew) it->second = ComputeHasSurface(key);
	return it->second;
}

bool LodTerrain::ComputeHasSurface(const NodeKey& key) const
{
	// このマスが占める高さ(bottom以上、top未満。ブロック単位)
	const int32_t voxelSize = 1 << key.level;
	const int32_t bottom = key.index.y * Constexprs::kChunkBlockCountY * voxelSize;
	const int32_t top = bottom + Constexprs::kChunkBlockCountY * voxelSize;

	// マスの横幅は 32ボクセル = 2^5ボクセル なので、表の5つ上の段の1マスとちょうど同じ
	const int32_t tableLevel = key.level + 5;
	int32_t heightMin = std::numeric_limits<int32_t>::max();
	int32_t heightMax = 0;
	for (int32_t x = -1; x <= 1; ++x)
	{
		for (int32_t z = -1; z <= 1; ++z)
		{
			const SurfaceHeightTable::Range range = heightTable_.GetRange(tableLevel, key.index.x + x, key.index.z + z);
			heightMin = std::min(heightMin, range.min);
			heightMax = std::max(heightMax, range.max);
		}
	}

	// 木の高さまで含めても、地表より上
	if (bottom >= heightMax + generator_.GetMaxTreeHeight()) return false;
	// となりまで含めて全部地中(一番下の段は底面が見えるので除く)
	if (bottom > 0 && top + voxelSize <= heightMin) return false;

	return true;
}

std::span<const uint32_t> LodTerrain::FindChunkVoxels(const NodeKey& key, const ChunkMap& chunks)
{
	if (key.level != 0) return {};
	auto it = chunks.find(key.index);
	if (it == chunks.end()) return {};
	return it->second->GetBlockIds();
}

bool LodTerrain::IsNodeReady(const NodeKey& key) const
{
	if (!IsInsideStar(key)) return true;

	if (auto it = nodes_.find(key); it != nodes_.end()) return it->second->IsReady();
	return !HasSurface(key);
}

bool LodTerrain::CanCover(const NodeKey& key) const
{
	if (IsNodeReady(key)) return true;
	if (!ancestors_.contains(key) && !ShouldSplit(key)) return false;

	for (int32_t i = 0; i < 8; ++i)
	{
		if (!CanCover(GetChild(key, i))) return false;
	}
	return true;
}

std::vector<LodTerrain::NodeKey> LodTerrain::GetRoots()
{
	constexpr int32_t kRootSize = 1 << Constexprs::kLodMaxLevel;
	constexpr int32_t kHalfCount = Constexprs::kStarChunkCount / 2 / kRootSize;
	constexpr int32_t kCountY = (Constexprs::kChunkStackHeight + kRootSize - 1) / kRootSize;

	std::vector<NodeKey> roots;
	for (int32_t x = -kHalfCount; x < kHalfCount; ++x)
	{
		for (int32_t y = 0; y < kCountY; ++y)
		{
			for (int32_t z = -kHalfCount; z < kHalfCount; ++z)
			{
				roots.push_back(NodeKey{ Constexprs::kLodMaxLevel, Vector3int(x, y, z) });
			}
		}
	}
	return roots;
}

void LodTerrain::CollectWanted(const NodeKey& key)
{
	if (!IsInsideStar(key)) return;

	if (ShouldSplit(key))
	{
		for (int32_t i = 0; i < 8; ++i) CollectWanted(GetChild(key, i));
		return;
	}
	// プレイヤーの周りは、地中でも掘った跡を描けるように作る
	const bool isActiveChunk = key.level == 0 && activeChunks_.contains(key.index);
	if (!HasSurface(key) && !isActiveChunk) return;

	wantedNodes_.insert(key);
}

void LodTerrain::CollectVisible(const NodeKey& key)
{
	if (!IsInsideStar(key)) return;

	if (ShouldSplit(key))
	{
		// 子が全部描けるようになるまでは、粗い自分を描き続ける
		bool canCover = true;
		for (int32_t i = 0; i < 8 && canCover; ++i) canCover = CanCover(GetChild(key, i));

		if (!canCover && IsNodeReady(key))
		{
			AddVisible(key);
			return;
		}
		for (int32_t i = 0; i < 8; ++i) CollectVisible(GetChild(key, i));
		return;
	}

	if (IsNodeReady(key))
	{
		AddVisible(key);
	}
	else if (ancestors_.contains(key))
	{
		// 自分がまだ描けないなら、残っている細かい子を描き続ける
		for (int32_t i = 0; i < 8; ++i) CollectVisible(GetChild(key, i));
	}
}

void LodTerrain::AddVisible(const NodeKey& key)
{
	if (nodes_.contains(key)) visibleNodes_.insert(key);
}

void LodTerrain::RebuildVisible()
{
	// 作ったノードの先祖に印を付ける
	ancestors_.clear();
	auto MarkAncestors = [&](NodeKey key)
		{
			while (key.level < Constexprs::kLodMaxLevel)
			{
				key = GetParent(key);
				// 印が付いていれば、それより上にも付いている
				if (!ancestors_.insert(key).second) break;
			}
		};
	for (const auto& [key, node] : nodes_) MarkAncestors(key);

	// 今描くマス
	visibleNodes_.clear();
	for (const NodeKey& key : GetRoots()) CollectVisible(key);
}

void LodTerrain::RebuildWanted()
{
	// 遊ぶためにブロックを読み込むのはプレイヤーの周りだけ(地中でも掘れるように読み込む)
	activeChunks_.clear();
	for (int32_t x = -kGameplayRadiusXZ; x <= kGameplayRadiusXZ; ++x)
	{
		for (int32_t y = -kGameplayRadiusY; y <= kGameplayRadiusY; ++y)
		{
			for (int32_t z = -kGameplayRadiusXZ; z <= kGameplayRadiusXZ; ++z)
			{
				const NodeKey key{ 0, centerChunk_ + Vector3int(x, y, z) };
				if (IsInsideStar(key)) activeChunks_.insert(key.index);
			}
		}
	}

	surfaceCache_.clear();
	wantedNodes_.clear();
	for (const NodeKey& key : GetRoots()) CollectWanted(key);

	// まだ無いノードを遠い順に並べる(後ろから作る)
	pendingNodes_.clear();
	for (const NodeKey& key : wantedNodes_)
	{
		if (!nodes_.contains(key)) pendingNodes_.push_back(key);
	}
	auto GetDistance = [&](const NodeKey& key) -> int64_t
		{
			const int32_t size = 1 << key.level;
			const int64_t dx = GetGap(key.index.x * size, size, centerChunk_.x);
			const int64_t dy = GetGap(key.index.y * size, size, centerChunk_.y);
			const int64_t dz = GetGap(key.index.z * size, size, centerChunk_.z);
			return dx * dx + dy * dy + dz * dz;
		};
	std::sort(pendingNodes_.begin(), pendingNodes_.end(), [&](const NodeKey& a, const NodeKey& b) { return GetDistance(a) > GetDistance(b); });
}

void LodTerrain::CreateNodes()
{
	int32_t workingCount = 0;
	for (const auto& [key, node] : nodes_)
	{
		if (!node->IsReady()) ++workingCount;
	}

	while (workingCount < kMaxWorkingNodes && !pendingNodes_.empty())
	{
		const NodeKey key = pendingNodes_.back();
		pendingNodes_.pop_back();
		nodes_[key] = std::make_unique<LodNode>(source_, key.level, key.index, pagePool_, gpuPool_);
		++workingCount;
	}
}

void LodTerrain::RemoveNodes()
{
	for (auto it = nodes_.begin(); it != nodes_.end();)
	{
		const bool isNeeded = wantedNodes_.contains(it->first) || visibleNodes_.contains(it->first);
		if (isNeeded || !it->second->PrepareUnload()) ++it;
		else it = nodes_.erase(it);
	}
}

bool LodTerrain::TryBeginRebake(const std::vector<Vector3int>& chunkPositions, const ChunkMap& chunks)
{
	// 前の作り直しが終わるまで待つ(混ぜると、となりと違う時点の形が並ぶ)
	if (!rebakingNodes_.empty()) return false;

	for (const Vector3int& chunkPos : chunkPositions)
	{
		const NodeKey key{ 0, chunkPos };
		auto it = nodes_.find(key);
		// ノードが無い・まだ面を作り始めていないなら、作り始める時にチャンクを読むので要らない
		if (it == nodes_.end() || !it->second->CanRebake()) continue;

		// 全部同じフレームの中身を写しておく
		it->second->BeginRebake(chunks.at(chunkPos)->GetBlockIds());
		rebakingNodes_.push_back(key);
	}
	return true;
}

void LodTerrain::UpdateRebake()
{
	if (rebakingNodes_.empty()) return;

	// 全部作り終わるまで切り替えない(消えたノードは待たない)
	bool isAllFinished = true;
	for (const NodeKey& key : rebakingNodes_)
	{
		auto it = nodes_.find(key);
		if (it == nodes_.end()) continue;
		if (!it->second->UpdateRebake()) isAllFinished = false;
	}
	if (!isAllFinished) return;

	// 同じフレームでまとめて切り替える
	for (const NodeKey& key : rebakingNodes_)
	{
		if (auto it = nodes_.find(key); it != nodes_.end()) it->second->CommitRebake();
	}
	rebakingNodes_.clear();
}
