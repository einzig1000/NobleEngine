#include "StarMiningProgress.h"
#include <System/EventBus/EventBus.h>
#include <GameObjects/Map/Terrain/Terrain.h>
#include <EngineDefinition/EngineConstexprs.h>
#include <any>
#include <format>

namespace
{
	// 画面の上端からの距離(px)
	constexpr float kTopMargin = 10.0f;
	// 行の高さ(文字の大きさの何倍か)
	constexpr float kLineSpacing = 1.2f;
	// 文字の縁取りの太さ(px)。小さい文字は太くすると潰れる
	constexpr float kPercentOutlineWidth = 2.0f;
	constexpr float kSubOutlineWidth = 1.0f;

	const Vector4 kPercentColor = { 1.0f, 0.85f, 0.35f, 1.0f };
	const Vector4 kSubColor = { 0.0f, 0.0f, 0.0f, 1.0f };

	// 小数点以下の桁数が7桁なので、1%を10000000として整数で持つ
	constexpr uint64_t kUnitsPerPercent = 10000000;

	// 採掘率の文字を作る
	std::string MakePercentText(uint64_t mined, uint64_t total)
	{
		uint64_t units = kUnitsPerPercent * 100;
		if (mined < total)
		{
			// 切り捨てる
			units = static_cast<uint64_t>(static_cast<double>(mined) / static_cast<double>(total) * static_cast<double>(kUnitsPerPercent * 100));
		}
		return std::format("{}.{:07}%", units / kUnitsPerPercent, units % kUnitsPerPercent);
	}

	// 3桁ごとにカンマを入れる
	std::string MakeCommaText(uint64_t value)
	{
		std::string text = std::to_string(value);
		for (int32_t i = static_cast<int32_t>(text.size()) - 3; i > 0; i -= 3)
		{
			text.insert(static_cast<size_t>(i), ",");
		}
		return text;
	}
}

StarMiningProgress::StarMiningProgress()
{}

StarMiningProgress::~StarMiningProgress()
{}

void StarMiningProgress::Initialize()
{}

void StarMiningProgress::ReadEvents()
{
	if (!eventBus_) return;

	for (const Event& event : eventBus_->GetEvents(EventType::StarMiningProgressChanged))
	{
		const auto* data = std::any_cast<Terrain::StarMiningProgressData>(&event.data);
		if (!data) continue;

		minedBlockCount_ = data->minedBlockCount;
		totalBlockCount_ = data->totalBlockCount;
		percentText_ = MakePercentText(minedBlockCount_, totalBlockCount_);
		countText_ = MakeCommaText(minedBlockCount_) + " / " + MakeCommaText(totalBlockCount_) + " ブロック";
	}
}

void StarMiningProgress::Update(int32_t /*cameraID*/)
{}

void StarMiningProgress::Draw(int32_t rt_ID)
{
	// 星全体の数がまだ分からない
	if (totalBlockCount_ == 0) return;

	float y = kTopMargin;
	DrawCenteredString(rt_ID, "採掘率", subCharSize_, y, kSubColor, kSubOutlineWidth);
	y += static_cast<float>(subCharSize_) * kLineSpacing;
	DrawCenteredString(rt_ID, percentText_, percentCharSize_, y, kPercentColor, kPercentOutlineWidth);
	y += static_cast<float>(percentCharSize_) * kLineSpacing;
	DrawCenteredString(rt_ID, countText_, subCharSize_, y, kSubColor, kSubOutlineWidth);
}

void StarMiningProgress::DrawImGui()
{
	ImGui::Begin("StarMiningProgress");
	ImGui::Text("壊した数 : %llu", minedBlockCount_);
	ImGui::Text("星全体の数 : %llu", totalBlockCount_);
	ImGui::DragInt("文字の大きさ(採掘率)", &percentCharSize_, 1.0f, 8, 96);
	ImGui::DragInt("文字の大きさ(それ以外)", &subCharSize_, 1.0f, 8, 64);
	ImGui::End();
}

void StarMiningProgress::DrawCenteredString(int32_t rt_ID, const std::string& text, int32_t charSize, float y, const Vector4& color, float outlineWidth)
{
	const Vector2 textSize = Game::Asset::Font::MeasureJustTextureSize(text, charSize, Vector2{ 0.0f, 0.0f }, 0.0f);
	const float x = (static_cast<float>(Constexprs::kInitialWindowWidth) - textSize.x) * 0.5f;
	DrawOutlinedString(rt_ID, text, charSize, Vector2{ x, y }, color, outlineWidth);
}
