#include "Terrain.h"
#include <GameObjects/Map/Terrain/Chunk/Chunk.h>
#include <GameObjects/Map/Terrain/Lod/LodTerrain.h>
#include <fstream>
#include <sstream>
#include <Utilities/PerlinNoise.h>
#include <Utilities/functions.h>
#include <filesystem>
#include <algorithm>
#include <limits>
#include <System/EventBus/EventBus.h>
#include <App.h>

#include <chrono>
#include <cstdlib>

namespace
{
	int32_t LocalMod(int32_t a, int32_t n)
	{
		return (a % n + n) % n;
	}


	constexpr Vector3int kDirOffsets[6] =
	{
		Vector3int(-1, 0, 0),	// Left
		Vector3int(1, 0, 0),	// Right
		Vector3int(0, 0, -1),	// Back
		Vector3int(0, 0, 1),	// Front
		Vector3int(0, -1, 0),	// Down
		Vector3int(0, 1, 0)		// Up
	};
	constexpr DirectionXYZ kDirs[6] =
	{
		DirectionXYZ::Left, 
		DirectionXYZ::Right,
		DirectionXYZ::Back,
		DirectionXYZ::Front,
		DirectionXYZ::Down, 
		DirectionXYZ::Up,
	};
	constexpr DirectionXYZ kOppositeDirs[6] =
	{
		DirectionXYZ::Right, 
		DirectionXYZ::Left, 
		DirectionXYZ::Front,
		DirectionXYZ::Back, 
		DirectionXYZ::Up, 
		DirectionXYZ::Down,
	};


	// チャンク内のブロック座標 <-> 1つの番号
	uint32_t PackLocalIndex(const Vector3int& i)
	{
		return static_cast<uint32_t>(i.x + Constexprs::kChunkBlockCountX * (i.y + Constexprs::kChunkBlockCountY * i.z));
	}
	Vector3int UnpackLocalIndex(uint32_t packed)
	{
		const int32_t p = static_cast<int32_t>(packed);
		return Vector3int(
			p % Constexprs::kChunkBlockCountX,
			(p / Constexprs::kChunkBlockCountX) % Constexprs::kChunkBlockCountY,
			p / (Constexprs::kChunkBlockCountX * Constexprs::kChunkBlockCountY));
	}
}

Terrain::Terrain()
{
	drawRadius_.x = 8;
	drawRadius_.y = 2;
	drawRadius_.z = 8;

#ifdef _DEBUG

	drawRadius_.x = 4;
	drawRadius_.y = 2;
	drawRadius_.z = 4;

#endif

	updateRadius_.x = drawRadius_.x;
	updateRadius_.y = 1;
	updateRadius_.z = drawRadius_.z;

	unloadMargin_.x = 2;
	unloadMargin_.y = 2;
	unloadMargin_.z = 2;

	// 露出面ページを生成(1ページ = 48面)
	facePagePool_ = std::make_unique<FaceDataPagePool>(240000);
	// GPUスロットプールを生成
	gpuSlotPool_ = std::make_unique<ChunkGpuSlotPool>(facePagePool_.get());

	SetSeed(123456);
}

Terrain::~Terrain()
{
	lod_.reset();
	chunks.clear();
	chunkScheduled_.clear();
}

void Terrain::Initialize()
{
	// chunks 全clear
	chunks.clear();
	// chunkScheduled_ を clear
	chunkScheduled_.clear();
}

void Terrain::Update(int32_t cameraID, Vector3 centerPos)
{
	// 中心チャンク座標を更新
	centerChunkPos_ = ChunkIndexByPosition(centerPos);

	// GPUスロットプールのフレーム開始
	gpuSlotPool_->BeginFrame();

	// アンロード待ちのチャンクを消す
	UnloadChunks();

	// 予約されているチャンクをgenerationBudgetMs_以内に最大限作る
	ProcessChunkGenerationWithBudget();

	if (IsLodReady()) UpdateLod(cameraID);
	else UpdateBox(cameraID);
}

void Terrain::Draw(int32_t renderTargetID)
{
	drawCount_ = 0;

	if (IsLodReady()) DrawLod(renderTargetID);
	else DrawBox(renderTargetID);
}

bool Terrain::IsLodReady() const
{
	return lod_ && lod_->IsReady();
}

void Terrain::EnableLod()
{
	lod_ = std::make_unique<LodTerrain>(terrainDataManager_.GetGenerator(), facePagePool_.get(), gpuSlotPool_.get());
}

void Terrain::UpdateBox(int32_t cameraID)
{
	// プレイヤー周囲更新
	for (int32_t dx = -drawRadius_.x; dx <= drawRadius_.x; ++dx)
	{
		for (int32_t dy = -drawRadius_.y; dy <= drawRadius_.y; ++dy)
		{
			for (int32_t dz = -drawRadius_.z; dz <= drawRadius_.z; ++dz)
			{
				if (centerChunkPos_.y + dy < 0 || centerChunkPos_.y + dy >= Constexprs::kChunkStackHeight)
				{
					continue;
				}

				Vector3int chunkPos(centerChunkPos_.x + dx, centerChunkPos_.y + dy, centerChunkPos_.z + dz);
				Chunk* chunk = GetChunk(chunkPos);
				if (chunk) chunk->Update(cameraID);
				else EnsureChunkScheduled(chunkPos);
			}
		}
	}
}

void Terrain::DrawBox(int32_t renderTargetID)
{
	// プレイヤー周囲描画
	for (int32_t dx = -drawRadius_.x; dx <= drawRadius_.x; ++dx)
	{
		for (int32_t dy = -drawRadius_.y; dy <= drawRadius_.y; ++dy)
		{
			for (int32_t dz = -drawRadius_.z; dz <= drawRadius_.z; ++dz)
			{
				if (centerChunkPos_.y + dy < 0 || centerChunkPos_.y + dy >= Constexprs::kChunkStackHeight)
				{
					continue;
				}

				Vector3int chunkPos(centerChunkPos_.x + dx, centerChunkPos_.y + dy, centerChunkPos_.z + dz);
				Chunk* chunk = GetChunk(chunkPos);
				if (chunk) { chunk->Draw(renderTargetID); drawCount_++; }
			}
		}
	}
}

void Terrain::UpdateLod(int32_t cameraID)
{
	lod_->Update(cameraID, centerChunkPos_, chunks);

	const auto& activeChunks = lod_->GetActiveChunks();

	std::erase_if(chunkScheduled_, [&](const Vector3int& chunkPos) { return !activeChunks.contains(chunkPos); });

	for (const Vector3int& chunkPos : activeChunks)
	{
		Chunk* chunk = GetChunk(chunkPos);
		if (!chunk)
		{
			EnsureChunkScheduled(chunkPos);
			continue;
		}

		const bool wasReady = chunk->IsReadyToDraw();
		chunk->Update(cameraID);
		// 描けるようになったら選び直す
		if (!wasReady && chunk->IsReadyToDraw()) lod_->MarkDirty();
	}
}

