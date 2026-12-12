#pragma once
#include <cstdint>

namespace Constexprs
{
	static constexpr int32_t kChunkBlockCountX = 32;	// チャンクのX方向のブロック数
	static constexpr int32_t kChunkBlockCountY = 64;	// チャンクのY方向のブロック数
	static constexpr int32_t kChunkBlockCountZ = 32;	// チャンクのZ方向のブロック数
	// Y軸のチャンクを何段積み上げるか
	static constexpr int32_t kChunkStackHeight = 32;
	// XZ方向のチャンク数。原点が星の中心
	static constexpr int32_t kStarChunkCount = 512;
	// 世界の一番上のブロック
	static constexpr int32_t kWorldMaxY = Constexprs::kChunkStackHeight * Constexprs::kChunkBlockCountY - 1;


	// チャンク内のグループ数(1グループ = 2x2x2のブロック群。１メッシュレットとして扱える)
	static constexpr uint32_t kGroupCount = (kChunkBlockCountX * kChunkBlockCountY * kChunkBlockCountZ) / 8;
	// １グループ(8ブロック)の最大面数
	static constexpr uint32_t kMaxFacesPerGroup = 48;
	// １チャンクの最大面数
	static constexpr uint32_t kMaxFacesPerChunk = (kGroupCount * kMaxFacesPerGroup) / 48;
	// 1チャンク + 全方向１ブロック の最大ブロック数
	static constexpr uint32_t kMaxBlocksPerChunkPlusHalo = (kChunkBlockCountX + 2) * (kChunkBlockCountY + 2) * (kChunkBlockCountZ + 2);

	// 一番粗い段(1ボクセル = 2^kLodMaxLevelブロック)
	static constexpr int32_t kLodMaxLevel = 6;
	// 1ブロック単位で描く半径(チャンク)。横方向と縦方向
	static constexpr int32_t kLodRadiusXZ = 8;
	static constexpr int32_t kLodRadiusY = 2;

	// 落下速度の最大値
	static constexpr float kMaxFallSpeed = 50.0f;

	// ブロックのサイズ
	static constexpr float kBlockSize = 0.1f;

	// 重力
	//static constexpr float kGravity = -18.0f;
	static constexpr float kGravity = -9.0f;


}
