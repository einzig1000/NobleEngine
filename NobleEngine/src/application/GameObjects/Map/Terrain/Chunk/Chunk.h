#pragma once
#include <span>
#include <Game.h>
#include <Utilities/PerlinNoise.h>
#include <definition/definition.h>
#include <Math/Direction.h>
#include <GameObjects/Map/Terrain/TerrainDataManager/TerrainDataManager.h>

class FaceDataPagePool;
class VoxelGpuPool;
class VoxelDrawList;

/// <summary>
/// 1x1x1のブロック配列を持つチャンク1個分のクラス
/// データのみ保持する
/// </summary>
class Chunk
{
public:
	Chunk(const TerrainGenerator& generator, const Vector3int& chunkIndex);
	~Chunk();

	// 隣接チャンク管理
	void SetNeighborChunk(DirectionXYZ direction, Chunk* neighbor);
	bool IsNeighborExist(DirectionXYZ direction);

	// 指定座標のブロックを取得する
	BlockID* GetBlockID(const Vector3int& index);
	BlockID* GetBlockIDHelloNeighbor(const Vector3int& index);

	// ブロック設置(置換)
	void SetBlock(const Vector3int& localIndex, const BlockID id);
	void SetBlockIDs(const Vector3int& localIndex, BlockID id);
	void PushToNeighborHalo(DirectionXYZ direction, const Vector3int& localIndex, const BlockID id);

	// 記録しておいた変更を書き戻す(生成直後、隣と接続する前に使う。隣のhaloには触らない)
	void ApplyEdit(const Vector3int& localIndex, BlockID id);

	// となり1ブロック分も含めたブロックID配列(34x66x34)
	std::span<const uint32_t> GetBlockIds() const { return blockIds_; }
	// ブロックID配列が書き換わったか(段0のノードに作り直してもらう)
	bool IsBlockIdsDirty() const { return blockIdsDirty_; }
	void ClearBlockIdsDirty() { blockIdsDirty_ = false; }

private:
	// 地形生成
	void CreateChunkData(const TerrainGenerator& generator);
	void CreateChunkDataFromJson();		// Jsonからチャンクデータを読み込み
	void CreateChunkDataNewly(const TerrainGenerator& generator);	// 新規生成チャンクデータ作成
	void GenerateOres(const NoiseParameter& param);	// 鉱石を生成
	void GenerateTrees(const NoiseParameter& param);// 木を生成


private:

	// 隣接チャンク static_cast<size_t>(DirectionXYZ)でアクセス
	Chunk* neighbors_[6] = {};
	// チャンク情報
	Vector3int chunkIndex_;
	// ブロックデータ配列
	BlockID blocks_[Constexprs::kChunkBlockCountX][Constexprs::kChunkBlockCountY][Constexprs::kChunkBlockCountZ];
	uint32_t blockIds_[Constexprs::kMaxBlocksPerChunkPlusHalo];
	// ブロックID配列更新フラグ
	bool blockIdsDirty_ = false;
};