void Terrain::DrawLod(int32_t renderTargetID)
{
	for (const Vector3int& chunkPos : lod_->GetVisibleChunks())
	{
		Chunk* chunk = GetChunk(chunkPos);
		if (chunk) { chunk->Draw(renderTargetID); drawCount_++; }
	}
	lod_->Draw(renderTargetID);
}

void Terrain::DrawImGui()
{
	ImGui::Begin("Terrain");
	ImGui::Text("生成済みチャンク数 : %zu", chunks.size());
	ImGui::Text("生成待ちチャンク数: %zu", chunkScheduled_.size());
	ImGui::Text("描画中のチャンク数 : %d", drawCount_);
	ImGui::DragInt3("描画半径", &drawRadius_.x);
	ImGui::Text("空きページ数 : %d", facePagePool_->GetFreePageCount());
	ImGui::Text("ページ : 使用 %u / %u (最大使用 %u)", facePagePool_->GetUsedPageCount(), facePagePool_->GetTotalPageCount(), facePagePool_->GetPeakUsedPageCount());
	ImGui::Text("GPUスロット : %zu 個 (空き %zu)", gpuSlotPool_->GetTotalCount(), gpuSlotPool_->GetFreeCount());
	ImGui::Text("このフレームの生成 : %d 個 / %.2f ms", lastGeneratedCount_, lastGenerationMs_);
	ImGui::DragFloat("生成の時間予算(ms)", &generationBudgetMs_, 0.1f, 0.1f, 16.0f);
	ImGui::Text("変更を記録したチャンク数 : %zu", editedBlocks_.size());
	if (lod_) lod_->DrawImGui();


	if (ImGui::Button("Save Map"))
	{
		for (int32_t dx = -10; dx <= 10; ++dx)
		{
			for (int32_t dy = -10; dy <= 10; ++dy)
			{
				for (int32_t dz = -10; dz <= 10; ++dz)
				{
					if (centerChunkPos_.y + dy < 0 || centerChunkPos_.y + dy >= Constexprs::kChunkStackHeight)
					{
						continue;
					}

					Vector3int chunkPos(dx, dy, dz);
					EnsureChunkScheduled(chunkPos);
				}
			}
		}
	}

	ImGui::End();
}



// マップのシード値を設定する
//void Terrain::SetSeed(uint32_t seed)
//{
//	// ノイズパラメータ設定
//	noiseParam_.seed = seed;			// 俗に言うシード値
//	noiseParam_.scale = 1200.0f;			// 地形の粗さ（大きくすると緩やか）
//	noiseParam_.octaves = 8;			// 反復回数 (大きくすると細かい起伏が増える)
//	noiseParam_.persistence = 0.7f;		// 各オクターブの振幅減衰 (大きくすると細かい起伏が増える)
//	noiseParam_.height = Constexprs::kChunkStackHeight * Constexprs::kChunkBlockCountY;		// マップの高さ
//	noiseParam_.pn = PerlinNoise(seed);	// PerlinNoise インスタンス生成
//}
void Terrain::SetSeed(uint32_t seed)
{
	terrainDataManager_.GetGenerator().SetSeed(seed);
}


// チャンク取得/生成
Chunk* Terrain::GetChunk(const Vector3int& chunkPos) const
{
	auto it = chunks.find(chunkPos);
	if (it == chunks.end()) { return nullptr; }
	return it->second.get();
}
void Terrain::EnsureChunkScheduled(const Vector3int& chunkPos)
{
	// チャンクが既に作成されているならreturn
	if (GetChunk(chunkPos) != nullptr) return;

	// スケジュール済み集合に登録
	chunkScheduled_.insert(chunkPos);
}
void Terrain::ProcessChunkGeneration(const Vector3int& cameraChunkPos)
{
	// スケジュールキューが空ではないなら作成
	if (!chunkScheduled_.empty())
	{
		// 最も近いものを取り出す
		Vector3int pos = *chunkScheduled_.begin();
		int32_t minDistSq = (pos.x - cameraChunkPos.x) * (pos.x - cameraChunkPos.x) + (pos.y - cameraChunkPos.y) * (pos.y - cameraChunkPos.y) + (pos.z - cameraChunkPos.z) * (pos.z - cameraChunkPos.z);
		for (const auto& p : chunkScheduled_)
		{
			int32_t distP = (p.x - cameraChunkPos.x) * (p.x - cameraChunkPos.x) + (p.y - cameraChunkPos.y) * (p.y - cameraChunkPos.y) + (p.z - cameraChunkPos.z) * (p.z - cameraChunkPos.z);
			if (distP < minDistSq)
			{
				pos = p;
				minDistSq = distP;
			}
		}
		chunkScheduled_.erase(pos);

		// 新規生成
		std::unique_ptr<Chunk> chunk = std::make_unique<Chunk>(terrainDataManager_.GetGenerator(), pos, facePagePool_.get(), gpuSlotPool_.get());


		// 過去の編集を適用。一時敵な機能
		//if (auto edited = editedBlocks_.find(pos); edited != editedBlocks_.end())
		//{
		//	for (const auto& [packed, id] : edited->second)
		//	{
		//		chunk->ApplyEdit(UnpackLocalIndex(packed), id);
		//	}
		//}

		// 隣接チャンク設定
		for (int32_t dir = 0; dir < 6; ++dir)
		{
			Chunk* neighbor = GetChunk(pos + kDirOffsets[dir]);

			// 自分→隣（隣が無ければnullptrでOK）
			chunk->SetNeighborChunk(kDirs[dir], neighbor);

			// 隣→自分（隣がある時だけ）
			if (neighbor)
			{
				neighbor->SetNeighborChunk(kOppositeDirs[dir], chunk.get());
			}
		}

		// チャンク登録
		chunks[pos] = std::move(chunk);
		if (lod_) lod_->MarkDirty();
	}
}

