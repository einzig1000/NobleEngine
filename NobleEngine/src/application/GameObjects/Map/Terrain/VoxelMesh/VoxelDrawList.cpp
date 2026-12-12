#include "VoxelDrawList.h"
#include <GameObjects/Map/Terrain/FaceDataPagePool/FaceDataPagePool.h>
#include <GameObjects/Map/Terrain/VoxelGpuPool/VoxelGpuPool.h>
#include <App.h>

VoxelDrawList::VoxelDrawList(const FaceDataPagePool* pagePool, const VoxelGpuPool* gpuPool)
	: pagePool_(pagePool), gpuPool_(gpuPool)
{
	drawTableResourceID_ = Game::Resource::CreateDynamic();
	pageListResourceID_ = Game::Resource::CreateDynamic();

	// 描画オブジェクト
	render_ = std::make_unique<RenderObject>();
	render_->psoConfig_.ms = "assets/shaders/Block/4.5.1/Block.MS.hlsl";
	render_->psoConfig_.ps = "assets/shaders/Block/2.0.0/Block.PS.hlsl";
	render_->psoConfig_.as = "assets/shaders/Block/4.5.1/Block.AS.hlsl";
	render_->psoConfig_.rasterizerID = RasterizerID::Solid_FrontCull;
	render_->SetupFromShaders();
	constexpr uint32_t kASGroupSize = 32;
	render_->instanceNum_ = (Constexprs::kGroupCount + kASGroupSize - 1) / kASGroupSize;
}

VoxelDrawList::~VoxelDrawList()
{
	Game::Resource::Destroy(drawTableResourceID_);
	Game::Resource::Destroy(pageListResourceID_);
}

void VoxelDrawList::UpdateCamera(int32_t cameraID)
{
	viewProjectionMatrix_ = Game::Camera::Getter::GetViewProjectionMatrix(cameraID);
}

void VoxelDrawList::Add(const Vector3int& originBlockWorldIndex, float blockSize, uint32_t regionBase, const std::vector<uint32_t>& pages)
{
	// 描画数上限
	if (rows_.size() >= kMaxRows) return;

	Row row;
	row.originBlockWorldIndex = originBlockWorldIndex;
	row.blockSize = blockSize;
	row.regionBase = regionBase;
	row.pageListOffset = static_cast<uint32_t>(pageList_.size());
	row.pageCount = static_cast<uint32_t>(pages.size());
	rows_.push_back(row);

	pageList_.insert(pageList_.end(), pages.begin(), pages.end());
}

void VoxelDrawList::Draw(int32_t renderTargetID)
{
	lastRowCount_ = static_cast<uint32_t>(rows_.size());

	// 描く物が無い
	if (rows_.empty()) return;

	// 描画表とページ番号一覧を、このフレーム用のバッファに書き込む
	Game::Resource::UpdateData(drawTableResourceID_, rows_);
	Game::Resource::UpdateData(pageListResourceID_, pageList_);

	const uint32_t drawTableSrv = Game::Resource::GetSRV(drawTableResourceID_);
	const uint32_t groupInfoSrv = Game::Resource::GetSRV(gpuPool_->GetGroupInfoResourceID());

	Vector4uint asHeapSlotTable = Vector4uint(drawTableSrv, groupInfoSrv, 0, 0);
	Vector4uint asChunkInfo = Vector4uint(Constexprs::kChunkBlockCountX, Constexprs::kChunkBlockCountY, Constexprs::kChunkBlockCountZ, 0);
	render_->SetBRegisterData(0, ShaderType::AmplificationShader, &asHeapSlotTable);
	render_->SetBRegisterData(1, ShaderType::AmplificationShader, &asChunkInfo);
	render_->SetBRegisterData(2, ShaderType::AmplificationShader, &viewProjectionMatrix_);

	Vector4uint msSrvIndexTable = Vector4uint(
		App::Data::Item::GetBlockInfoTableHeapSlot(),
		Game::Resource::GetSRV(pagePool_->GetSharedResourceID()),
		groupInfoSrv,
		0);
	Vector4uint msDrawInfo = Vector4uint(
		drawTableSrv,
		Game::Resource::GetSRV(pageListResourceID_),
		FaceDataPagePool::kPageSize,
		0);
	render_->SetBRegisterData(0, ShaderType::MeshShader, &msSrvIndexTable);
	render_->SetBRegisterData(1, ShaderType::MeshShader, &msDrawInfo);
	render_->SetBRegisterData(2, ShaderType::MeshShader, &viewProjectionMatrix_);

	// 1行 = 描く物1個
	render_->meshGroupCountY_ = lastRowCount_;
	render_->Draw(renderTargetID);

	rows_.clear();
	pageList_.clear();
}
