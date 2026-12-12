#include "Chunk.h"
#include <Utilities/Json/JsonManager.h>
#include <Utilities/Logger/Logger.h>
#include <Utilities/functions.h>
#include <algorithm>

namespace
{
	// chunkごとに決定論的に乱数を出す（seed + chunk座標で固定化）
	static uint32_t Hash32(uint32_t x)
	{
		x ^= x >> 16;
		x *= 0x7feb352d;
		x ^= x >> 15;
		x *= 0x846ca68b;
		x ^= x >> 16;
		return x;
	}

	static uint32_t MakeChunkSeed(uint32_t seed, const Vector3int& chunkPos)
	{
		uint32_t h = seed;
		h ^= Hash32(static_cast<uint32_t>(chunkPos.x) * 73856093u);
		h ^= Hash32(static_cast<uint32_t>(chunkPos.y) * 19349663u);
		h ^= Hash32(static_cast<uint32_t>(chunkPos.z) * 83492791u);
		return Hash32(h);
	}

	static int32_t RandRange(std::mt19937& rng, int32_t minV, int32_t maxV)
	{
		std::uniform_int_distribution<int32_t> dist(minV, maxV);
		return dist(rng);
	}

	static float Rand01(std::mt19937& rng)
	{
		std::uniform_real_distribution<float> dist(0.0f, 1.0f);
		return dist(rng);
	}

	// ブロックID配列(となり1ブロック分も含む)の番号
	int32_t ToHaloIndex(const Vector3int& localIndex)
	{
		const int32_t sizeX = Constexprs::kChunkBlockCountX + 2;
		const int32_t sizeY = Constexprs::kChunkBlockCountY + 2;
		return (localIndex.x + 1) + ((localIndex.y + 1) * sizeX) + ((localIndex.z + 1) * sizeX * sizeY);
	}
}

Chunk::Chunk(const TerrainGenerator& generator, const Vector3int& chunkIndex)
	: chunkIndex_(chunkIndex)
{
	// 地形生成
	CreateChunkData(generator);
}

Chunk::~Chunk() {}

#pragma region 地形生成

// チャンクデータ生成
void Chunk::CreateChunkData(const TerrainGenerator& generator)
{
	// 既にセーブデータが存在している場合		(Jsonに沿ってチャンクデータを生成)
	//CreateChunkDataFromJson();
	// 新規生成の場合							(ノイズに沿ってチャンクデータを生成)
	CreateChunkDataNewly(generator);
}

// Jsonから読み込まれたデータを元にチャンクデータを生成
void Chunk::CreateChunkDataFromJson()
{
	/// この変数をヘッダーに
	//std::unordered_map<BlockID, std::vector<Vector3int>> blockPositions_;

	//// blockPositions_ に基づいてブロックを生成
	//for (const auto& [blockID, positions] : blockPositions_)
	//{
	//	for (const auto& pos : positions)
	//	{
	//		if (blocks_[pos.x][pos.y][pos.z].GetBlockID() != BlockID::Air)
	//		{
	//			Logger::Log("セーブデータの破損：ブロックの重複配置");
	//			DebugBreak();
	//			continue;
	//		}
	//	
	//		SetBlock(pos, blockID);
	//	}
	//}
}

/// 新規生成されたチャンクデータを作成
void Chunk::CreateChunkDataNewly(const TerrainGenerator& generator)
{
	// 段0のノードと同じ式で作る
	generator.CreateChunkVoxels(chunkIndex_, blockIds_);

	// 3次元配列に写す
	for (int32_t x = 0; x < Constexprs::kChunkBlockCountX; ++x)
	{
		for (int32_t y = 0; y < Constexprs::kChunkBlockCountY; ++y)
		{
			for (int32_t z = 0; z < Constexprs::kChunkBlockCountZ; ++z)
			{
				blocks_[x][y][z] = static_cast<BlockID>(blockIds_[ToHaloIndex(Vector3int(x, y, z))]);
			}
		}
	}

	//GenerateOres(param);
}