// チャンク一括生成
void Terrain::GenerateChunks(Vector3 pos)
{
	centerChunkPos_ = ChunkIndexByPosition(pos);

	// チャンク一括生成
	for (int32_t dx = -drawRadius_.x; dx <= drawRadius_.x; ++dx)
	{
		for (int32_t dy = -drawRadius_.y; dy <= drawRadius_.y; ++dy)
		{
			for (int32_t dz = -drawRadius_.z; dz <= drawRadius_.z; ++dz)
			{
				if (centerChunkPos_.y + dy < 0 || centerChunkPos_.y + dy >= Constexprs::kChunkStackHeight)
				{
					continue;
				}

				Vector3int chunkPos(centerChunkPos_.x + dx, centerChunkPos_.y + dy, centerChunkPos_.z + dz);
				Chunk* chunk = GetChunk(chunkPos);
				if (!chunk)
				{
					EnsureChunkScheduled(chunkPos);
					ProcessChunkGeneration(centerChunkPos_);
				}
			}
		}
	}

	// GPUリソース一括確保
	size_t needSlotCount = 0;
	for (const auto& [chunkPos, chunk] : chunks)
	{
		if (!chunk->IsAllAir() && !chunk->HasGpuSlot()) ++needSlotCount;
	}
	gpuSlotPool_->CreateSlots(needSlotCount);
}
// このチャンクを消すべきか
bool Terrain::ShouldUnload(const Vector3int& chunkPos) const
{
	// 描いている・これから描くチャンクは消さない
	if (IsLodReady() && lod_->GetActiveChunks().contains(chunkPos)) return false;

	return std::abs(chunkPos.x - centerChunkPos_.x) > drawRadius_.x + unloadMargin_.x ||
		std::abs(chunkPos.y - centerChunkPos_.y) > drawRadius_.y + unloadMargin_.y ||
		std::abs(chunkPos.z - centerChunkPos_.z) > drawRadius_.z + unloadMargin_.z;
}
// アンロード待ちのチャンクを消す
void Terrain::UnloadChunks()
{
	for (auto it = chunks.begin(); it != chunks.end();)
	{
		const Vector3int pos = it->first;
		Chunk* chunk = it->second.get();

		// 消す対象でない、またはGPUの処理待ちで今は消せないなら次へ(消せるようになるまで毎フレーム試す)
		if (!ShouldUnload(pos) || !chunk->PrepareUnload())
		{
			++it;
			continue;
		}

		// 隣接チャンクの参照を解除
		for (int32_t dir = 0; dir < 6; ++dir)
		{
			if (Chunk* neighbor = GetChunk(pos + kDirOffsets[dir]))
			{
				neighbor->SetNeighborChunk(kOppositeDirs[dir], nullptr);
			}
		}

		// ~Chunk でページとGPUスロットが返る
		it = chunks.erase(it);
		if (lod_) lod_->MarkDirty();
	}
}

// 予約されているチャンクをgenerationBudgetMs_以内に最大限作る
void Terrain::ProcessChunkGenerationWithBudget()
{
	const auto start = std::chrono::steady_clock::now();
	int32_t generatedCount = 0;
	float elapsedMs = 0.0f;

	// 最低1個は作り、時間予算を使い切るまで近い順に作る
	while (!chunkScheduled_.empty())
	{
		ProcessChunkGeneration(centerChunkPos_);
		++generatedCount;

		elapsedMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
		if (elapsedMs >= generationBudgetMs_) break;
	}

	lastGeneratedCount_ = generatedCount;
	lastGenerationMs_ = elapsedMs;
}

// 変更があった地形(ブロック単位)を記録する
void Terrain::RecordEdit(const Vector3int& chunkPos, const Vector3int& localIndex, BlockID id)
{
	editedBlocks_[chunkPos][PackLocalIndex(localIndex)] = id;
}

// 指定範囲のブロックを一括で置き換える
void Terrain::ReplaceBlockInAABB(const AABB& aabb, BlockID id, float power)
{
	int32_t countX = std::max(1, static_cast<int32_t>((aabb.max.x - aabb.min.x) / Constexprs::kBlockSize));
	int32_t countY = std::max(1, static_cast<int32_t>((aabb.max.y - aabb.min.y) / Constexprs::kBlockSize));
	int32_t countZ = std::max(1, static_cast<int32_t>((aabb.max.z - aabb.min.z) / Constexprs::kBlockSize));

	// 決定された軸とブロック数に従って走査
	for (int32_t x = 0; x < countX; ++x)
	{
		for (int32_t y = 0; y < countY; ++y)
		{
			for (int32_t z = 0; z < countZ; ++z)
			{
				// 基準位置から現在の走査距離を加算してチェック座標を算出
				Vector3 checkPos = aabb.min + Vector3((x * Constexprs::kBlockSize), (y * Constexprs::kBlockSize), (z * Constexprs::kBlockSize));

				// チャンク座標とローカル座標を取得
				Vector3int chunkIndex = ChunkIndexByPosition(checkPos);
				Vector3int localIndex = BlockIndexByPosition(checkPos);

				ReplaceBlock(chunkIndex, localIndex, id, power);
			}
		}
	}
}
void Terrain::ReplaceBlockInOBB(const OBB& obb, BlockID id, float power)
{
	const float halfSizeArr[3] = { obb.halfSize.x, obb.halfSize.y, obb.halfSize.z };

	Vector3 worldExtent{};
	for (int32_t i = 0; i < 3; ++i)
	{
		worldExtent.x += std::abs(obb.axis[i].x) * halfSizeArr[i];
		worldExtent.y += std::abs(obb.axis[i].y) * halfSizeArr[i];
		worldExtent.z += std::abs(obb.axis[i].z) * halfSizeArr[i];
	}
	const AABB broadAABB(obb.center - worldExtent, obb.center + worldExtent);

	// ブロードAABBをブロック単位で走査する回数（境界の取りこぼし対策で+1）
	const int32_t countX = std::max(1, static_cast<int32_t>(std::ceil((broadAABB.max.x - broadAABB.min.x) / Constexprs::kBlockSize)) + 1);
	const int32_t countY = std::max(1, static_cast<int32_t>(std::ceil((broadAABB.max.y - broadAABB.min.y) / Constexprs::kBlockSize)) + 1);
	const int32_t countZ = std::max(1, static_cast<int32_t>(std::ceil((broadAABB.max.z - broadAABB.min.z) / Constexprs::kBlockSize)) + 1);

	for (int32_t x = 0; x < countX; ++x)
	{
		for (int32_t y = 0; y < countY; ++y)
		{
			for (int32_t z = 0; z < countZ; ++z)
			{
				const Vector3 checkPos = broadAABB.min + Vector3(x * Constexprs::kBlockSize, y * Constexprs::kBlockSize, z * Constexprs::kBlockSize);

				const Vector3int chunkIndex = ChunkIndexByPosition(checkPos);
				const Vector3int localIndex = BlockIndexByPosition(checkPos);

				const AABB blockAABB = GetAABB(chunkIndex, localIndex);

				if (IsCollision(obb, blockAABB))
				{
					ReplaceBlock(chunkIndex, localIndex, id, power);
				}
			}
		}
	}
}
void Terrain::ReplaceBlockInSphere(const Sphere& sphere, BlockID id, float power)
{
	const Vector3 extent(sphere.radius, sphere.radius, sphere.radius);
	const AABB broadAABB(sphere.center - extent, sphere.center + extent);

	const int32_t countX = std::max(1, static_cast<int32_t>(std::ceil((broadAABB.max.x - broadAABB.min.x) / Constexprs::kBlockSize)) + 1);
	const int32_t countY = std::max(1, static_cast<int32_t>(std::ceil((broadAABB.max.y - broadAABB.min.y) / Constexprs::kBlockSize)) + 1);
	const int32_t countZ = std::max(1, static_cast<int32_t>(std::ceil((broadAABB.max.z - broadAABB.min.z) / Constexprs::kBlockSize)) + 1);

	for (int32_t x = 0; x < countX; ++x)
	{
		for (int32_t y = 0; y < countY; ++y)
		{
			for (int32_t z = 0; z < countZ; ++z)
			{
				const Vector3 checkPos = broadAABB.min + Vector3(x * Constexprs::kBlockSize, y * Constexprs::kBlockSize, z * Constexprs::kBlockSize);

				const Vector3int chunkIndex = ChunkIndexByPosition(checkPos);
				const Vector3int localIndex = BlockIndexByPosition(checkPos);

				const Sphere blockSphere = GetSphere(chunkIndex, localIndex);

				if (IsCollision(sphere, blockSphere))
				{
					ReplaceBlock(chunkIndex, localIndex, id, power);
				}
			}
		}
	}
}

