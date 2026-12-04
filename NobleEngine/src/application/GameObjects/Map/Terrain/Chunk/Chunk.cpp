#include "Chunk.h"
#include <GameObjects/Map/Terrain/FaceDataPagePool/FaceDataPagePool.h>
#include <GameObjects/Map/Terrain/ChunkGpuSlotPool/ChunkGpuSlotPool.h>
#include <Utilities/Json/JsonManager.h>
#include <Utilities/Logger/Logger.h>
#include <Utilities/functions.h>
#include <App.h>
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

	AABB CreateAABB(const AABB& aabb, const Matrix4x4& worldMatrix)
	{
		AABB result;

		// ローカルAABBの8頂点
		Vector3 corners[8] = {
			{aabb.min.x, aabb.min.y, aabb.min.z},
			{aabb.max.x, aabb.min.y, aabb.min.z},
			{aabb.min.x, aabb.max.y, aabb.min.z},
			{aabb.max.x, aabb.max.y, aabb.min.z},
			{aabb.min.x, aabb.min.y, aabb.max.z},
			{aabb.max.x, aabb.min.y, aabb.max.z},
			{aabb.min.x, aabb.max.y, aabb.max.z},
			{aabb.max.x, aabb.max.y, aabb.max.z},
		};

		// 8頂点をワールド空間に変換
		Vector3 worldMin = Transform(corners[0], worldMatrix);
		Vector3 worldMax = worldMin;
		for (int32_t i = 1; i < 8; ++i)
		{
			Vector3 v = Transform(corners[i], worldMatrix);
			worldMin.x = std::min(worldMin.x, v.x);
			worldMin.y = std::min(worldMin.y, v.y);
			worldMin.z = std::min(worldMin.z, v.z);
			worldMax.x = std::max(worldMax.x, v.x);
			worldMax.y = std::max(worldMax.y, v.y);
			worldMax.z = std::max(worldMax.z, v.z);
		}
		result = AABB(worldMin, worldMax);

		return result;
	}

	// ブロック単位の整数座標をワールド座標に変換する(シェーダーのBlockToWorld参照)
	Vector3 BlockToWorld(const Vector3int& blockPos)
	{
		return Vector3{
			static_cast<float>(blockPos.x) * Constexprs::kBlockSize,
			static_cast<float>(blockPos.y) * Constexprs::kBlockSize,
			static_cast<float>(blockPos.z) * Constexprs::kBlockSize };
	}
}

Chunk::Chunk(const TerrainGenerator& generator, const Vector3int& chunkIndex, FaceDataPagePool* pagePool, ChunkGpuSlotPool* gpuPool)
	: pagePool_(pagePool), gpuPool_(gpuPool)
{
	// チャンク情報保存
	chunkIndex_ = chunkIndex;

	chunkInfo_.chunkOriginBlockWorldIndex = Vector3int{
		chunkIndex.x * Constexprs::kChunkBlockCountX,
		chunkIndex.y * Constexprs::kChunkBlockCountY,
		chunkIndex.z * Constexprs::kChunkBlockCountZ };

	// カリング用のAABB
	const Vector3int chunkBlockMax = chunkInfo_.chunkOriginBlockWorldIndex + Vector3int{
		Constexprs::kChunkBlockCountX,
		Constexprs::kChunkBlockCountY,
		Constexprs::kChunkBlockCountZ };
	chunkAABB_ = AABB(BlockToWorld(chunkInfo_.chunkOriginBlockWorldIndex), BlockToWorld(chunkBlockMax));

	// blockIds_初期化
	std::fill(std::begin(blockIds_), std::end(blockIds_), static_cast<uint32_t>(BlockID::Stone));

	// 地形生成
	CreateChunkData(generator);
}

Chunk::~Chunk()
{
	// 保有ページを返す
	for (auto& pages : myPages_)
	{
		if (!pages.empty())
		{
			pagePool_->Release(pages);
			pages.clear();
		}
	}

	// GPUスロットを返す
	if (gpu_)
	{
		gpuPool_->Release(gpu_);
		gpu_ = nullptr;
	}
}

#pragma region 地形生成

