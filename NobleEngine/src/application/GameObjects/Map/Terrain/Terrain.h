#pragma once
#include <string>
#include <Game.h>
#include <unordered_set>
#include <unordered_map>
#include <memory>
#include <definition/definition.h>
#include <GameObjects/Map/Terrain/TerrainDataManager/TerrainDataManager.h>
#include <GameObjects/Map/Terrain/FaceDataPagePool/FaceDataPagePool.h>
#include <GameObjects/Map/Terrain/VoxelGpuPool/VoxelGpuPool.h>
#include <GameObjects/Map/Terrain/VoxelMesh/VoxelDrawList.h>

class Chunk;
class ICharacter;
class EventBus;
class LodTerrain;

class Terrain
{
public:
	// BlockDestroyedイベントで送るデータ
	struct BlockDestroyedData
	{
		BlockID id = BlockID::Air;	// 壊れたブロック
		Vector3 position;			// ブロック座標
	};
	// StarMiningProgressChangedイベントで送るデータ
	struct StarMiningProgressData
	{
		uint64_t minedBlockCount = 0;	// 壊した数
		uint64_t totalBlockCount = 0;	// 星全体の数
	};


	Terrain();
	~Terrain();
	void Initialize();
	void SetEventBus(EventBus* eventBus) { eventBus_ = eventBus; }

	void Update(int32_t cameraID);
	void Draw(int32_t renderTargetID);
	void DrawImGui();

	// マップのシード値を設定する
	void SetSeed(uint32_t seed);

	// 指定範囲内のブロックを一括で置き換える
	void ReplaceBlockInAABB(const AABB& aabb, BlockID id, float power);
	void ReplaceBlockInOBB(const OBB& obb, BlockID id, float power);
	void ReplaceBlockInSphere(const Sphere& sphere, BlockID id, float power);

	// 指定位置のブロックを置き換える 
	bool ReplaceBlock(const LookAtBlock& lab, BlockID id, float power);
	bool ReplaceBlock(const Vector3int& chunkPos, const Vector3int& localIndex, BlockID id, float power);
	bool ReplaceBlock(const Vector3& position, BlockID id, float power);

	// 指定座標ブロックのワールドAABB/ワールドSphereを取得
	AABB GetAABB(const Vector3int& chunkPos, const Vector3int& index) const;
	AABB GetAABB(const Vector3& position) const;
	Sphere GetSphere(const Vector3int& chunkPos, const Vector3int& index) const;

	// ワールド座標からチャンクの整数座標/ブロックのチャンク内整数座標を取得
	Vector3int ChunkIndexByPosition(const Vector3& position) const;
	Vector3int BlockIndexByPosition(const Vector3& position) const;


	/// <summary>
	/// 強くなった自分で衝突判定再設計
	/// </summary>
	/// <param name="aabb">キャラクター衝突判定AABB</param>
	/// <param name="movement">申請移動量(衝突していた場合修正される)</param>
	void SweepAABB(const AABB& aabb, Vector3& movement);

	/// <summary>
	/// 指定ブロック分進めるか。
	/// </summary>
	/// <param name="aabb">キャラクター衝突判定AABB</param>
	/// <param name="face">衝突判定したい面</param>
	/// <param name="layerCount">何層分進むか</param>
	/// <returns>何層分進めたか</returns>
	int32_t SweepAABB(const AABB& aabb, AABBFace face, int32_t layerCount) const;

	/// <summary>
	// 強くなった自分で衝突判定再設計
	/// </summary>
	/// <param name="aabb">キャラクター衝突判定AABB</param>
	/// <param name="movement">申請移動量(衝突していた場合修正される)</param>
	/// <param name="stepUpHeight">接地中に自動で登れる段差の高さ(0なら登らない)</param>
	/// <param name="stepDownHeight">接地中に床へ吸着して降りられる段差の高さ(0なら吸着しない)</param>
	void SweepAABB(const AABB& aabb, Vector3& movement, float stepUpHeight, float stepDownHeight);