// 指定位置のブロックを置き換える
bool Terrain::ReplaceBlock(const Vector3int& chunkPos, const Vector3int& localIndex, BlockID id, float power)
{
	// 設置するチャンクを取得
	Chunk* chunk = GetChunk(chunkPos);
	if (!chunk) return false;

	// 設置場所のブロックを取得
	BlockID* targetBlockID = chunk->GetBlockID(localIndex);
	if (!targetBlockID) return false;

	// 既に同じブロックなら何もしない
	if (*targetBlockID == id) return false;

	// ブロックの情報を取得
	const BlockInfo* targetBlockInfo = App::Data::Item::Get(*targetBlockID);
	if (!targetBlockInfo) return false;

	// パワー不足なら何もしない
	if (power < targetBlockInfo->durability) return false;

	// キャラクターと重なってたら設置できない
	const AABB placeAabb = GetAABB(chunkPos, localIndex);
	if (IsOverlappingAnyCharacter(placeAabb)) return false;

	// イベント通知
	if (eventBus_ && *targetBlockID != BlockID::Air)
	{
		ItemID itemID = BlockIDtoItemID(*targetBlockID);
		Event event;
		event.type = EventType::ItemPickup;
		event.data = itemID;

		eventBus_->Notify(event);

		// 壊されたとき(Airに置き換えたとき)だけ通知する
		if (id == BlockID::Air)
		{
			Event destroyedEvent;
			destroyedEvent.type = EventType::BlockDestroyed;
			destroyedEvent.data = BlockDestroyedData{ *targetBlockID, placeAabb.center() };
			eventBus_->Notify(destroyedEvent);
		}
	}

	// ブロック設置
	chunk->SetBlock(localIndex, id);

	// 変更を記録
	RecordEdit(chunkPos, localIndex, id);

	return true;
}
bool Terrain::ReplaceBlock(const LookAtBlock& lab, BlockID id, float power)
{
	// 向きが不明ならreturn
	if (lab.face == AABBFace::NONE) return false;

	Vector3int offset = Vector3int(0, 0, 0);

	switch (lab.face)
	{
	case AABBFace::XPlus:
		offset.x = -1;
		break;
	case AABBFace::XMinus:
		offset.x = 1;
		break;
	case AABBFace::YMinus:
		offset.y = -1;
		break;
	case AABBFace::YPlus:
		offset.y = 1;
		break;
	case AABBFace::ZMinus:
		offset.z = -1;
		break;
	case AABBFace::ZPlus:
		offset.z = 1;
		break;
	default:
		return false;
		break;
	}

	Vector3int chunkPos = lab.chunkIndex;
	Vector3int localIndex = lab.localIndex + offset;

	// チャンク跨ぎ対応
	if (localIndex.x < 0)
	{
		chunkPos.x -= 1;
		localIndex.x += Constexprs::kChunkBlockCountX;
	}
	else if (localIndex.x >= Constexprs::kChunkBlockCountX)
	{
		chunkPos.x += 1;
		localIndex.x -= Constexprs::kChunkBlockCountX;
	}
	if (localIndex.y < 0)
	{
		chunkPos.y -= 1;
		localIndex.y += Constexprs::kChunkBlockCountY;
	}
	else if (localIndex.y >= Constexprs::kChunkBlockCountY)
	{
		chunkPos.y += 1;
		localIndex.y -= Constexprs::kChunkBlockCountY;
	}
	if (localIndex.z < 0)
	{
		chunkPos.z -= 1;
		localIndex.z += Constexprs::kChunkBlockCountZ;
	}
	else if (localIndex.z >= Constexprs::kChunkBlockCountZ)
	{
		chunkPos.z += 1;
		localIndex.z -= Constexprs::kChunkBlockCountZ;
	}

	return ReplaceBlock(chunkPos, localIndex, id, power);
}
bool Terrain::ReplaceBlock(const Vector3& position, BlockID id, float power)
{
	return ReplaceBlock(ChunkIndexByPosition(position), BlockIndexByPosition(position), id, power);
}

// 指定座標ブロックのワールドAABB/ワールドSphereを取得
AABB Terrain::GetAABB(const Vector3int& chunkPos, const Vector3int& index) const
{
	// チャンクのワールド原点
	float chunkWorldX = chunkPos.x * Constexprs::kChunkBlockCountX * Constexprs::kBlockSize;
	float chunkWorldY = chunkPos.y * Constexprs::kChunkBlockCountY * Constexprs::kBlockSize;
	float chunkWorldZ = chunkPos.z * Constexprs::kChunkBlockCountZ * Constexprs::kBlockSize;

	// ブロックのワールド座標
	float worldX = chunkWorldX + index.x * Constexprs::kBlockSize;
	float worldY = chunkWorldY + index.y * Constexprs::kBlockSize;
	float worldZ = chunkWorldZ + index.z * Constexprs::kBlockSize;

	Vector3 mint(worldX, worldY, worldZ);
	Vector3 maxt(worldX + Constexprs::kBlockSize, worldY + Constexprs::kBlockSize, worldZ + Constexprs::kBlockSize);

	return AABB(mint, maxt);
}
AABB Terrain::GetAABB(const Vector3& position) const
{
	Vector3int chunkPos = ChunkIndexByPosition(position);
	Vector3int index = BlockIndexByPosition(position);
	return GetAABB(chunkPos, index);
}
Sphere Terrain::GetSphere(const Vector3int& chunkPos, const Vector3int& index) const
{
	const AABB blockAABB = GetAABB(chunkPos, index);

	Sphere sphere{};
	sphere.center = blockAABB.center();
	sphere.radius = (Constexprs::kBlockSize + Constexprs::kBlockSize * 0.2f) * 0.5f;

	return sphere;
}

// ワールド座標からチャンクの整数座標/ブロックのチャンク内整数座標を取得
Vector3int Terrain::ChunkIndexByPosition(const Vector3& position) const
{
	int32_t bx = static_cast<int32_t>(std::floor(position.x / Constexprs::kBlockSize));
	int32_t by = static_cast<int32_t>(std::floor(position.y / Constexprs::kBlockSize));
	int32_t bz = static_cast<int32_t>(std::floor(position.z / Constexprs::kBlockSize));

	Vector3int chunk;
	chunk.x = static_cast<int32_t>(std::floor((float)bx / Constexprs::kChunkBlockCountX));
	chunk.y = static_cast<int32_t>(std::floor((float)by / Constexprs::kChunkBlockCountY));
	chunk.z = static_cast<int32_t>(std::floor((float)bz / Constexprs::kChunkBlockCountZ));
	return chunk;
}
Vector3int Terrain::BlockIndexByPosition(const Vector3& position) const
{
	Vector3int worldBlockIndex;
	worldBlockIndex.x = static_cast<int32_t>(std::floor(position.x / Constexprs::kBlockSize));
	worldBlockIndex.y = static_cast<int32_t>(std::floor(position.y / Constexprs::kBlockSize));
	worldBlockIndex.z = static_cast<int32_t>(std::floor(position.z / Constexprs::kBlockSize));

	Vector3int local;
	local.x = LocalMod(worldBlockIndex.x, Constexprs::kChunkBlockCountX);
	local.y = LocalMod(worldBlockIndex.y, Constexprs::kChunkBlockCountY);
	local.z = LocalMod(worldBlockIndex.z, Constexprs::kChunkBlockCountZ);

	return local;
}

