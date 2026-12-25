#include "StarMiningProgress.h"
#include <System/EventBus/EventBus.h>
#include <GameObjects/Map/Terrain/Terrain.h>
#include <any>
#include <format>

namespace
{
	constexpr float kLineSpacing = 1.2f;

	const Vector4 kPercentColor = { 1.0f, 0.85f, 0.35f, 1.0f };
	const Vector4 kSubColor = { 0.0f, 0.0f, 0.0f, 1.0f };

	// 採掘率の文字を作る
	std::string MakePercentText(uint64_t mined, uint64_t total, int32_t decimalPlaces, uint64_t unitsPerPercent)
	{
		uint64_t units = 0;
		double totalD = static_cast<double>(total);
		double minedD = static_cast<double>(mined);

		if (mined < total)
		{
			double ratio = minedD / totalD;
			units = static_cast<uint64_t>(ratio * static_cast<double>(unitsPerPercent * 100));
		}
		else
		{
			units = unitsPerPercent * 100;
		}
		
		return std::format("{}.{:0{}}%", units / static_cast<uint64_t>(unitsPerPercent), units % static_cast<uint64_t>(unitsPerPercent), decimalPlaces);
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
{
	// powくんを使わない
	decimalScale = 1;
	for (int32_t i = 0; i < decimalPlaces; ++i)
	{
		decimalScale *= 10;
	}

	BuildLayout();
}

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
		percentText_ = MakePercentText(minedBlockCount_, totalBlockCount_, decimalPlaces, decimalScale);
		countText_ = MakeCommaText(minedBlockCount_) + " / " + MakeCommaText(totalBlockCount_) + " ブロック";
	}
}

void StarMiningProgress::Update(int32_t /*cameraID*/)
{}

void StarMiningProgress::Draw(int32_t rt_ID)
{
	// 星全体の数がまだ分からない
	if (totalBlockCount_ == 0) return;

	const Vector2 percentCharSize = GetLength(Length::PercentCharSize);
	const Vector2 percentOutlineWidth = GetLength(Length::PercentOutlineWidth);
	const Vector2 subCharSize = GetLength(Length::SubCharSize);
	const Vector2 subOutlineWidth = GetLength(Length::SubOutlineWidth);

	float y = GetLength(Length::TopMargin).y;
	DrawCenteredString(rt_ID, "採掘率", subCharSize, y, kSubColor, subOutlineWidth);
	y += subCharSize.y * kLineSpacing;
	DrawCenteredString(rt_ID, percentText_, percentCharSize, y, kPercentColor, percentOutlineWidth);
	y += percentCharSize.y * kLineSpacing;
	DrawCenteredString(rt_ID, countText_, subCharSize, y, kSubColor, subOutlineWidth);
}


void StarMiningProgress::DrawImGui()
{
	ImGui::Begin("StarMiningProgress");
	ImGui::Text("壊した数 : %llu", minedBlockCount_);
	ImGui::Text("星全体の数 : %llu", totalBlockCount_);
	if (ImGui::Button("UIデータを読み直す"))
	{
		BuildLayout();
	}
	ImGui::End();
}

void StarMiningProgress::BuildLayout()
{
	lengths_ = UIUtility::GetLengths<Length>(UIElementType::StarMiningProgress);
}

void StarMiningProgress::DrawCenteredString(int32_t rt_ID, const std::string& text, const Vector2& charSize, float y, const Vector4& color, const Vector2& outlineWidth)
{
	const float x = (1.0f - UIUtility::MeasureString(text, charSize).x) * 0.5f;
	DrawOutlinedString(rt_ID, text, charSize, Vector2{ x, y }, color, outlineWidth);
}
