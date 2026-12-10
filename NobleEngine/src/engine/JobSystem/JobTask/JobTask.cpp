#include "JobTask.h"

JobTask::JobTask(std::string name, bool isRecorded)
	: name_(std::move(name)), isRecorded_(isRecorded)
{}

// 取り消し。始まる前なら実行しない、実行中なら合図だけ出す
void JobTask::Cancel()
{
	stopSource_.request_stop();

	// 始まる前なら飛ばしてもらう
	JobStatus expected = JobStatus::Waiting;
	if (status_.compare_exchange_strong(expected, JobStatus::Cancelled, std::memory_order_acq_rel))
	{
		status_.notify_all();
	}
}

// 終わるまで待つ
void JobTask::Wait() const
{
	for (JobStatus status = GetStatus(); status == JobStatus::Waiting || status == JobStatus::Running; status = GetStatus())
	{
		// 状態が変わるまで寝る
		status_.wait(status, std::memory_order_acquire);
	}
}

// 終わったか(完了・取り消し・失敗)
bool JobTask::IsDone() const
{
	const JobStatus status = GetStatus();
	return status != JobStatus::Waiting && status != JobStatus::Running;
}

// 待ち→実行中。取り消し済みならfalse
bool JobTask::TryStart()
{
	JobStatus expected = JobStatus::Waiting;
	return status_.compare_exchange_strong(expected, JobStatus::Running, std::memory_order_acq_rel);
}

// 実行中→結果の状態
void JobTask::Finish(JobStatus result)
{
	status_.store(result, std::memory_order_release);
	status_.notify_all();
}