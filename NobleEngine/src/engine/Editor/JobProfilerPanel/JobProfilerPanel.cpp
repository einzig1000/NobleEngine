#include "JobProfilerPanel.h"
#include <ImGuiManager/ImGuiManager.h>
#include <algorithm>
#include <functional>
#include <cmath>
#include <format>
#include <string>
#include <unordered_map>

namespace
{
	// 表示範囲の最大(ミリ秒)
	constexpr float kMaxRangeMs = 60000.0f;
	// 表示範囲の長さ(ミリ秒)
	constexpr float kRangeMs = 5000.0f;
	// 1行の高さ
	constexpr float kRowHeight = 20.0f;
	// スレッド名の幅
	constexpr float kLabelWidth = 64.0f;
	// 目盛りの文字の高さ
	constexpr float kRulerHeight = 16.0f;
	// 目盛りの間隔
	constexpr float kRulerIntervalMs = 500.0f;
	// 入れ子の帯の高さ
	constexpr float kNestedBarHeight = 4.0f;

	// 名前ごとの色
	ImU32 GetNameColor(const std::string& name, float brightness = 0.85f)
	{
		const size_t hash = std::hash<std::string>{}(name);
		const float hue = static_cast<float>(hash % 360) / 360.0f;
		return ImColor::HSV(hue, 0.55f, brightness);
	}

	// 状態の表示名
	const char* GetStatusText(JobStatus status)
	{
		switch (status)
		{
		case JobStatus::Finished: return "完了";
		case JobStatus::Cancelled: return "取り消し";
		case JobStatus::Failed: return "失敗";
		default: return "実行中";
		}
	}
}

JobProfilerPanel::JobProfilerPanel(JobSystem* jobSystem)
	: jobSystem_(jobSystem)
{}

void JobProfilerPanel::DrawImGui()
{
	ImGui::Begin("Job Profiler");

	ImGui::Text("作業スレッド %u本  待ち %zu個  実行中 %u個", jobSystem_->GetWorkerCount(), jobSystem_->GetQueuedCount(), jobSystem_->GetRunningCount());
	ImGui::SameLine();
	ImGui::Checkbox("一時停止", &isPaused_);
	
	// 一時停止中は記録を取り直さない
	if (!isPaused_)
	{
		const int64_t nowUs = jobSystem_->GetNowUs();
		jobSystem_->CopyRecords(nowUs - static_cast<int64_t>(kMaxRangeMs * 1000.0f), records_, frameStartsUs_);
		viewEndUs_ = frameStartsUs_.empty() ? nowUs : frameStartsUs_.back();
	}

	DrawTimeline();
	DrawSummary();

	ImGui::End();
}