	/// <summary>
	/// aabbをaxis方向にmoveだけ動かしたとき、ブロックにめり込まずに進める移動量を返す
	/// </summary>
	/// <param name="aabb">キャラクター衝突判定AABB</param>
	/// <param name="axis">0:X 1:Y 2:Z</param>
	/// <param name="move">申請移動量</param>
	/// <returns>実際に進める移動量</returns>
	float SweepAxis(const AABB& aabb, int32_t axis, float move) const;

	// ワールドのブロック番号の位置にブロックがあるか(チャンクが無い所は空気扱い)
	bool IsSolidBlock(int32_t x, int32_t y, int32_t z) const;

	



	// 指定AABBにキャラがあるか
	bool IsOverlappingAnyCharacter(const AABB& aabb) const;

	// レイとブロックの交差判定（衝突ブロックを返す）
	std::optional<LookAtBlock> GetBlockByCrossedRay(const Ray& ray, const float maxDistance) const;
	// ブロック/キャラのうち最初に当たったものを返す
	RayHitResult GetFirstHitByRay(const Ray& ray, float maxDistance, const ICharacter* ignore) const;
	// レイとブロックの交差判定（衝突座標を返す）
	std::optional<Vector3> GetPositionByCrossedRay(const Ray& ray) const;


	// チャンク取得
	Chunk* GetChunk(const Vector3int& chunkPos) const;
	// 欲しいチャンクが存在しなければスケジュールに登録
	void EnsureChunkScheduled(const Vector3int& chunkPos);
	// スケジュールに登録されたチャンクを1つ生成
	void ProcessChunkGeneration(const Vector3int& cameraChunkPos);

	// このチャンクを消すべきか
	bool ShouldUnload(const Vector3int& chunkPos) const;

	// キャラクター登録/解除
	void RegisterCharacter(ICharacter* c);
	void UnregisterCharacter(ICharacter* c);


	const TerrainDataManager* GetTerrainDataManager() const { return &terrainDataManager_; }

private:

	// 距離に応じて荒さを変えながら更新/描画する
	void UpdateLod(int32_t cameraID);

	// アンロード待ちのチャンクを消す
	void UnloadChunks();

	// 予約されているチャンクをgenerationBudgetMs_以内に最大限作る
	void ProcessChunkGenerationWithBudget();

	// プレイヤーが変更したブロックを記録する
	void RecordEdit(const Vector3int& chunkPos, const Vector3int& localIndex, BlockID id);

	// 星の採掘率が変わっていたら知らせる
	void NotifyMiningProgress();

private:
	EventBus* eventBus_ = nullptr;
	// 地形の完成を知らせたか
	bool isReadyNotified_ = false;
	// 壊した地面のブロック数
	uint64_t minedBlockCount_ = 0;
	// まだ知らせていない採掘率の変化があるか
	bool isMiningProgressDirty_ = true;

	// マップデータ
	std::unordered_map<Vector3int, std::unique_ptr<Chunk>, Vector3intHash> chunks;
	// スケジュール中チャンク集合
	std::unordered_set<Vector3int, Vector3intHash> chunkScheduled_;
	// プレイヤーが変更したブロック [チャンク座標][チャンク内番号] = ブロック
	std::unordered_map<Vector3int, std::unordered_map<uint32_t, BlockID>, Vector3intHash> editedBlocks_;

	// 露出面データプール
	std::unique_ptr<FaceDataPagePool> facePagePool_;
	// 面を作る・描くためのGPUリソースのプール
	std::unique_ptr<VoxelGpuPool> gpuPool_;
	// 地形をまとめて描く描画表
	std::unique_ptr<VoxelDrawList> drawList_;

	// 1フレームでチャンク生成に使ってよい時間(ms)
	float generationBudgetMs_ = 10.0f;
	// 直前のフレームで生成した数と、かかった時間(デバッグ表示用)
	int32_t lastGeneratedCount_ = 0;
	float lastGenerationMs_ = 0.0f;



	// キャラクター管理
	std::vector<ICharacter*> characters_;

	// マップ生成器
	TerrainDataManager terrainDataManager_;

	// マップ中心座標
	Vector3int centerChunkPos_;

	// 距離に応じた荒さの管理
	std::unique_ptr<LodTerrain> lod_;
};


