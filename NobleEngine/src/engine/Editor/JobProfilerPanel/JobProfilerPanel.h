#pragma once
#include <Editor/IEditorPanel/IEditorPanel.h>
#include <JobSystem/JobSystem.h>
#include <cstdint>
#include <vector>

/// <summary>
/// Jobシステムのプロファイラ窓
/// </summary>
class JobProfilerPanel : public IEditorPanel
{
public:
	JobProfilerPanel(JobSystem* jobSystem);
	void DrawImGui() override;

private:
	// スレッドごとの帯
	void DrawTimeline();
	// 名前ごとの集計
	void DrawSummary();

	// Jobシステム参照
	JobSystem* jobSystem_ = nullptr;
	// 表示中の記録
	std::vector<JobRecord> records_;
	// 表示中のフレーム区切り
	std::vector<int64_t> frameStartsUs_;
	// 表示範囲の右端(マイクロ秒)
	int64_t viewEndUs_ = 0;
	// 一時停止中か
	bool isPaused_ = false;
};
