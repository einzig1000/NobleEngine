#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <GameObjects/Map/Terrain/TerrainDataManager/Generator/TerrainGenerator.h>
#include <atomic>
#include <cstdint>
#include <stop_token>
#include <vector>

/// <summary>
/// 星全体の地表の高さを、荒さの段ごとに「最小・最大」でまとめた表
/// 粗いボクセルの中に1個でもブロックがあるか(最大)、全部埋まっているか(最小)が、チャンクを生成せずに分かる
/// </summary>
class SurfaceHeightTable
{
public:
	// 高さの範囲(y < 高さ がブロック)
	struct Range
	{
		int32_t min = 0;
		int32_t max = 0;
	};

	// 表に残す一番細かい段(これより細かい段は、その場で計算した方が表が小さくて済む)
	static constexpr int32_t kMinLevel = 3;

	SurfaceHeightTable(const TerrainGenerator& generator);
	~SurfaceHeightTable();

	// 表が完成したか
	bool IsReady() const { return isReady_.load(std::memory_order_acquire); }

	/// <summary>
	/// 段levelのボクセル列(2^level x 2^level ブロックの柱)の高さの範囲。星の外は {0, 0}
	/// </summary>
	/// <param name="level">kMinLevel以上</param>
	/// <param name="voxelX">ワールドのボクセル番号(ブロック番号 / 2^level)</param>
	/// <param name="voxelZ">ワールドのボクセル番号(ブロック番号 / 2^level)</param>
	Range GetRange(int32_t level, int32_t voxelX, int32_t voxelZ) const;

	// 星全体の壊せる地面のブロック数(岩盤と木は含まない)。表が完成してから使う
	uint64_t GetGroundBlockCount() const { return groundBlockCount_; }

private:
	// 1つの段の表
	struct Layer
	{
		int32_t size = 0;			// 1辺のボクセル数
		std::vector<uint16_t> min;
		std::vector<uint16_t> max;
	};

	// 表を作る
	void Build(std::stop_token stopToken);

	// 別スレッドから使うので複製を持つ(途中でシード値を変えられても影響を受けない)
	TerrainGenerator generator_;
	// [0] = kMinLevel の段
	std::vector<Layer> layers_;
	// 星全体の壊せる地面のブロック数
	uint64_t groundBlockCount_ = 0;

	std::atomic<bool> isReady_ = false;

	// 表を作る仕事
	Game::Job::Future<void> buildTask_;
};