/// 鉱石生成
void Chunk::GenerateOres(const NoiseParameter& param)
{
	// chunkごと固定の乱数（同じseed＆chunkPosなら必ず同じ鉱脈）
	std::mt19937 rng(MakeChunkSeed(param.seed, chunkIndex_));

	auto ClampY = [&](int32_t& minY, int32_t& maxY)
		{
			minY = std::max(0, minY);
			maxY = std::min(Constexprs::kChunkBlockCountY - 1, maxY);
			if (minY > maxY) std::swap(minY, maxY);
		};

	// 6近傍ランダムウォーク鉱脈
	auto CarveVeins = [&](BlockID oreId, int32_t veinsPerChunk, int32_t sizeMean, int32_t sizeRand, int32_t minY, int32_t maxY)
		{
			if (veinsPerChunk <= 0) return;
			if (sizeMean <= 0) return;

			ClampY(minY, maxY);

			static const int32_t dx[6] = { -1, 1, 0, 0, 0, 0 };
			static const int32_t dy[6] = { 0, 0, -1, 1, 0, 0 };
			static const int32_t dz[6] = { 0, 0, 0, 0, -1, 1 };

			for (int32_t v = 0; v < veinsPerChunk; ++v)
			{
				int32_t x = RandRange(rng, 0, Constexprs::kChunkBlockCountX - 1);
				int32_t y = RandRange(rng, minY, maxY);
				int32_t z = RandRange(rng, 0, Constexprs::kChunkBlockCountZ - 1);

				int32_t veinSize = sizeMean + RandRange(rng, -sizeRand, sizeRand);
				if (veinSize < 1) veinSize = 1;

				for (int32_t i = 0; i < veinSize; ++i)
				{
					// Stone のみ置換（Bedrock/Dirt/Lawnは壊さない）
					if (blocks_[x][y][z] == BlockID::Stone)
					{
						SetBlock(Vector3int(x, y, z), oreId);
					}

					// 次へ（ランダムウォーク）
					const int32_t dir = RandRange(rng, 0, 5);
					x = std::min(Constexprs::kChunkBlockCountX - 1, std::max(0, x + dx[dir]));
					y = std::min(Constexprs::kChunkBlockCountY - 1, std::max(0, y + dy[dir]));
					z = std::min(Constexprs::kChunkBlockCountZ - 1, std::max(0, z + dz[dir]));

					// 高さ帯から外れたら戻す（分布を安定させる）
					if (y < minY) y = minY;
					if (y > maxY) y = maxY;
				}
			}
		};

	CarveVeins(BlockID::Iron,
		param.ironVeinsPerChunk,
		param.ironVeinSizeMean,
		param.ironVeinSizeRand,
		param.ironMinY,
		param.ironMaxY);

	CarveVeins(BlockID::Diamond,
		param.diamondVeinsPerChunk,
		param.diamondVeinSizeMean,
		param.diamondVeinSizeRand,
		param.diamondMinY,
		param.diamondMaxY);
}
// 木生成
void Chunk::GenerateTrees(const NoiseParameter& param)
{
	std::mt19937 rng(MakeChunkSeed(param.seed ^ 0xA53A9C1Du, chunkIndex_));

	// 指定座標のLawnの一番上のY座標を取得
	auto FindSurfaceY_Lawn = [&](int32_t x, int32_t z) -> int32_t
		{
			for (int32_t y = Constexprs::kChunkBlockCountY - 1; y >= 0; --y)
			{
				if (blocks_[x][y][z] == BlockID::Grass) return y;
			}
			return -1;
		};

	// 指定位置に幹を立てられるか
	auto CanPlaceTrunk = [&](int32_t x, int32_t y0, int32_t z, int32_t height) -> bool
		{
			if (y0 < 0 || y0 + height >= Constexprs::kChunkBlockCountY) return false;
			for (int32_t y = y0; y < y0 + height; ++y)
			{
				if (blocks_[x][y][z] != BlockID::Air) return false;
			}
			return true;
		};

	// 指定位置に幹を生成した場合葉がチャンク内に収まるか
	auto CanPlaceLeaves = [&](int32_t x, int32_t z, int32_t trunkTopY, int32_t leafRadius) -> bool
		{
			if (trunkTopY - leafRadius < 0) return false;
			if (trunkTopY + leafRadius >= Constexprs::kChunkBlockCountY) return false;
			if (x - leafRadius < 0) return false;
			if (x + leafRadius >= Constexprs::kChunkBlockCountX) return false;
			if (z - leafRadius < 0) return false;
			if (z + leafRadius >= Constexprs::kChunkBlockCountZ) return false;
			return true;
		};

	for (int32_t x = 0; x < Constexprs::kChunkBlockCountX; ++x)
	{
		for (int32_t z = 0; z < Constexprs::kChunkBlockCountZ; ++z)
		{
			if (Rand01(rng) > param.treeChancePerColumn) continue;

			const int32_t groundY = FindSurfaceY_Lawn(x, z);
			if (groundY < 0) continue;

			const int32_t trunkY0 = groundY + 1;
			const int32_t trunkH = RandRange(rng, param.treeHeightMin, param.treeHeightMax);

			// 葉半径
			const int32_t leafRadius = RandRange(rng, param.leafRadiusMin, param.leafRadiusMax);
			const int32_t leafCenterY = trunkY0 + trunkH - 1;

			// チャンク内に収まる木だけ作る
			if (!CanPlaceTrunk(x, trunkY0, z, trunkH)) continue;
			if (!CanPlaceLeaves(x, z, leafCenterY, leafRadius)) continue;
			if (!CanPlaceLeaves(x, z, trunkY0 + trunkH - 1, param.leafRadiusMax)) continue;

			// 幹
			for (int32_t y = trunkY0; y < trunkY0 + trunkH; ++y)
			{
				SetBlock(Vector3int(x, y, z), BlockID::Wood);
			}

			// 葉（幹先端に球っぽく）
			for (int32_t ly = leafCenterY - leafRadius; ly <= leafCenterY + leafRadius; ++ly)
			{
				if (ly < 0 || ly >= Constexprs::kChunkBlockCountY) continue;

				for (int32_t lx = x - leafRadius; lx <= x + leafRadius; ++lx)
				{
					if (lx < 0 || lx >= Constexprs::kChunkBlockCountX) continue;

					for (int32_t lz = z - leafRadius; lz <= z + leafRadius; ++lz)
					{
						if (lz < 0 || lz >= Constexprs::kChunkBlockCountZ) continue;

						const int32_t dx0 = lx - x;
						const int32_t dy0 = ly - leafCenterY;
						const int32_t dz0 = lz - z;

						// 球っぽい形
						if (dx0 * dx0 + dy0 * dy0 + dz0 * dz0 > leafRadius * leafRadius + 1) continue;

						// 空気だけ葉にする（地形と幹を潰さない）
						if (blocks_[lx][ly][lz] == BlockID::Air)
						{
							SetBlock(Vector3int(lx, ly, lz), BlockID::Leaf);
						}
					}
				}
			}
		}
	}
}

