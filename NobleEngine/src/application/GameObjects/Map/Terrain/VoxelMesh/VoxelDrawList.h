#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <memory>
#include <vector>

class FaceDataPagePool;
class VoxelGpuPool;

/// <summary>
/// 地形の描く物(チャンクと粗いノード)を描画表にまとめ、1回のDispatchMeshで描くクラス
/// 描画表の1行 = 描く物1個。ASのグループを(256,行数,1)で起動し、ASは自分の行を読んで描く物を知る
/// </summary>
class VoxelDrawList
{
public:
	// 描く物1個分の情報(シェーダーのDrawRowと同じ並び)
	struct Row
	{
		// 左下奥(x-,y-,z-)のボクセルがワールドで言うと何個目にあるか
		Vector3int originBlockWorldIndex;
		// 1ボクセルの大きさ(LODのレベル次第で変わる。1.0f, 2.0f, 4.0f...)
		float blockSize = 0.0f;
		// 面数・オフセットの表のうち、自分の区画の先頭
		uint32_t regionBase = 0;
		// ページ番号一覧のうち、自分の分の先頭
		uint32_t pageListOffset = 0;
		// 保有ページ数
		uint32_t pageCount = 0;
		// パディング
		uint32_t _pad0 = 0;
	};
	static_assert(sizeof(Row) == 32);


public:

	VoxelDrawList(const FaceDataPagePool* pagePool, const VoxelGpuPool* gpuPool);
	~VoxelDrawList();
	VoxelDrawList(const VoxelDrawList&) = delete;
	VoxelDrawList& operator=(const VoxelDrawList&) = delete;

	// カメラの行列を受け取る
	void UpdateCamera(int32_t cameraID);

	// 描く物を描画リストに載せる
	void Add(const Vector3int& originBlockWorldIndex, float blockSize, uint32_t regionBase, const std::vector<uint32_t>& pages);
	// 描画表に載せた物をまとめて描く
	void Draw(int32_t renderTargetID);

	// 前回描いた行数
	uint32_t GetLastRowCount() const { return lastRowCount_; }

private:
	// 1回で描ける行数の上限(DispatchMeshのグループ数の上限2^22を1行の256グループで割った数)
	static constexpr uint32_t kMaxRows = 16384;

	// 共有の面ページプール
	const FaceDataPagePool* pagePool_ = nullptr;
	// 面数・オフセットの表を持つプール
	const VoxelGpuPool* gpuPool_ = nullptr;

	// 描画オブジェクト
	std::unique_ptr<RenderObject> render_;
	// 描画表のリソースID
	int32_t drawTableResourceID_ = -1;
	// 描く物全部のページ番号一覧のリソースID
	int32_t pageListResourceID_ = -1;

	Matrix4x4 viewProjectionMatrix_;

	// 今のフレームの描画表
	std::vector<Row> rows_;
	// 今のフレームのページ番号一覧(描く物の分を順につなげたもの)
	std::vector<uint32_t> pageList_;
	// 前回描いた行数
	uint32_t lastRowCount_ = 0;
};