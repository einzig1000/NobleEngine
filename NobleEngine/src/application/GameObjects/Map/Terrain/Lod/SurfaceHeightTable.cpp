#include "SurfaceHeightTable.h"
#include <algorithm>
#include <limits>

SurfaceHeightTable::SurfaceHeightTable(const TerrainGenerator& generator)
	: generator_(generator)
{
	buildTask_ = Game::Job::Submit("高さの表の作成", [this](std::stop_token stopToken) { Build(stopToken); });
}

SurfaceHeightTable::~SurfaceHeightTable()
{
	// 作成中なら取り消して、終わるまで待つ(仕事がthisを使っているため)
	buildTask_.Cancel();
	buildTask_.Wait();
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

void SurfaceHeightTable::Build(std::stop_token stopToken)
{
	constexpr int32_t kStep = 1 << kMinLevel;
	constexpr int32_t kStarBlockCount = Constexprs::kStarChunkCount * Constexprs::kChunkBlockCountX;

	// 1. 一番細かい段(8x8列ごとの最小・最大)を、作業スレッド全員で1行ずつ手分けして作る
	Layer base;
	base.size = kStarBlockCount / kStep;
	base.min.resize(static_cast<size_t>(base.size) * base.size);
	base.max.resize(static_cast<size_t>(base.size) * base.size);

	// 星全体の壊せる地面のブロック数(行ごとに数えて最後に足す)
	std::atomic<uint64_t> groundBlockCount = 0;

	const bool isSucceeded = Game::Job::ParallelFor("高さの表の行", base.size, [this, &base, &groundBlockCount, &stopToken](int32_t row)
		{
			// 取り消されたら残りの行は何もしない
			if (stopToken.stop_requested()) return;

			uint64_t rowBlockCount = 0;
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
						// 一番下の1段は壊せない岩盤なので数えない
						rowBlockCount += static_cast<uint64_t>(std::max(height - 1, 0));
					}
				}

				// 行ごとに書く場所が別なので、同時に書いても混ざらない
				const size_t index = static_cast<size_t>(row) * base.size + column;
				base.min[index] = static_cast<uint16_t>(range.min);
				base.max[index] = static_cast<uint16_t>(range.max);
			}
			groundBlockCount.fetch_add(rowBlockCount, std::memory_order_relaxed);
		});
	if (!isSucceeded || stopToken.stop_requested()) return;

	groundBlockCount_ = groundBlockCount.load(std::memory_order_relaxed);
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