// AABBとブロックの衝突判定
//void Terrain::SweepAABB(const AABB& aabb, Vector3& movement)
//{
//	// 何層分判定するか
//	Vector3int layerCount = Vector3int(
//		static_cast<int32_t>(std::ceil(std::abs(movement.x) / Constexprs::kBlockSize)),
//		static_cast<int32_t>(std::ceil(std::abs(movement.y) / Constexprs::kBlockSize)),
//		static_cast<int32_t>(std::ceil(std::abs(movement.z) / Constexprs::kBlockSize))
//	);
//
//	AABB movedAABB = aabb;// +movement;
//
//	Vector3int ableToMove = Vector3int(0, 0, 0);
//
//	if (movement.x > 0) ableToMove.x = SweepAABB(movedAABB, AABBFace::XPlus, layerCount.x);
//	else if (movement.x < 0) ableToMove.x = SweepAABB(movedAABB, AABBFace::XMinus, layerCount.x);
//
//	if (movement.y > 0) ableToMove.y = SweepAABB(movedAABB, AABBFace::YPlus, layerCount.y);
//	else if (movement.y < 0) ableToMove.y = SweepAABB(movedAABB, AABBFace::YMinus, layerCount.y);
//
//	if (movement.z > 0) ableToMove.z = SweepAABB(movedAABB, AABBFace::ZPlus, layerCount.z);
//	else if (movement.z < 0) ableToMove.z = SweepAABB(movedAABB, AABBFace::ZMinus, layerCount.z);
//
//
//	// movement.x == nの時→nブロック分進んでも衝突はしない
//	Vector3 wallDist = Vector3(ableToMove.x * Constexprs::kBlockSize, ableToMove.y * Constexprs::kBlockSize, ableToMove.z * Constexprs::kBlockSize);
//	movement.x = (movement.x > 0) ? std::min(movement.x, wallDist.x) : std::max(movement.x, -wallDist.x);
//	movement.y = (movement.y > 0) ? std::min(movement.y, wallDist.y) : std::max(movement.y, -wallDist.y);
//	movement.z = (movement.z > 0) ? std::min(movement.z, wallDist.z) : std::max(movement.z, -wallDist.z);
//}
//int32_t Terrain::SweepAABB(const AABB& aabb, AABBFace face, int32_t layerCount) const
//{
//	// AABBのサイズから各軸のブロック数を算出
//	int32_t countX = std::max(1, static_cast<int32_t>((aabb.max.x - aabb.min.x) / Constexprs::kBlockSize));
//	int32_t countY = std::max(1, static_cast<int32_t>((aabb.max.y - aabb.min.y) / Constexprs::kBlockSize));
//	int32_t countZ = std::max(1, static_cast<int32_t>((aabb.max.z - aabb.min.z) / Constexprs::kBlockSize));
//
//	Vector3 basePos;
//	Vector3 uDir, vDir, depthDir;
//	int32_t countU = 0;
//	int32_t countV = 0;
//
//	// 指定された面に応じて基準位置と走査する方向ベクトルを決定
//	switch (face)
//	{
//	case AABBFace::XPlus:
//		basePos = Vector3(aabb.max.x, aabb.min.y, aabb.min.z);
//		uDir = Vector3(0, 1, 0); countU = countY; // Y軸方向へ走査
//		vDir = Vector3(0, 0, 1); countV = countZ; // Z軸方向へ走査
//		depthDir = Vector3(1, 0, 0);              // X軸正方向へ深さを測る
//		break;
//
//	case AABBFace::XMinus:
//		basePos = Vector3(aabb.min.x, aabb.min.y, aabb.min.z);
//		uDir = Vector3(0, 1, 0); countU = countY; // Y軸方向へ走査
//		vDir = Vector3(0, 0, 1); countV = countZ; // Z軸方向へ走査
//		depthDir = Vector3(-1, 0, 0);             // X軸負方向へ深さを測る
//		break;
//
//	case AABBFace::YPlus:
//		basePos = Vector3(aabb.min.x, aabb.max.y, aabb.min.z);
//		uDir = Vector3(1, 0, 0); countU = countX; // X軸方向へ走査
//		vDir = Vector3(0, 0, 1); countV = countZ; // Z軸方向へ走査
//		depthDir = Vector3(0, 1, 0);              // Y軸正方向へ深さを測る
//		break;
//
//	case AABBFace::YMinus:
//		basePos = Vector3(aabb.min.x, aabb.min.y, aabb.min.z);
//		uDir = Vector3(1, 0, 0); countU = countX; // X軸方向へ走査
//		vDir = Vector3(0, 0, 1); countV = countZ; // Z軸方向へ走査
//		depthDir = Vector3(0, -1, 0);             // Y軸負方向へ深さを測る
//		break;
//
//	case AABBFace::ZPlus:
//		basePos = Vector3(aabb.min.x, aabb.min.y, aabb.max.z);
//		uDir = Vector3(1, 0, 0); countU = countX; // X軸方向へ走査
//		vDir = Vector3(0, 1, 0); countV = countY; // Y軸方向へ走査
//		depthDir = Vector3(0, 0, 1);              // Z軸正方向へ深さを測る
//		break;
//
//	case AABBFace::ZMinus:
//		basePos = Vector3(aabb.min.x, aabb.min.y, aabb.min.z);
//		uDir = Vector3(1, 0, 0); countU = countX; // X軸方向へ走査
//		vDir = Vector3(0, 1, 0); countV = countY; // Y軸方向へ走査
//		depthDir = Vector3(0, 0, -1);             // Z軸負方向へ深さを測る
//		break;
//	}
//
//	// 決定された軸とブロック数に従って走査
//	for (int32_t d = 0; d < layerCount; ++d)
//	{
//		for (int32_t u = 0; u < countU; ++u)
//		{
//			for (int32_t v = 0; v < countV; ++v)
//			{
//				// 基準位置から現在の走査距離を加算してチェック座標を算出
//				Vector3 checkPos = basePos
//					+ uDir * (u * Constexprs::kBlockSize)
//					+ vDir * (v * Constexprs::kBlockSize)
//					+ depthDir * (d * Constexprs::kBlockSize);
//
//				// チャンク座標とローカル座標を取得
//				Vector3int chunkIndex = ChunkIndexByPosition(checkPos);
//				Vector3int localIndex = BlockIndexByPosition(checkPos);
//
//				// チャンクを取得
//				Chunk* chunk = GetChunk(chunkIndex);
//				if (!chunk) continue;
//
//				// ブロックを取得
//				BlockID* blockID = chunk->GetBlockID(localIndex);
//				if (!blockID) continue;
//
//				// 衝突判定
//				if (*blockID != BlockID::Air)
//				{
//					return d;
//				}
//			}
//		}
//	}
//
//	return layerCount;
//}

