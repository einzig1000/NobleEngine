#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <type_traits>

// 仕事の状態
enum class JobStatus : uint8_t
{
	// 待ち列の中
	Waiting,
	// 実行中
	Running,
	// 完了
	Finished,
	// 取り消し
	Cancelled,
	// 失敗(例外)
	Failed,
};

// 仕事1個分の共有データ(Futureと作業スレッドの両方が持つ)
class JobTask
{
public:
	JobTask(std::string name, bool isRecorded);
	virtual ~JobTask() = default;
	JobTask(const JobTask&) = delete;
	JobTask& operator=(const JobTask&) = delete;

	virtual void Execute() = 0;

	// 取り消し。始まる前なら実行しない、実行中なら合図だけ出す
	void Cancel();

	// 終わるまで待つ
	void Wait() const;

	// 終わったか(完了・取り消し・失敗)
	bool IsDone() const;

	// 状態取得
	JobStatus GetStatus() const { return status_.load(std::memory_order_acquire); }

	// 名前取得
	const std::string& GetName() const { return name_; }

	// プロファイラに記録するか
	bool IsRecorded() const { return isRecorded_; }

protected:
	// 取り消しの合図を受け取るトークンを取得
	std::stop_token GetStopToken() const { return stopSource_.get_token(); }

private:
	friend class JobSystem;

	// 待ち→実行中。取り消し済みならfalse
	bool TryStart();
	// 実行中→結果の状態
	void Finish(JobStatus result);
	// 取り消しの合図が出ているか
	bool IsStopRequested() const { return stopSource_.stop_requested(); }

	// 名前
	std::string name_;
	// プロファイラに記録するか
	bool isRecorded_ = true;
	// 状態
	std::atomic<JobStatus> status_ = JobStatus::Waiting;
	// 取り消しの合図
	std::stop_source stopSource_;
};

// 結果つきの仕事
template<class T>
class JobTaskOf : public JobTask
{
public:
	JobTaskOf(std::string name, std::function<T(std::stop_token)> body, bool isRecorded = true)
		: JobTask(std::move(name), isRecorded), body_(std::move(body))
	{}

	void Execute() override
	{
		if constexpr (std::is_void_v<T>)
		{
			body_(GetStopToken());
		}
		else
		{
			result_.emplace(body_(GetStopToken()));
		}
	}

	// 結果の取り出し(1回だけ)
	T TakeResult()
	{
		if constexpr (!std::is_void_v<T>)
		{
			return std::move(*result_);
		}
	}

private:
	// voidの時は結果を持たないのでダミーの型
	using ResultType = std::conditional_t<std::is_void_v<T>, char, T>;

	// 仕事本体
	std::function<T(std::stop_token)> body_;
	// 結果
	std::optional<ResultType> result_;
};