// チャンクデータ生成
void Chunk::CreateChunkData(const TerrainGenerator& generator)
{
	// 既にセーブデータが存在している場合		(Jsonに沿ってチャンクデータを生成)
	//CreateChunkDataFromJson();
	// 新規生成の場合							(ノイズに沿ってチャンクデータを生成)
	CreateChunkDataNewly(generator);

	// 初回なので無条件でメッシュ生成
	blockIdsDirty_ = true;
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
/// 新規生成されたチャンクデータを作成
void Chunk::CreateChunkDataNewly(const TerrainGenerator& generator)
{
	// となりの1ブロックが地面かどうか(木は含めない。無い方に倒せば面が余分に出るだけで、穴にはならない)
	auto GetGroundBlock = [&](int32_t worldX, int32_t worldY, int32_t worldZ, int32_t height) -> BlockID
		{
			const bool isGround = generator.IsInsideStar(worldX, worldZ) && worldY >= 0 && worldY < height;
			return isGround ? BlockID::Stone : BlockID::Air;
		};

	// 1. 地面
	for (int32_t x = 0; x < Constexprs::kChunkBlockCountX; ++x)
	{
		for (int32_t z = 0; z < Constexprs::kChunkBlockCountZ; ++z)
		{
			// ワールド座標でのブロックインデックス
			const int32_t worldX = chunkIndex_.x * Constexprs::kChunkBlockCountX + x;
			const int32_t worldZ = chunkIndex_.z * Constexprs::kChunkBlockCountZ + z;

			// この列の地表の高さ(y < height がブロック)
			const int32_t height = generator.SurfaceHeight(worldX, worldZ);

			// 土の厚さ
			int32_t dirtThickness = int32_t(float(height) * 0.1f);
			if (height - dirtThickness < 0) dirtThickness = height;

			// 上下のとなり1ブロック分
			SetBlockIDs(Vector3int(x, -1, z), GetGroundBlock(worldX, chunkIndex_.y * Constexprs::kChunkBlockCountY - 1, worldZ, height));
			SetBlockIDs(Vector3int(x, Constexprs::kChunkBlockCountY, z), GetGroundBlock(worldX, (chunkIndex_.y + 1) * Constexprs::kChunkBlockCountY, worldZ, height));

			for (int32_t y = 0; y < Constexprs::kChunkBlockCountY; ++y)
			{
				int32_t globalY = chunkIndex_.y * Constexprs::kChunkBlockCountY + y;
				if (globalY < -1)
				{
					continue;
				}
				BlockID id;
				if (globalY == 0)							id = BlockID::Bedrock;
				else if (globalY < height - dirtThickness)	id = BlockID::Stone;
				else if (globalY < height - 1)				id = BlockID::Dirt;
				else if (globalY < height)					id = BlockID::Grass;
				else										id = BlockID::Air;
				blocks_[x][y][z] = id;
			}
		}
	}

	// 2. 木
	generator.PlaceTrees(chunkIndex_, blocks_);

	// 3. blockIds_に反映
	for (int32_t x = 0; x < Constexprs::kChunkBlockCountX; ++x)
	{
		for (int32_t y = 0; y < Constexprs::kChunkBlockCountY; ++y)
		{
			for (int32_t z = 0; z < Constexprs::kChunkBlockCountZ; ++z)
			{
				SetBlockIDs(Vector3int(x, y, z), blocks_[x][y][z]);
				if (blocks_[x][y][z] != BlockID::Air) isAllAir_ = false;
			}
		}
	}

	// 4. 横のとなり1ブロック分(となりのチャンクが無くても境目の面が正しく出るように、地形の式から埋めておく)
	const int32_t originX = chunkIndex_.x * Constexprs::kChunkBlockCountX;
	const int32_t originY = chunkIndex_.y * Constexprs::kChunkBlockCountY;
	const int32_t originZ = chunkIndex_.z * Constexprs::kChunkBlockCountZ;
	auto FillColumn = [&](int32_t x, int32_t z)
		{
			const int32_t height = generator.SurfaceHeight(originX + x, originZ + z);
			for (int32_t y = 0; y < Constexprs::kChunkBlockCountY; ++y)
			{
				SetBlockIDs(Vector3int(x, y, z), GetGroundBlock(originX + x, originY + y, originZ + z, height));
			}
		};
	for (int32_t i = 0; i < Constexprs::kChunkBlockCountX; ++i)
	{
		FillColumn(i, -1);
		FillColumn(i, Constexprs::kChunkBlockCountZ);
	}
	for (int32_t i = 0; i < Constexprs::kChunkBlockCountZ; ++i)
	{
		FillColumn(-1, i);
		FillColumn(Constexprs::kChunkBlockCountX, i);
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

void Chunk::Update(int32_t cameraID)
{
	viewProjectionMatrix_ = Game::Camera::Getter::GetViewProjectionMatrix(cameraID);
	inCamera_ = Game::Camera::InCamera(chunkAABB_, cameraID);

	// GPUスロットを借りていなければ借りる
	if (!gpu_)
	{
		// 全部空気・全部地中のチャンクはGPUを使わない(ブロックが変わったら借りる)
		if (isAllAir_ || !hasOpenCell_) return;

		// 空きスロットを借りる
		gpu_ = gpuPool_->TryGetFreeSlot();
		if (!gpu_) return;

		// データ更新フラグ
		blockIdsDirty_ = true;
	}

	switch (bakeState_)
	{
	case BakeState::Idle:
	{
		// ブロック配列に更新が来ている かつ 直前のWrite.CSをGPUが実行し終えている
		// (Write.CSが読むblockIdsのアップロードバッファを、読み終わる前に上書きしないため)		
		if (blockIdsDirty_ && IsLastWriteFinished())
		{
			blockIdsDirty_ = false;
			DispatchCountPhase();
		}
		break;
	}
	case BakeState::WaitingForCount:
	{
		uint32_t totalFaces = 0;
		// 面数の計算が終わったら
		if (Game::Resource::TryGetReadbackResult(pendingReadbackToken_, &totalFaces, sizeof(uint32_t)))
		{
			// ページに面を書きこむ
			FinishBakeWithPageAssignment(totalFaces);
		}
		break;
	}
	}
}



void Chunk::DispatchCountPhase()
{
	// blockIds_を更新
	Game::Resource::UpdateData(gpu_->blockIDsResourceID, blockIds_);
	// このベイクで使うblockIdsのSRVを記録
	bakeBlockIdsSrv_ = Game::Resource::GetSRV(gpu_->blockIDsResourceID);


	// 表示されてない側のスロットを更新
	const int32_t unactiveSlot = 1 - activeSlot_;

	// 面カウンタを0にリセット
	Game::Resource::ZeroFillCompute(gpu_->faceWriteCounterResourceID, sizeof(uint32_t));



	// このチャンクの総面数を計算
	Vector2uint csHeapSlotTable = Vector2uint(
		App::Data::Item::GetBlockInfoTableHeapSlot(),
		bakeBlockIdsSrv_);
	Vector3int toCSChunkInfo = Vector3int(Constexprs::kChunkBlockCountX, Constexprs::kChunkBlockCountY, Constexprs::kChunkBlockCountZ);
	gpu_->countCompute->SetBRegisterData(0, &csHeapSlotTable);
	gpu_->countCompute->SetBRegisterData(1, &toCSChunkInfo);
	gpu_->countCompute->SetURegisterData(0, Game::Resource::GetUAV(gpu_->faceCountResourceID[unactiveSlot]));
	gpu_->countCompute->SetURegisterData(1, Game::Resource::GetUAV(gpu_->faceWriteCounterResourceID));
	gpu_->countCompute->SetURegisterData(2, Game::Resource::GetUAV(gpu_->groupOffsetResourceID[unactiveSlot]));
	gpu_->countCompute->Dispatch();

	// カウントした総面数をReadBack要請
	pendingReadbackToken_ = Game::Resource::RequestReadback(gpu_->faceWriteCounterResourceID, sizeof(uint32_t));

	// カウント待ち(ReadBack待ち)状態に遷移
	bakeState_ = BakeState::WaitingForCount;
}

void Chunk::FinishBakeWithPageAssignment(uint32_t totalFaces)
{
	// 待機状態に遷移
	bakeState_ = BakeState::Idle;

	// 表示されてない側のスロットを更新
	const int32_t unactiveSlot = 1 - activeSlot_;

	// 描画面0だったら帰宅
	if (totalFaces == 0)
	{
		isBakedOnce_ = true;
		SwitchActiveSlot(unactiveSlot);
		return;
	}

	// 最低限必要なページ数を計算して確保
	uint32_t needPages = (totalFaces + FaceDataPagePool::kPageSize - 1) / FaceDataPagePool::kPageSize;
	std::vector<uint32_t> pages = pagePool_->ClaimPages(needPages);
	if (pages.empty())
	{
		Logger::Log("面ページが足りません。FaceDataPagePoolのページ数を増やしてください。");
		blockIdsDirty_ = true;
		return;
	}

	myPages_[unactiveSlot] = std::move(pages);


	// ページ番号一覧を、このフレーム用のバッファに書き込む
	Game::Resource::UpdateData(gpu_->myPagesResourceID[unactiveSlot], myPages_[unactiveSlot]);

	// 取得したページに面を書きこむ
	Vector4uint writeHeapSlotTable = Vector4uint(
		App::Data::Item::GetBlockInfoTableHeapSlot(),
		bakeBlockIdsSrv_,
		Game::Resource::GetSRV(gpu_->groupOffsetResourceID[unactiveSlot]),
		Game::Resource::GetSRV(gpu_->myPagesResourceID[unactiveSlot]));
	Vector4uint writeChunkInfo = Vector4uint(
		Constexprs::kChunkBlockCountX,
		Constexprs::kChunkBlockCountY,
		Constexprs::kChunkBlockCountZ,
		FaceDataPagePool::kPageSize);
	gpu_->writeCompute->SetBRegisterData(0, &writeHeapSlotTable);
	gpu_->writeCompute->SetBRegisterData(1, &writeChunkInfo);
	gpu_->writeCompute->SetURegisterData(0, Game::Resource::GetUAV(pagePool_->GetSharedResourceID()));
	gpu_->writeCompute->Dispatch();

	// GPUがWrite.CSを実行したフレーム番号を記録
	lastWriteFrame_ = Game::Time::GetElapsedFrameTime();

	// すぐに切り替える
	SwitchActiveSlot(unactiveSlot);
	isBakedOnce_ = true;
}


void Chunk::SwitchActiveSlot(int32_t newSlot)
{
	const int32_t oldSlot = activeSlot_;
	if (oldSlot != newSlot && !myPages_[oldSlot].empty())
	{
		pagePool_->Release(myPages_[oldSlot]);
		myPages_[oldSlot].clear();
	}
	activeSlot_ = newSlot;
}

bool Chunk::IsLastWriteFinished() const
{
	const uint32_t now = Game::Time::GetElapsedFrameTime();
	return now - lastWriteFrame_ >= Constexprs::kFrameCount;
}

bool Chunk::PrepareUnload()
{
	if (bakeState_ == BakeState::WaitingForCount)
	{
		uint32_t discarded = 0;
		if (!Game::Resource::TryGetReadbackResult(pendingReadbackToken_, &discarded, sizeof(uint32_t))) return false;
		bakeState_ = BakeState::Idle;
	}

	// 最後のWrite.CSをGPUが実行し終わるまで待つ
	return IsLastWriteFinished();
}





void Chunk::Draw(int32_t renderTargetID)
{
	// GPUスロットが無い || 画面外 || 面が無い
	if (!gpu_ || !inCamera_ || myPages_[activeSlot_].empty()) return;


	Game::Resource::UpdateData(gpu_->myPagesResourceID[activeSlot_], myPages_[activeSlot_]);



	uint32_t asHeapSlotTable = Game::Resource::GetSRV(gpu_->faceCountResourceID[activeSlot_]);
	gpu_->render->SetBRegisterData(0, ShaderType::AmplificationShader, &asHeapSlotTable);
	gpu_->render->SetBRegisterData(1, ShaderType::AmplificationShader, &chunkInfo_);
	gpu_->render->SetBRegisterData(2, ShaderType::AmplificationShader, &viewProjectionMatrix_);

	Vector4uint msSrvIndexTable = Vector4uint(
		App::Data::Item::GetBlockInfoTableHeapSlot(),
		Game::Resource::GetSRV(pagePool_->GetSharedResourceID()),
		Game::Resource::GetSRV(gpu_->faceCountResourceID[activeSlot_]),
		Game::Resource::GetSRV(gpu_->groupOffsetResourceID[activeSlot_]));
	Vector2uint msPagePoolTable = Vector2uint(
		Game::Resource::GetSRV(gpu_->myPagesResourceID[activeSlot_]),
		FaceDataPagePool::kPageSize);
	gpu_->render->SetBRegisterData(0, ShaderType::MeshShader, &msSrvIndexTable);
	gpu_->render->SetBRegisterData(1, ShaderType::MeshShader, &chunkInfo_);
	gpu_->render->SetBRegisterData(2, ShaderType::MeshShader, &viewProjectionMatrix_);
	gpu_->render->SetBRegisterData(3, ShaderType::MeshShader, &msPagePoolTable);

	gpu_->render->Draw(renderTargetID);
}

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
	// チャンク更新フラグ
	blockIdsDirty_ = true;

	// 空気以外が置かれたら次のUpdateでGPUスロットを借りる
	if (id != BlockID::Air) isAllAir_ = false;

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
	const int32_t sizeX = Constexprs::kChunkBlockCountX + 2;
	const int32_t sizeY = Constexprs::kChunkBlockCountY + 2;
	const int32_t index = (localIndex.x + 1) + ((localIndex.y + 1) * sizeX) + ((localIndex.z + 1) * sizeX * sizeY);
	blockIds_[index] = static_cast<uint32_t>(id);
	blockIdsDirty_ = true;

	// 向こうが見えるブロックがあれば描く面があるかもしれない
	if (id == BlockID::Air || id == BlockID::Glass) hasOpenCell_ = true;
}

void Chunk::ApplyEdit(const Vector3int& localIndex, BlockID id)
{
	if (id != BlockID::Air) isAllAir_ = false;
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
