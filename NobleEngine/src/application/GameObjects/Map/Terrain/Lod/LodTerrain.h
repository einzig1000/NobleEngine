#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/Map/Terrain/Lod/SurfaceHeightTable.h>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Chunk;
class LodNode;
class FaceDataPagePool;
class ChunkGpuSlotPool;

/// <summary>
/// 距離に応じて地形の荒さを選ぶクラス
/// 星全体を八分木で分け、プレイヤーに近い所ほど細かく分ける。一番細かい段(0)がチャンク、それより粗い段がLodNode
/// </summary>
class LodTerrain
{
public:
	using ChunkMap = std::unordered_map<Vector3int, std::unique_ptr<Chunk>, Vector3intHash>;

	LodTerrain(const TerrainGenerator& generator, FaceDataPagePool* pagePool, ChunkGpuSlotPool* gpuPool);
	~LodTerrain();

	// 使える状態か(高さの表が完成するまでは使えない)
	bool IsReady() const { return heightTable_.IsReady(); }

	// centerChunk : プレイヤーがいるチャンク , chunks : 読み込み済みのチャンク
	void Update(int32_t cameraID, const Vector3int& centerChunk, const ChunkMap& chunks);
	void Draw(int32_t renderTargetID);
	void DrawImGui();

	// 読み込み済みのチャンクが増減した / 描ける状態になった時に呼ぶ
	void MarkDirty() { isDirty_ = true; }

	// 更新するべきチャンク(無ければ生成する)
	const std::unordered_set<Vector3int, Vector3intHash>& GetActiveChunks() const { return activeChunks_; }
	// 描くチャンク
	const std::vector<Vector3int>& GetVisibleChunks() const { return visibleChunks_; }

private:
	// 八分木の1マス(level = 0 がチャンク)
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

	// このマスをそのまま描けるか(描く物が無い場合も true)
	bool IsNodeReady(const NodeKey& key, const ChunkMap& chunks) const;
	// このマスの範囲を、自分か子孫で隙間なく描けるか
	bool CanCover(const NodeKey& key, const ChunkMap& chunks) const;

	// 星全体を覆う一番粗いマス
	static std::vector<NodeKey> GetRoots();
	// 欲しいマスを集める
	void CollectWanted(const NodeKey& key);
	// 今描くマスを集める
	void CollectVisible(const NodeKey& key, const ChunkMap& chunks);
	void AddVisible(const NodeKey& key, const ChunkMap& chunks);

	// 欲しいマスを選び直す(プレイヤーがチャンクをまたいだ時)
	void RebuildWanted();
	// 描くマスを選び直す(何かが描けるようになった時)
	void RebuildVisible(const ChunkMap& chunks);
	// 足りないノードを作り始める
	void CreateNodes();
	// 要らなくなったノードを消す
	void RemoveNodes();

private:
	const TerrainGenerator& generator_;
	FaceDataPagePool* pagePool_ = nullptr;
	ChunkGpuSlotPool* gpuPool_ = nullptr;

	// 地表の高さの表(nodes_より先に作り、後に壊す)
	SurfaceHeightTable heightTable_;

	// 作ったノード
	std::unordered_map<NodeKey, std::unique_ptr<LodNode>, NodeKeyHash> nodes_;
	// 欲しいノードとチャンク
	std::unordered_set<NodeKey, NodeKeyHash> wantedNodes_;
	std::unordered_set<Vector3int, Vector3intHash> wantedChunks_;
	// まだ作っていないノード(後ろほど近い)
	std::vector<NodeKey> pendingNodes_;
	// 描くノード
	std::unordered_set<NodeKey, NodeKeyHash> visibleNodes_;
	// 作ったノード・チャンクを子孫に持つマス(持たないマスの中は調べなくてよい)
	std::unordered_set<NodeKey, NodeKeyHash> ancestors_;
	// HasSurfaceの結果を覚えておく
	mutable std::unordered_map<NodeKey, bool, NodeKeyHash> surfaceCache_;

	std::unordered_set<Vector3int, Vector3intHash> activeChunks_;
	std::vector<Vector3int> visibleChunks_;

	Vector3int centerChunk_;
	bool hasCenter_ = false;
	bool isDirty_ = true;
};
