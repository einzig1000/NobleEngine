#include "VoxelSource.h"
#include <GameObjects/Map/Terrain/TerrainDataManager/Generator/TerrainGenerator.h>
#include <GameObjects/Map/Terrain/Lod/SurfaceHeightTable.h>
#include <algorithm>
#include <limits>

VoxelSource::VoxelSource(const TerrainGenerator& generator, const SurfaceHeightTable& heightTable)
	: generator_(generator), heightTable_(heightTable)
{}

std::vector<uint32_t> VoxelSource::Create(int32_t level, const Vector3int& nodeIndex) const
{
	// 段0はチャンクと同じ正確な生成
	if (level == 0)
	{
		std::vector<uint32_t> voxels(Constexprs::kMaxBlocksPerChunkPlusHalo);
		generator_.CreateChunkVoxels(nodeIndex, voxels);
		return voxels;
	}

	const Vector3int voxelOrigin(
		nodeIndex.x * Constexprs::kChunkBlockCountX,
		nodeIndex.y * Constexprs::kChunkBlockCountY,
		nodeIndex.z * Constexprs::kChunkBlockCountZ);
	return CreateCoarse(level, voxelOrigin);
}

std::vector<uint32_t> VoxelSource::CreateCoarse(int32_t level, const Vector3int& voxelOrigin) const
{
	constexpr int32_t kSizeX = Constexprs::kChunkBlockCountX + 2;
	constexpr int32_t kSizeY = Constexprs::kChunkBlockCountY + 2;
	const int32_t voxelSize = 1 << level;

	std::vector<uint32_t> voxels(Constexprs::kMaxBlocksPerChunkPlusHalo, static_cast<uint32_t>(BlockID::Air));

	// 1ボクセル分の柱の高さの範囲
	auto GetRange = [&](int32_t voxelX, int32_t voxelZ) -> SurfaceHeightTable::Range
		{
			if (level >= SurfaceHeightTable::kMinLevel) return heightTable_.GetRange(level, voxelX, voxelZ);

			// 細かい段は表に無いので、その場で計算する
			if (!generator_.IsInsideStar(voxelX * voxelSize, voxelZ * voxelSize)) return {};
			SurfaceHeightTable::Range range{ std::numeric_limits<int32_t>::max(), 0 };
			for (int32_t x = 0; x < voxelSize; ++x)
			{
				for (int32_t z = 0; z < voxelSize; ++z)
				{
					const int32_t height = generator_.SurfaceHeight(voxelX * voxelSize + x, voxelZ * voxelSize + z);
					range.min = std::min(range.min, height);
					range.max = std::max(range.max, height);
				}
			}
			return range;
		};

	// 1. 地面
	for (int32_t z = -1; z <= Constexprs::kChunkBlockCountZ; ++z)
	{
		for (int32_t x = -1; x <= Constexprs::kChunkBlockCountX; ++x)
		{
			const SurfaceHeightTable::Range range = GetRange(voxelOrigin.x + x, voxelOrigin.z + z);
			const int32_t dirtBottom = range.max - static_cast<int32_t>(static_cast<float>(range.max) * 0.1f);
			const bool isSideHalo = x < 0 || x == Constexprs::kChunkBlockCountX || z < 0 || z == Constexprs::kChunkBlockCountZ;

			for (int32_t y = -1; y <= Constexprs::kChunkBlockCountY; ++y)
			{
				// このボクセルが占める高さ(bottom以上、top未満)
				const int32_t bottom = (voxelOrigin.y + y) * voxelSize;
				const int32_t top = bottom + voxelSize;
				if (bottom < 0) continue;

				BlockID id = BlockID::Air;
				if (isSideHalo || y < 0 || y == Constexprs::kChunkBlockCountY)
				{
					// となりのノード: 中が全部埋まっている時だけ「ある」ことにする(境目に穴を開けないため)
					if (top <= range.min) id = BlockID::Stone;
				}
				else if (bottom < range.max)
				{
					// 自分: 中に1個でもブロックがあれば「ある」
					if (top >= range.max)		id = BlockID::Grass;
					else if (bottom == 0)		id = BlockID::Bedrock;
					else if (top > dirtBottom)	id = BlockID::Dirt;
					else						id = BlockID::Stone;
				}

				voxels[(x + 1) + (y + 1) * kSizeX + (z + 1) * kSizeX * kSizeY] = static_cast<uint32_t>(id);
			}
		}
	}

	// 2. 木
	generator_.PlaceTreesCoarse(voxelOrigin, voxelSize, voxels);

	return voxels;
}