void JobProfilerPanel::DrawTimeline()
{
	const int64_t rangeUs = static_cast<int64_t>(kRangeMs * 1000.0f);
	const int64_t viewStartUs = viewEndUs_ - rangeUs;
	const uint32_t rowCount = jobSystem_->GetWorkerCount() + 1;

	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const float width = std::max(ImGui::GetContentRegionAvail().x, kLabelWidth + 100.0f);
	// 帯の上端(上に目盛りの文字を置く)
	const float rowsTop = origin.y + kRulerHeight;
	const float height = kRowHeight * static_cast<float>(rowCount);
	const float barLeft = origin.x + kLabelWidth;
	const float barWidth = width - kLabelWidth;

	// 時刻をx座標に変換
	auto ToX = [&](int64_t us)
		{
			const float t = static_cast<float>(us - viewStartUs) / static_cast<float>(rangeUs);
			return barLeft + std::clamp(t, 0.0f, 1.0f) * barWidth;
		};

	// 背景とスレッド名
	drawList->AddRectFilled(ImVec2(barLeft, rowsTop), ImVec2(barLeft + barWidth, rowsTop + height), IM_COL32(30, 30, 30, 255));
	for (uint32_t row = 0; row < rowCount; ++row)
	{
		const float y = rowsTop + kRowHeight * static_cast<float>(row);
		const std::string label = row == 0 ? "メイン" : "作業" + std::to_string(row - 1);
		drawList->AddText(ImVec2(origin.x, y + 2.0f), IM_COL32(220, 220, 220, 255), label.c_str());
	}

	// 秒の目盛り
	const int64_t tickUs = static_cast<int64_t>(kRulerIntervalMs * 1000.0f);
	for (int64_t tickTimeUs = std::max<int64_t>(0, (viewStartUs / tickUs + 1) * tickUs); tickTimeUs <= viewEndUs_; tickTimeUs += tickUs)
	{
		const float x = std::floor(ToX(tickTimeUs));
		drawList->AddLine(ImVec2(x, origin.y), ImVec2(x, rowsTop + height), IM_COL32(220, 220, 220, 255));
		const std::string text = std::format("{:.{}f}s", static_cast<double>(tickTimeUs) / 1000000.0, 3);
		drawList->AddText(ImVec2(x + 2.0f, origin.y), IM_COL32(220, 220, 220, 255), text.c_str());
	}

	// 仕事の帯(0回目は外側の仕事、1回目は入れ子の仕事、2回目は外側の仕事の名前)
	const ImVec2 mouse = ImGui::GetMousePos();
	const JobRecord* hovered = nullptr;
	for (int32_t pass = 0; pass < 3; ++pass)
	{
		for (const JobRecord& record : records_)
		{
			const bool isNested = record.depth > 0;
			if (isNested != (pass == 1)) continue;
			if (record.endUs < viewStartUs || record.startUs > viewEndUs_) continue;

			const float rowTop = rowsTop + kRowHeight * static_cast<float>(record.threadIndex + 1);
			const float bottom = rowTop + kRowHeight - 2.0f;
			// 入れ子の仕事は下の端に細く描く
			const float top = isNested ? bottom - kNestedBarHeight : rowTop + 2.0f;
			const ImVec2 min(ToX(record.startUs), top);
			// 短い仕事も1pxは見えるように
			const ImVec2 max(std::max(ToX(record.endUs), min.x + 1.0f), bottom);

			// 名前は帯を全部描いた後に書く(入れ子の帯に隠れないように)
			if (pass == 2)
			{
				if (max.x - min.x > ImGui::CalcTextSize(record.name.c_str()).x + 4.0f)
				{
					drawList->AddText(ImVec2(min.x + 2.0f, min.y), IM_COL32(0, 0, 0, 255), record.name.c_str());
				}
				continue;
			}

			// 入れ子の仕事は暗めの色にして外側と見分ける
			const ImU32 color = record.status == JobStatus::Failed ? IM_COL32(220, 50, 50, 255) : GetNameColor(record.name, isNested ? 0.55f : 0.85f);
			drawList->AddRectFilled(min, max, color);

			// 実行中は白い枠で囲む(入れ子の仕事は外側が実行中の間しか実行中にならないので、外側だけ囲めば足りる)
			if (!isNested && record.status == JobStatus::Running) drawList->AddRect(min, max, IM_COL32(255, 255, 255, 255));

			if (mouse.x >= min.x && mouse.x <= max.x && mouse.y >= min.y && mouse.y <= max.y) hovered = &record;
		}
	}

	// 目盛りと帯の分の場所を空ける
	ImGui::Dummy(ImVec2(width, kRulerHeight + height));

	// マウスを乗せた仕事の詳細
	if (hovered && ImGui::IsItemHovered())
	{
		ImGui::BeginTooltip();
		ImGui::TextUnformatted(hovered->name.c_str());
		ImGui::Text("%.3f ms  %s", static_cast<double>(hovered->endUs - hovered->startUs) / 1000.0, GetStatusText(hovered->status));
		if (hovered->depth > 0) ImGui::TextUnformatted("外側の仕事の中で呼んだParallelForを、このスレッドが手伝った分");
		ImGui::EndTooltip();
	}
}

void JobProfilerPanel::DrawSummary()
{
	const int64_t viewStartUs = viewEndUs_ - static_cast<int64_t>(kRangeMs * 1000.0f);

	// 名前ごとの回数と合計時間
	struct Summary
	{
		std::string name;
		uint32_t count = 0;
		int64_t totalUs = 0;
	};
	std::unordered_map<std::string, Summary> summaryByName;
	int64_t allTotalUs = 0;
	for (const JobRecord& record : records_)
	{
		if (record.endUs < viewStartUs || record.startUs > viewEndUs_) continue;

		Summary& summary = summaryByName[record.name];
		summary.name = record.name;
		summary.count++;
		summary.totalUs += record.endUs - record.startUs;
		allTotalUs += record.endUs - record.startUs;
	}

	// 合計時間の長い順
	std::vector<Summary> rows;
	rows.reserve(summaryByName.size());
	for (auto& [name, summary] : summaryByName) rows.push_back(summary);
	std::sort(rows.begin(), rows.end(), [](const Summary& a, const Summary& b) { return a.totalUs > b.totalUs; });

	if (ImGui::BeginTable("JobSummary", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg))
	{
		ImGui::TableSetupColumn("名前");
		ImGui::TableSetupColumn("回数");
		ImGui::TableSetupColumn("合計(ms)");
		ImGui::TableSetupColumn("平均(ms)");
		ImGui::TableSetupColumn("割合");
		ImGui::TableHeadersRow();

		for (const Summary& row : rows)
		{
			const double totalMs = static_cast<double>(row.totalUs) / 1000.0;
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(row.name.c_str());
			ImGui::TableNextColumn();
			ImGui::Text("%u", row.count);
			ImGui::TableNextColumn();
			ImGui::Text("%.2f", totalMs);
			ImGui::TableNextColumn();
			ImGui::Text("%.3f", totalMs / static_cast<double>(row.count));
			ImGui::TableNextColumn();
			ImGui::Text("%.1f%%", allTotalUs > 0 ? 100.0 * static_cast<double>(row.totalUs) / static_cast<double>(allTotalUs) : 0.0);
		}
		ImGui::EndTable();
	}
}
