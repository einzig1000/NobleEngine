#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <vector>

class TerrainGenerator;
class SurfaceHeightTable;

/// <summary>
/// 段と場所を渡すとその範囲のボクセル(34x66x34、外周1個ずつはとなりの分)を返すクラス
/// 段0はチャンクと同じ正確な生成、段1以上は高さの表から作る粗い生成
/// 別スレッドから呼んでよい
/// </summary>
class VoxelSource
{
public:
	VoxelSource(const TerrainGenerator& generator, const SurfaceHeightTable& heightTable);

	/// <summary>
	/// ボクセルを作る
	/// </summary>
	/// <param name="level">段(1ボクセル = 2^levelブロック)</param>
	/// <param name="nodeIndex">段levelでの番号(段0ならチャンクの番号)</param>
	std::vector<uint32_t> Create(int32_t level, const Vector3int& nodeIndex) const;

private:
	// 粗い生成(voxelOrigin = 配列の内側の最小の角のワールドのボクセル番号)
	std::vector<uint32_t> CreateCoarse(int32_t level, const Vector3int& voxelOrigin) const;

private:
	const TerrainGenerator& generator_;
	const SurfaceHeightTable& heightTable_;
};