// AABBとブロックの衝突判定
void Terrain::SweepAABB(const AABB& aabb, Vector3& movement, float stepUpHeight, float stepDownHeight)
{
	const Vector3 request = movement;	// 申請された移動量

	// 先にYを解決して床の上に立たせる
	AABB moved = aabb;
	movement.y = SweepAxis(moved, 1, request.y);
	moved.Move(Vector3(0.0f, movement.y, 0.0f));
	const bool isGrounded = (request.y < 0.0f && movement.y > request.y);	// 下へ動こうとして止められた = 接地
	const AABB groundedBox = moved;											// 横に動く前の箱を保存

	movement.x = SweepAxis(moved, 0, request.x);
	moved.Move(Vector3(movement.x, 0.0f, 0.0f));
	movement.z = SweepAxis(moved, 2, request.z);
	moved.Move(Vector3(0.0f, 0.0f, movement.z));

	// 接地していなければreturn
	if (!isGrounded) return;

	// 段差を登る: 横のどちらかが止められたら、持ち上げてから同じ横移動をやり直す
	const bool isBlocked = (movement.x != request.x || movement.z != request.z);
	if (stepUpHeight > 0.0f && isBlocked)
	{
		AABB stepped = groundedBox;
		const float up = SweepAxis(stepped, 1, stepUpHeight);// 頭上にブロックがあればそこまでしか上がらない
		stepped.Move(Vector3(0.0f, up, 0.0f));
		const float stepX = SweepAxis(stepped, 0, request.x);
		stepped.Move(Vector3(stepX, 0.0f, 0.0f));
		const float stepZ = SweepAxis(stepped, 2, request.z);
		stepped.Move(Vector3(0.0f, 0.0f, stepZ));
		const float down = SweepAxis(stepped, 1, -up);// 段差の上に降ろす

		// 持ち上げた方が横に遠くまで進めたときだけ採用
		if (stepX * stepX + stepZ * stepZ > movement.x * movement.x + movement.z * movement.z)
		{
			movement.x = stepX;
			movement.z = stepZ;
			movement.y += up + down;
			return;
		}
	}

	//// 段差を降りる: 足元が空いても、stepDownHeight以内に床があれば吸着させる
	//if (stepDownHeight > 0.0f)
	//{
	//	const float probe = -(stepDownHeight + Constexprs::kBlockSize * 0.5f);	// 床の上面がちょうど探す距離の端にあっても拾えるよう半ブロック余分に探す
	//	const float down = SweepAxis(moved, 1, probe);
	//	if (down != probe) movement.y += down;	// 床が見つかったときだけ(見つからなければ普通に落ちる)
	//}
}
float Terrain::SweepAxis(const AABB& aabb, int32_t axis, float move) const
{
	// 面がブロック境界にぴったり接しているだけのブロックを「重なっている」と数えないための幅
	constexpr float kSkin = 0.001f;

	auto ToIndex = [](float value) { return static_cast<int32_t>(std::floor(value / Constexprs::kBlockSize)); };

	const float minPos[3] = { aabb.min.x, aabb.min.y, aabb.min.z };
	const float maxPos[3] = { aabb.max.x, aabb.max.y, aabb.max.z };

	// 移動方向に調べる層の範囲(今の面の1つ先の層 ～ 移動後の面がある層)
	int32_t first = 0;
	int32_t last = 0;
	int32_t step = 0;
	if (move > 0.0f)
	{
		first = ToIndex(maxPos[axis] - kSkin) + 1;
		last = ToIndex(maxPos[axis] + move);
		step = 1;
	}
	else if (move < 0.0f)
	{
		first = ToIndex(minPos[axis] + kSkin) - 1;
		last = ToIndex(minPos[axis] + move);
		step = -1;
	}
	else
	{
		return 0.0f;	// 移動なし(NaNもここに来る)
	}

	// 移動方向以外の2軸で、AABBが重なっているブロックの範囲
	const int32_t u = (axis + 1) % 3;
	const int32_t v = (axis + 2) % 3;
	const int32_t uBegin = ToIndex(minPos[u] + kSkin);
	const int32_t uEnd = ToIndex(maxPos[u] - kSkin);
	const int32_t vBegin = ToIndex(minPos[v] + kSkin);
	const int32_t vEnd = ToIndex(maxPos[v] - kSkin);

	// 近い層から順に調べ、ブロックが見つかったらその面の手前で止める
	const int32_t layerCount = (last - first) * step + 1;
	for (int32_t n = 0; n < layerCount; ++n)
	{
		int32_t index[3] = {};
		index[axis] = first + n * step;

		for (int32_t a = uBegin; a <= uEnd; ++a)
		{
			for (int32_t b = vBegin; b <= vEnd; ++b)
			{
				index[u] = a;
				index[v] = b;
				if (!IsSolidBlock(index[0], index[1], index[2])) continue;

				if (move > 0.0f) return std::max(0.0f, index[axis] * Constexprs::kBlockSize - maxPos[axis]);
				else return std::min(0.0f, (index[axis] + 1) * Constexprs::kBlockSize - minPos[axis]);
			}
		}
	}
	return move;
}
bool Terrain::IsSolidBlock(int32_t x, int32_t y, int32_t z) const
{
	const Vector3int chunkIndex = Vector3int(
		static_cast<int32_t>(std::floor(static_cast<float>(x) / Constexprs::kChunkBlockCountX)),
		static_cast<int32_t>(std::floor(static_cast<float>(y) / Constexprs::kChunkBlockCountY)),
		static_cast<int32_t>(std::floor(static_cast<float>(z) / Constexprs::kChunkBlockCountZ)));

	Chunk* chunk = GetChunk(chunkIndex);
	if (!chunk) return false;

	const Vector3int localIndex = Vector3int(
		LocalMod(x, Constexprs::kChunkBlockCountX),
		LocalMod(y, Constexprs::kChunkBlockCountY),
		LocalMod(z, Constexprs::kChunkBlockCountZ));

	return *chunk->GetBlockID(localIndex) != BlockID::Air;
}

// AABBとマップ上のキャラの衝突判定(いずれSweepAABB形式に変えるか統合する)
bool Terrain::IsOverlappingAnyCharacter(const AABB& aabb) const
{
	//for (ICharacter* c : characters_)
	//{
	//	if (!c) continue;
	//	const AABB& ca = c->data_.aabbs[0];
	//	if (IsOverlap(aabb, ca))
	//		return true;
	//}
	return false;
}

