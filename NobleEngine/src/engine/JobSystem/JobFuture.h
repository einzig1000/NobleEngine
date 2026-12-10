#pragma once
#include <JobSystem/JobTask/JobTask.h>
#include <cassert>
#include <memory>

// 仕事の結果の引換券。捨てると取り消して終わるまで待つ
template<class T>
class JobFuture
{
public:
	JobFuture() = default;
	explicit JobFuture(std::shared_ptr<JobTaskOf<T>> task) : task_(std::move(task)) {}
	~JobFuture() { Release(); }

	// コピー禁止・ムーブ可
	JobFuture(const JobFuture&) = delete;
	JobFuture& operator=(const JobFuture&) = delete;
	JobFuture(JobFuture&& other) noexcept : task_(std::move(other.task_)) {}
	JobFuture& operator=(JobFuture&& other) noexcept
	{
		if (this != &other)
		{
			// 前の仕事は取り消し
			Release();
			task_ = std::move(other.task_);
		}
		return *this;
	}

	// 仕事を持っているか
	bool IsValid() const { return task_ != nullptr; }
	// 終わったか(完了・取り消し・失敗)
	bool IsReady() const { return task_ && task_->IsDone(); }
	// 状態取得
	JobStatus GetStatus() const { assert(task_); return task_->GetStatus(); }

	// 取り消し
	void Cancel() { if (task_) task_->Cancel(); }
	// 終わるまで待つ
	void Wait() const { if (task_) task_->Wait(); }

	// 結果の受け取り。終わっていなければ待つ。完了の時だけ呼ぶ
	// 受け取った後は空になる
	T Get()
	{
		assert(task_);
		task_->Wait();
		assert(task_->GetStatus() == JobStatus::Finished);
		std::shared_ptr<JobTaskOf<T>> task = std::move(task_);
		return task->TakeResult();
	}

private:
	// 取り消して終わるまで待つ
	void Release()
	{
		if (!task_) return;
		task_->Cancel();
		task_->Wait();
		task_.reset();
	}

	std::shared_ptr<JobTaskOf<T>> task_;
};
