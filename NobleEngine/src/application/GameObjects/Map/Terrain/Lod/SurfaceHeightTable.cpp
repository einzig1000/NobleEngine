#include "SurfaceHeightTable.h"
#include <algorithm>
#include <limits>

SurfaceHeightTable::SurfaceHeightTable(const TerrainGenerator& generator)
	: generator_(generator)
{
	thread_ = std::thread(&SurfaceHeightTable::Build, this);
}

SurfaceHeightTable::~SurfaceHeightTable()
{
	isCancelled_ = true;
	if (thread_.joinable()) thread_.join();
}

SurfaceHeightTable::Range SurfaceHeightTable::GetRange(int32_t level, int32_t voxelX, int32_t voxelZ) const
{
	const Layer& layer = layers_[level - kMinLevel];

	// 原点が星の中心なので、半分ずらして 0 から始まる番号にする
	const int32_t x = voxelX + layer.size / 2;
	const int32_t z = voxelZ + layer.size / 2;
	if (x < 0 || x >= layer.size || z < 0 || z >= layer.size) return {};

	const size_t index = static_cast<size_t>(x) * layer.size + z;
	return Range{ layer.min[index], layer.max[index] };
}

void SurfaceHeightTable::Build()
{
	constexpr int32_t kStep = 1 << kMinLevel;
	constexpr int32_t kStarBlockCount = Constexprs::kStarChunkCount * Constexprs::kChunkBlockCountX;

	// 1. 一番細かい段(8x8列ごとの最小・最大)を、空いているスレッド全部で手分けして作る
	Layer base;
	base.size = kStarBlockCount / kStep;
	base.min.resize(static_cast<size_t>(base.size) * base.size);
	base.max.resize(static_cast<size_t>(base.size) * base.size);

	std::atomic<int32_t> nextRow = 0;
	auto BuildRows = [&]()
		{
			for (;;)
			{
				const int32_t row = nextRow++;
				if (row >= base.size || isCancelled_) return;

				for (int32_t column = 0; column < base.size; ++column)
				{
					const int32_t originX = row * kStep - kStarBlockCount / 2;
					const int32_t originZ = column * kStep - kStarBlockCount / 2;

					Range range{ std::numeric_limits<int32_t>::max(), 0 };
					for (int32_t x = 0; x < kStep; ++x)
					{
						for (int32_t z = 0; z < kStep; ++z)
						{
							const int32_t height = generator_.SurfaceHeight(originX + x, originZ + z);
							range.min = std::min(range.min, height);
							range.max = std::max(range.max, height);
						}
					}

					const size_t index = static_cast<size_t>(row) * base.size + column;
					base.min[index] = static_cast<uint16_t>(range.min);
					base.max[index] = static_cast<uint16_t>(range.max);
				}
			}
		};

	// メインスレッドの分を1つ残す
	const uint32_t threadCount = std::max(2u, std::thread::hardware_concurrency()) - 1u;
	std::vector<std::thread> threads;
	for (uint32_t i = 0; i < threadCount; ++i) threads.emplace_back(BuildRows);
	for (std::thread& thread : threads) thread.join();
	if (isCancelled_) return;

	layers_.push_back(std::move(base));

	// 2. 2x2 を1つにまとめながら、1x1になるまで粗い段を作る
	while (layers_.back().size > 1)
	{
		const Layer& fine = layers_.back();
		Layer coarse;
		coarse.size = fine.size / 2;
		coarse.min.resize(static_cast<size_t>(coarse.size) * coarse.size);
		coarse.max.resize(static_cast<size_t>(coarse.size) * coarse.size);

		for (int32_t x = 0; x < coarse.size; ++x)
		{
			for (int32_t z = 0; z < coarse.size; ++z)
			{
				const size_t i00 = static_cast<size_t>(x * 2) * fine.size + z * 2;
				const size_t i10 = i00 + fine.size;
				const size_t index = static_cast<size_t>(x) * coarse.size + z;
				coarse.min[index] = std::min({ fine.min[i00], fine.min[i00 + 1], fine.min[i10], fine.min[i10 + 1] });
				coarse.max[index] = std::max({ fine.max[i00], fine.max[i00 + 1], fine.max[i10], fine.max[i10 + 1] });
			}
		}
		layers_.push_back(std::move(coarse));
	}

	isReady_.store(true, std::memory_order_release);
}