#pragma endregion

#pragma region 隣接チャンク

// 隣接チャンクを設定
void Chunk::SetNeighborChunk(DirectionXYZ direction, Chunk* neighbor)
{
	if (direction == DirectionXYZ::None) return;
	neighbors_[static_cast<size_t>(direction)] = neighbor;

	if (neighbor)
	{
		switch (direction)
		{
		case DirectionXYZ::Left:
		case DirectionXYZ::Right:
		{
			const int32_t haloX = (direction == DirectionXYZ::Left) ? -1 : Constexprs::kChunkBlockCountX;
			const int32_t neighborX = (direction == DirectionXYZ::Left) ? Constexprs::kChunkBlockCountX - 1 : 0;
			for (int32_t y = 0; y < Constexprs::kChunkBlockCountY; ++y)
				for (int32_t z = 0; z < Constexprs::kChunkBlockCountZ; ++z)
					SetBlockIDs(Vector3int(haloX, y, z), neighbor->blocks_[neighborX][y][z]);
			break;
		}
		case DirectionXYZ::Back:
		case DirectionXYZ::Front:
		{
			const int32_t haloZ = (direction == DirectionXYZ::Back) ? -1 : Constexprs::kChunkBlockCountZ;
			const int32_t neighborZ = (direction == DirectionXYZ::Back) ? Constexprs::kChunkBlockCountZ - 1 : 0;
			for (int32_t x = 0; x < Constexprs::kChunkBlockCountX; ++x)
				for (int32_t y = 0; y < Constexprs::kChunkBlockCountY; ++y)
					SetBlockIDs(Vector3int(x, y, haloZ), neighbor->blocks_[x][y][neighborZ]);
			break;
		}
		case DirectionXYZ::Down:
		case DirectionXYZ::Up:
		{
			const int32_t haloY = (direction == DirectionXYZ::Down) ? -1 : Constexprs::kChunkBlockCountY;
			const int32_t neighborY = (direction == DirectionXYZ::Down) ? Constexprs::kChunkBlockCountY - 1 : 0;
			for (int32_t x = 0; x < Constexprs::kChunkBlockCountX; ++x)
				for (int32_t z = 0; z < Constexprs::kChunkBlockCountZ; ++z)
					SetBlockIDs(Vector3int(x, haloY, z), neighbor->blocks_[x][neighborY][z]);
			break;
		}
		default:
			break;
		}
	}
}
// 隣接チャンクが存在するか(生成済か)
bool Chunk::IsNeighborExist(DirectionXYZ direction)
{
	return neighbors_[static_cast<size_t>(direction)] != nullptr;
}

#pragma endregion

