#pragma once
#include <Game.h>
#include <definition/definition.h>
#include <span>
#include <vector>

class FaceDataPagePool;
class VoxelGpuPool;
class VoxelDrawList;
struct BakeWorkspace;

/// <summary>
/// ボクセルの配列から露出面を作る
/// 面は共有の面ページに、グループごとの面数とオフセットはVoxelGpuPoolから借りた区画に書く
/// 作り直しは新しい区画で行い、終わったら切り替える
/// </summary>
class VoxelMesh
{
public:
	// UpdateBakeの結果
	enum class BakeResult
	{
		None,		// 何も終わっていない
		Finished,	// 面を作り終わった
		OutOfPages,	// 面ページが足りず作れなかった
	};

	VoxelMesh(FaceDataPagePool* pagePool, VoxelGpuPool* gpuPool, const Vector3int& originBlockWorldIndex, float blockSize);
	~VoxelMesh();
	VoxelMesh(const VoxelMesh&) = delete;
	VoxelMesh& operator=(const VoxelMesh&) = delete;

	/// <summary>
	/// 面を作り始める。始められなければfalse
	/// </summary>
	/// <param name="voxels">34x66x34のブロックID(外周1個ずつはとなりの分)。呼んだ時点の中身がGPUへ送られる</param>
	bool TryBeginBake(std::span<const uint32_t> voxels);
	// 作業を進める
	BakeResult UpdateBake();
	// 作り終わった面に切り替える(作り終わった面が無ければ何もしない)
	void Commit();

	void Update(int32_t cameraID);
	void Draw(VoxelDrawList& drawList) const;

	// 面を作っている途中か
	bool IsBaking() const { return workspace_ != nullptr; }

private:
	// Count.CSの起動・ReadBack申請
	void DispatchCount(std::span<const uint32_t> voxels);
	// Write.CSの起動・ページ確保。ページが足りなければfalse
	bool DispatchWrite(uint32_t totalFaces);
	// 作り終わった区画とページを切り替え待ちとして持つ
	void SetFinished(int32_t region, std::vector<uint32_t>&& pages);

private:
	// 全体で共有の面ページプール
	FaceDataPagePool* pagePool_ = nullptr;
	// 全体で共有のGPUリソースプール
	VoxelGpuPool* gpuPool_ = nullptr;

	// 左下奥(x-,y-,z-)のボクセルがワールドで言うと何個目にあるか
	Vector3int originBlockWorldIndex_;
	// 1ボクセルの大きさ
	float blockSize_ = Constexprs::kBlockSize;
	// カリング用のAABB
	AABB aabb_;
	bool inCamera_ = false;


	// 作業中に借りている作業場(作業していない時はnullptr)
	BakeWorkspace* workspace_ = nullptr;
	// 作業中に面数・オフセットを書いている区画
	int32_t bakingRegion_ = -1;
	// 進行中の読み戻しトークン
	int32_t readbackToken_ = -1;
	// Count.CSに読ませたボクセルのSRV。Write.CSにも同じものを読ませる
	uint32_t voxelsSrv_ = UINT32_MAX;

	// 作り終わって切り替えを待っている区画とページ
	bool hasFinished_ = false;
	int32_t finishedRegion_ = -1;
	std::vector<uint32_t> finishedPages_;

	// 描いている区画(面が無ければ-1)
	int32_t activeRegion_ = -1;
	// 描いている面のページ番号一覧
	std::vector<uint32_t> pages_;
};
