#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/Map/Terrain/Lod/SurfaceHeightTable.h>
#include <GameObjects/Map/Terrain/VoxelSource/VoxelSource.h>
#include <memory>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Chunk;
class LodNode;
class FaceDataPagePool;
class VoxelGpuPool;
class VoxelDrawList;

/// <summary>
/// 距離に応じて地形の荒さを選ぶクラス
/// 星全体を八分木で分けプレイヤーに近い所ほど細かく分ける。一番細かい段(0)はチャンク1個と同じ大きさ
/// 描くのは全部LodNodeでChunkは遊ぶための本物のブロックだけを持つ
/// </summary>
class LodTerrain
{
public:
	using ChunkMap = std::unordered_map<Vector3int, std::unique_ptr<Chunk>, Vector3intHash>;

	LodTerrain(const TerrainGenerator& generator, FaceDataPagePool* pagePool, VoxelGpuPool* gpuPool);
	~LodTerrain();

	// 使える状態か(高さの表が完成するまでは使えない)
	bool IsReady() const { return heightTable_.IsReady(); }
	// 星全体の壊せる地面のブロック数(IsReadyがtrueになってから使う)
	uint64_t GetGroundBlockCount() const { return heightTable_.GetGroundBlockCount(); }

	// centerChunk : プレイヤーがいるチャンク , chunks : 読み込み済みのチャンク
	void Update(int32_t cameraID, const Vector3int& centerChunk, const ChunkMap& chunks);
	// 描くノードを描画リストに載せる
	void Draw(VoxelDrawList& drawList);
	void DrawImGui();


	/// <summary>
	/// 書き換わったチャンクの段0のノードを作り直し始める
	/// 作り直し中も今の面を描き続け、全部そろったら同じフレームで切り替える
	/// </summary>
	/// <param name="chunkPositions">書き換わったチャンク</param>
	/// <param name="chunks">読み込み済みのチャンク</param>
	/// <returns>前の作り直しが終わっていなければfalse(次のフレームでもう一度呼ぶ)</returns>
	bool TryBeginRebake(const std::vector<Vector3int>& chunkPositions, const ChunkMap& chunks);
	
	// ブロックを読み込むチャンク(無ければ生成する)
	const std::unordered_set<Vector3int, Vector3intHash>& GetActiveChunks() const { return activeChunks_; }

private:
	// 八分木の1マス(段0がチャンクと同じ大きさ)
	struct NodeKey
	{
		int32_t level = 0;
		Vector3int index;
		bool operator==(const NodeKey& rhs) const { return level == rhs.level && index == rhs.index; }
	};
	struct NodeKeyHash
	{
		std::size_t operator()(const NodeKey& key) const noexcept
		{
			return Vector3intHash()(key.index) * 31 + static_cast<std::size_t>(key.level);
		}
	};

	// 8つに分けた子の1つ
	static NodeKey GetChild(const NodeKey& key, int32_t i);
	// 自分を含む1段粗いマス
	static NodeKey GetParent(const NodeKey& key);
	// 星の中にあるか
	static bool IsInsideStar(const NodeKey& key);
	// プレイヤーに近いので子に分けるべきか
	bool ShouldSplit(const NodeKey& key) const;
	// 地表がかかっているか(空だけ・地中だけのマスは描く面が無い)
	bool HasSurface(const NodeKey& key) const;
	bool ComputeHasSurface(const NodeKey& key) const;
	// 読み込み済みのチャンクの中身(段0でチャンクがある時だけ)
	static std::span<const uint32_t> FindChunkVoxels(const NodeKey& key, const ChunkMap& chunks);

	// このマスをそのまま描けるか(描く物が無い場合も true)
	bool IsNodeReady(const NodeKey& key) const;
	// このマスの範囲を、自分か子孫で隙間なく描けるか
	bool CanCover(const NodeKey& key) const;

	// 星全体を覆う一番粗いマス
	static std::vector<NodeKey> GetRoots();
	// 欲しいマスを集める
	void CollectWanted(const NodeKey& key);
	// 今描くマスを集める
	void CollectVisible(const NodeKey& key);
	void AddVisible(const NodeKey& key);

	// 欲しいマスを選び直す(プレイヤーがチャンクをまたいだ時)
	void RebuildWanted();
	// 描くマスを選び直す(何かが描けるようになった時)
	void RebuildVisible();
	// 足りないノードを作り始める
	void CreateNodes();
	// 要らなくなったノードを消す
	void RemoveNodes();
	// 作り直しを進め、全部終わったら同じフレームで切り替える
	void UpdateRebake();

private:
	const TerrainGenerator& generator_;
	FaceDataPagePool* pagePool_ = nullptr;
	VoxelGpuPool* gpuPool_ = nullptr;

	// 地表の高さの表(nodes_より先に作り、後に壊す)
	SurfaceHeightTable heightTable_;
	// ノードの中身を作る役(heightTable_を使うので後に作る)
	VoxelSource source_;

	// 作ったノード
	std::unordered_map<NodeKey, std::unique_ptr<LodNode>, NodeKeyHash> nodes_;
	// 欲しいノード
	std::unordered_set<NodeKey, NodeKeyHash> wantedNodes_;
	// まだ作っていないノード(後ろほど近い)
	std::vector<NodeKey> pendingNodes_;
	// 描くノード
	std::unordered_set<NodeKey, NodeKeyHash> visibleNodes_;
	// 作ったノードを子孫に持つマス(持たないマスの中は調べなくてよい)
	std::unordered_set<NodeKey, NodeKeyHash> ancestors_;
	// HasSurfaceの結果を覚えておく
	mutable std::unordered_map<NodeKey, bool, NodeKeyHash> surfaceCache_;
	// 作り直し中のノード(全部終わるまで切り替えない)
	std::vector<NodeKey> rebakingNodes_;

	std::unordered_set<Vector3int, Vector3intHash> activeChunks_;

	Vector3int centerChunk_;
	bool hasCenter_ = false;
	bool isDirty_ = true;

};