BlockID* Chunk::GetBlockID(const Vector3int& pos)
{
	return &blocks_[pos.x][pos.y][pos.z];
}
BlockID* Chunk::GetBlockIDHelloNeighbor(const Vector3int& index)
{
	// チャンク内
	if (0 <= index.x && index.x < Constexprs::kChunkBlockCountX &&
		0 <= index.y && index.y < Constexprs::kChunkBlockCountY &&
		0 <= index.z && index.z < Constexprs::kChunkBlockCountZ)
	{
		return &blocks_[index.x][index.y][index.z];
	}

	Chunk* targetChunk = nullptr;
	Vector3int localIndex = index;

	if (localIndex.x < 0)
	{
		targetChunk = neighbors_[static_cast<size_t>(DirectionXYZ::Left)];
		if (!targetChunk) return nullptr;
		localIndex.x += Constexprs::kChunkBlockCountX; // -1 -> Constexprs::kChunkBlockCountX-1
	}
	else if (localIndex.x >= Constexprs::kChunkBlockCountX)
	{
		targetChunk = neighbors_[static_cast<size_t>(DirectionXYZ::Right)];
		if (!targetChunk) return nullptr;
		localIndex.x -= Constexprs::kChunkBlockCountX; // Constexprs::kChunkBlockCountX -> 0
	}
	else if (localIndex.z < 0)
	{
		targetChunk = neighbors_[static_cast<size_t>(DirectionXYZ::Back)];
		if (!targetChunk) return nullptr;
		localIndex.z += Constexprs::kChunkBlockCountZ; // -1 -> Constexprs::kChunkBlockCountZ-1
	}
	else if (localIndex.z >= Constexprs::kChunkBlockCountZ)
	{
		targetChunk = neighbors_[static_cast<size_t>(DirectionXYZ::Front)];
		if (!targetChunk) return nullptr;
		localIndex.z -= Constexprs::kChunkBlockCountZ; // Constexprs::kChunkBlockCountZ -> 0
	}
	else if (localIndex.y < 0)
	{
		targetChunk = neighbors_[static_cast<size_t>(DirectionXYZ::Down)];
		if (!targetChunk) return nullptr;
		localIndex.y += Constexprs::kChunkBlockCountY; // -1 -> Constexprs::kChunkBlockCountY-1
	}
	else if (localIndex.y >= Constexprs::kChunkBlockCountY)
	{
		targetChunk = neighbors_[static_cast<size_t>(DirectionXYZ::Up)];
		if (!targetChunk) return nullptr;
		localIndex.y -= Constexprs::kChunkBlockCountY; // Constexprs::kChunkBlockCountY -> 0
	}
	else targetChunk = this;

	return targetChunk->GetBlockID(localIndex);
}

void Chunk::SetBlock(const Vector3int& localIndex, const BlockID id)
{
	// 3次元配列に入れる
	blocks_[localIndex.x][localIndex.y][localIndex.z] = id;
	// 1次元配列に入れる
	SetBlockIDs(localIndex, id);

	// マップ端のブロックを更新した場合隣接チャンクも更新する
	if (localIndex.x == 0)                       PushToNeighborHalo(DirectionXYZ::Left, localIndex, id);
	if (localIndex.x == Constexprs::kChunkBlockCountX - 1) PushToNeighborHalo(DirectionXYZ::Right, localIndex, id);
	if (localIndex.z == 0)                       PushToNeighborHalo(DirectionXYZ::Back, localIndex, id);
	if (localIndex.z == Constexprs::kChunkBlockCountZ - 1) PushToNeighborHalo(DirectionXYZ::Front, localIndex, id);
	if (localIndex.y == 0)                       PushToNeighborHalo(DirectionXYZ::Down, localIndex, id);
	if (localIndex.y == Constexprs::kChunkBlockCountY - 1) PushToNeighborHalo(DirectionXYZ::Up, localIndex, id);
}
void Chunk::SetBlockIDs(const Vector3int& localIndex, BlockID id)
{
	// 変わらない時は作り直さない(となりとつないだ時に、同じ値を写すことが多い)
	uint32_t& blockId = blockIds_[ToHaloIndex(localIndex)];
	if (blockId == static_cast<uint32_t>(id)) return;

	blockId = static_cast<uint32_t>(id);
	blockIdsDirty_ = true;
}

void Chunk::ApplyEdit(const Vector3int& localIndex, BlockID id)
{
	blocks_[localIndex.x][localIndex.y][localIndex.z] = id;
	SetBlockIDs(localIndex, id);
}

void Chunk::PushToNeighborHalo(DirectionXYZ direction, const Vector3int& localIndex, BlockID id)
{
	Chunk* neighbor = neighbors_[static_cast<size_t>(direction)];
	if (!neighbor) return;

	// 隣接チャンクから見た時のローカル座標に変換する
	Vector3int neighborLocal = localIndex;
	switch (direction)
	{
	case DirectionXYZ::Left:  neighborLocal.x = Constexprs::kChunkBlockCountX; break;
	case DirectionXYZ::Right: neighborLocal.x = -1;                  break;
	case DirectionXYZ::Back:  neighborLocal.z = Constexprs::kChunkBlockCountZ; break;
	case DirectionXYZ::Front: neighborLocal.z = -1;                  break;
	case DirectionXYZ::Down:  neighborLocal.y = Constexprs::kChunkBlockCountY; break;
	case DirectionXYZ::Up:    neighborLocal.y = -1;                  break;
	default: return;
	}

	neighbor->SetBlockIDs(neighborLocal, id);
}