// 視線とブロックの衝突判定
std::optional<LookAtBlock> Terrain::GetBlockByCrossedRay(const Ray& ray, const float maxDistance) const
{
	LookAtBlock result;

	const Vector3 rayStart = ray.origin;
	const Vector3 dir = ray.diff;
	const float rayLen = maxDistance;
	const Vector3 rayEnd = ray.origin + ray.diff * rayLen;

	auto WorldBlockIndexByPosition = [](const Vector3& p) -> Vector3int
		{
			return Vector3int(
				int32_t(std::floor(p.x / Constexprs::kBlockSize)),
				int32_t(std::floor(p.y / Constexprs::kBlockSize)),
				int32_t(std::floor(p.z / Constexprs::kBlockSize))
			);
		};

	auto WorldChunkIndexFromWorldBlock = [](const Vector3int& wb) -> Vector3int
		{
			Vector3int cp;
			cp.x = int32_t(std::floor(float(wb.x) / float(Constexprs::kChunkBlockCountX)));
			cp.y = int32_t(std::floor(float(wb.y) / float(Constexprs::kChunkBlockCountY)));
			cp.z = int32_t(std::floor(float(wb.z) / float(Constexprs::kChunkBlockCountZ)));
			return cp;
		};

	auto Sign = [](float v) -> int32_t { return (v > 0.0f) - (v < 0.0f); };

	auto LocalMod = [](int32_t a, int32_t n) -> int32_t { return (a % n + n) % n; };

	auto LocalIndexFromWorldBlock = [&](const Vector3int& wb) -> Vector3int
		{
			return Vector3int(
				LocalMod(wb.x, Constexprs::kChunkBlockCountX),
				LocalMod(wb.y, Constexprs::kChunkBlockCountY),
				LocalMod(wb.z, Constexprs::kChunkBlockCountZ)
			);
		};

	// sideDist（次の境界までの距離 t）
	auto NextBoundaryT = [](float origin, float dir, int32_t cell, int32_t step) -> float
		{
			// cell = floor(origin/Constexprs::kBlockSize) のブロック座標
			if (step > 0)
			{
				const float next = (float(cell) + 1.0f) * Constexprs::kBlockSize;
				return (next - origin) / dir;
			}
			else
			{
				const float next = float(cell) * Constexprs::kBlockSize;
				return (next - origin) / dir;
			}
		};

	// 現在のワールドブロックインデックス
	Vector3int currentWB = WorldBlockIndexByPosition(rayStart);
	const Vector3int endWB = WorldBlockIndexByPosition(rayEnd);

	// step（dir==0 の軸は 0）
	const int32_t stepX = Sign(dir.x);
	const int32_t stepY = Sign(dir.y);
	const int32_t stepZ = Sign(dir.z);

	// deltaDist（dir==0 は INF 扱い）
	//const float INF = std::numeric_limits<float>::infinity();
	const float INF = 3.402823466e+38F;
	const float deltaDistX = (std::abs(dir.x) < 1e-6f) ? INF : std::abs(Constexprs::kBlockSize / dir.x);
	const float deltaDistY = (std::abs(dir.y) < 1e-6f) ? INF : std::abs(Constexprs::kBlockSize / dir.y);
	const float deltaDistZ = (std::abs(dir.z) < 1e-6f) ? INF : std::abs(Constexprs::kBlockSize / dir.z);

	float sideDistX = (stepX == 0) ? INF : NextBoundaryT(rayStart.x, dir.x, currentWB.x, stepX);
	float sideDistY = (stepY == 0) ? INF : NextBoundaryT(rayStart.y, dir.y, currentWB.y, stepY);
	float sideDistZ = (stepZ == 0) ? INF : NextBoundaryT(rayStart.z, dir.z, currentWB.z, stepZ);

	// 最大ステップ
	const int32_t maxSteps = 2048;

	// 直前に跨いだ面（＝ currentWB に入った面）
	AABBFace enterFace = AABBFace::NONE;


	for (int32_t i = 0; i < maxSteps; ++i)
	{
		// currentWB -> chunk/local
		const Vector3int chunkPos = WorldChunkIndexFromWorldBlock(currentWB);
		const Vector3int local = LocalIndexFromWorldBlock(currentWB);

		Chunk* chunk = GetChunk(chunkPos);
		if (chunk)
		{
			// local.y は縦制限があるので範囲チェック
			if (0 <= local.x && local.x < Constexprs::kChunkBlockCountX &&
				0 <= local.y && local.y < Constexprs::kChunkBlockCountY &&
				0 <= local.z && local.z < Constexprs::kChunkBlockCountZ)
			{
				BlockID* blockID = chunk->GetBlockID(local);
				if (blockID && *blockID != BlockID::Air)
				{
					const AABB& aabb = GetAABB(chunkPos, local);

					result.blockID = blockID;
					result.chunkIndex = chunkPos;
					result.localIndex = local;
					result.face = enterFace;

					// 「ブロック中心まで」ではなく「侵入面まで」の距離を返す
					// 今回のSweepは軸レイ(±1,0,0等)なのでこの計算でOK
					float dist = 0.0f;

					switch (enterFace)
					{
					case AABBFace::XPlus:   dist = std::abs(aabb.min.x - rayStart.x); break;
					case AABBFace::XMinus:  dist = std::abs(aabb.max.x - rayStart.x); break;
					case AABBFace::YMinus: dist = std::abs(aabb.min.y - rayStart.y); break;
					case AABBFace::YPlus:    dist = std::abs(aabb.max.y - rayStart.y); break;
					case AABBFace::ZMinus:   dist = std::abs(aabb.min.z - rayStart.z); break;
					case AABBFace::ZPlus:  dist = std::abs(aabb.max.z - rayStart.z); break;
					default:
						// startが既にブロック内などのケース
						dist = 0.0f;
						break;
					}

					result.distance = dist;
					return result;
				}
			}
		}

		// 終点ブロックまで到達したら終了
		if (currentWB == endWB) return std::nullopt;

		// 次に跨ぐ境界（最小のsideDist）を選ぶ
		if (sideDistX < sideDistY)
		{
			if (sideDistX < sideDistZ)
			{
				// X方向へ進む
				currentWB.x += stepX;

				// X方向に進む場合、入ってきた面は stepX の反対側
				// stepX=+1 なら “LEFT面から入る”、stepX=-1 なら “RIGHT面から入る”
				enterFace = (stepX > 0) ? AABBFace::XPlus : AABBFace::XMinus;

				sideDistX += deltaDistX;
			}
			else
			{
				// Z方向へ進む
				currentWB.z += stepZ;

				// stepZ=+1 なら “BACK面から入る”、stepZ=-1 なら “FRONT面から入る”
				enterFace = (stepZ > 0) ? AABBFace::ZMinus : AABBFace::ZPlus;

				sideDistZ += deltaDistZ;
			}
		}
		else
		{
			if (sideDistY < sideDistZ)
			{
				// Y方向へ進む
				currentWB.y += stepY;

				// stepY=+1 なら “BOTTOM面から入る”、stepY=-1 なら “TOP面から入る”
				enterFace = (stepY > 0) ? AABBFace::YMinus : AABBFace::YPlus;

				sideDistY += deltaDistY;
			}
			else
			{
				// Z方向へ進む
				currentWB.z += stepZ;

				enterFace = (stepZ > 0) ? AABBFace::ZMinus : AABBFace::ZPlus;

				sideDistZ += deltaDistZ;
			}
		}

		// 伸びすぎ防止：レイ長を超えたら終了（tの近似として最小sideDistを使う）
		const float tApprox = std::min(sideDistX, std::min(sideDistY, sideDistZ));
		if (tApprox > rayLen) return std::nullopt;
	}

	return std::nullopt;
}
RayHitResult Terrain::GetFirstHitByRay(const Ray& ray, float maxDistance, const ICharacter* ignore) const
{
	RayHitResult best{};
	//
	//// 1) ブロック
	//if (auto b = GetBlockByCrossedRay(ray, maxDistance); b.has_value())
	//{
	//	best.type = RayHitResult::Type::Block;
	//	best.blockHit = b.value();
	//	best.distance = b->distance;
	//}
	//
	//// 2) キャラ（登録済みキャラのAABBと判定）
	//float bestCharDist = std::numeric_limits<float>::infinity();
	//ICharacter* bestChar = nullptr;
	//
	//// characters_ を保持している前提
	//for (ICharacter* c : characters_)
	//{
	//	if (!c) continue;
	//	if (c == ignore) continue;
	//
	//	// 自分自身を除外したい場合は呼び出し側で ray.origin の所有者を渡す仕組みが必要。
	//	// ここでは「Rayの原点がそのキャラAABB内なら無視」程度で回避する。
	//	const AABB& ca = c->data_.aabbs[0];
	//
	//	float t = 0.0f;
	//	if (!RayIntersectAABB_FirstT(ray, ca, t)) continue;
	//	if (t < 0.0f) continue;
	//
	//	const float dist = t; // ray.diff が正規化されている前提。Player/Enemyでは Normalized() している。
	//	if (dist <= maxDistance && dist < bestCharDist)
	//	{
	//		bestCharDist = dist;
	//		bestChar = c;
	//	}
	//}
	//
	//if (bestChar)
	//{
	//	// ブロックより手前ならキャラ優先
	//	if (best.type == RayHitResult::Type::None || bestCharDist < best.distance)
	//	{
	//		best.type = RayHitResult::Type::Character;
	//		best.Character = bestChar;
	//		best.distance = bestCharDist;
	//	}
	//}
	//
	return best;
}
std::optional<Vector3> Terrain::GetPositionByCrossedRay(const Ray& ray) const
{
	AABB aabb = GetAABB(ray.origin);

	// まずAABBで大まかに判定
	if (!IsCollision(ray, aabb))
	{
		return std::nullopt;
	}

	// AABBに当たっていた場合のみ、三角形ごとに詳細判定 最近衝突点を返す
	std::optional<Vector3> closestPoint = std::nullopt;
	float closestDist = std::numeric_limits<float>::infinity();

	// AABBの各面を構成する三角形を取得
	Triangle triangles[12];
	triangles[0] = Triangle{
		Vector3{aabb.min.x, aabb.min.y, aabb.min.z},
		Vector3{aabb.max.x, aabb.min.y, aabb.min.z},
		Vector3{aabb.max.x, aabb.max.y, aabb.min.z} };
	triangles[1] = Triangle{
		Vector3{aabb.min.x, aabb.min.y, aabb.min.z},
		Vector3{aabb.max.x, aabb.max.y, aabb.min.z},
		Vector3{aabb.min.x, aabb.max.y, aabb.min.z} };
	triangles[2] = Triangle{
		Vector3{aabb.min.x, aabb.min.y, aabb.max.z},
		Vector3{aabb.max.x, aabb.max.y, aabb.max.z},
		Vector3{aabb.max.x, aabb.min.y, aabb.max.z} };
	triangles[3] = Triangle{
		Vector3{aabb.min.x, aabb.min.y, aabb.max.z},
		Vector3{aabb.min.x, aabb.max.y, aabb.max.z},
		Vector3{aabb.max.x, aabb.max.y, aabb.max.z} };
	triangles[4] = Triangle{
		Vector3{aabb.min.x, aabb.min.y, aabb.min.z},
		Vector3{aabb.min.x, aabb.min.y, aabb.max.z},
		Vector3{aabb.min.x, aabb.max.y, aabb.max.z} };
	triangles[5] = Triangle{
		Vector3{aabb.min.x, aabb.min.y, aabb.min.z},
		Vector3{aabb.min.x, aabb.max.y, aabb.max.z},
		Vector3{aabb.min.x, aabb.max.y, aabb.min.z} };
	triangles[6] = Triangle{
		Vector3{aabb.max.x, aabb.min.y, aabb.min.z},
		Vector3{aabb.max.x, aabb.max.y, aabb.min.z},
		Vector3{aabb.max.x, aabb.max.y, aabb.max.z} };
	triangles[7] = Triangle{
		Vector3{aabb.max.x, aabb.min.y, aabb.min.z},
		Vector3{aabb.max.x, aabb.max.y, aabb.max.z},
		Vector3{aabb.max.x, aabb.min.y, aabb.max.z} };
	triangles[8] = Triangle{
		Vector3{aabb.min.x, aabb.min.y, aabb.min.z},
		Vector3{aabb.max.x, aabb.min.y, aabb.min.z},
		Vector3{aabb.max.x, aabb.min.y, aabb.max.z} };
	triangles[9] = Triangle{
		Vector3{aabb.min.x, aabb.min.y, aabb.min.z},
		Vector3{aabb.max.x, aabb.min.y, aabb.max.z},
		Vector3{aabb.min.x, aabb.min.y, aabb.max.z} };
	triangles[10] = Triangle{
		Vector3{aabb.min.x, aabb.max.y, aabb.min.z},
		Vector3{aabb.max.x, aabb.max.y, aabb.max.z},
		Vector3{aabb.max.x, aabb.max.y, aabb.min.z} };
	triangles[11] = Triangle{
		Vector3{aabb.min.x, aabb.max.y, aabb.min.z},
		Vector3{aabb.min.x, aabb.max.y, aabb.max.z},
		Vector3{aabb.max.x, aabb.max.y, aabb.max.z} };
	for (const Triangle& t : triangles)
	{
		std::optional<Vector3> pos = IntersectRayTriangle(ray, t);
		if (pos != std::nullopt)
		{
			// 衝突点までの距離を計算
			float dist = (pos.value() - ray.origin).Length();
			if (dist < closestDist)
			{
				closestDist = dist;
				closestPoint = pos;
			}
		}
	}

	return closestPoint;
}

// キャラクター登録/解除
void Terrain::RegisterCharacter(ICharacter* c)
{
	characters_.push_back(c);
}
void Terrain::UnregisterCharacter(ICharacter* c)
{
	characters_.erase(std::remove(characters_.begin(), characters_.end(), c), characters_.end());
}
