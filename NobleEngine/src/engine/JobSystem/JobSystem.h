#pragma once
#include <JobSystem/JobFuture.h>
#include <JobSystem/JobTask/JobTask.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

// プロファイラ用の記録1件
struct JobRecord
{
	// 仕事の名前
	std::string name;
	// 実行したスレッド(-1はメインスレッド)
	int32_t threadIndex = -1;
	// 開始時刻(マイクロ秒)
	int64_t startUs = 0;
	// 終了時刻(マイクロ秒)
	int64_t endUs = 0;
	// 結果(実行中はRunning)
	JobStatus status = JobStatus::Finished;
	// 入れ子の深さ(0は一番外。仕事の中で呼んだParallelForの分は1)
	uint8_t depth = 0;
};

// 仕事を作業スレッドに配るクラス
class JobSystem
{
public:
	JobSystem();
	~JobSystem();
	JobSystem(const JobSystem&) = delete;
	JobSystem& operator=(const JobSystem&) = delete;

	/// <summary>
	/// 仕事を投げる
	/// </summary>
	/// <param name="name">プロファイラに出す名前</param>
	/// <param name="func">仕事本体。引数にstd::stop_tokenを取ると取り消しを確かめられる</param>
	/// <returns>結果の引換券</returns>
	template<class Func>
	[[nodiscard]] auto Submit(std::string name, Func func);

	/// <summary>
	/// デカ重ループを作業スレッド全員で行う。
	/// </summary>
	/// <param name="name">プロファイラに出す名前</param>
	/// <param name="count">回数</param>
	/// <param name="body">1回分の処理。各回は独立していること</param>
	/// <returns>全部成功したらtrue</returns>
	bool ParallelFor(const std::string& name, int32_t count, const std::function<void(int32_t)>& body);

	// 終了処理。待ち列は取り消し、実行中は合図を出して終わるまで待つ
	void Shutdown();

	// フレームの区切りを記録
	void BeginFrame();

	// 作業スレッドの本数
	uint32_t GetWorkerCount() const { return static_cast<uint32_t>(workers_.size()); }
	// 待ち列の仕事の数
	size_t GetQueuedCount();
	// 実行中の仕事の数
	uint32_t GetRunningCount();
	// 起動からの時間(マイクロ秒)
	int64_t GetNowUs() const;

	/// <summary>
	/// プロファイラ用の記録をコピー。実行中の物は終了時刻を今にする
	/// </summary>
	/// <param name="sinceUs">この時刻より後に終わった物と実行中の物だけ</param>
	/// <param name="records">記録のコピー先</param>
	/// <param name="frameStartsUs">フレーム区切りのコピー先</param>
	void CopyRecords(int64_t sinceUs, std::vector<JobRecord>& records, std::vector<int64_t>& frameStartsUs);

private:
	// 記録の保存数
	static constexpr size_t kMaxRecords = 8192;
	// フレーム区切りの保存数
	static constexpr size_t kMaxFrames = 600;

	// ParallelForの共有データ
	struct ParallelForState
	{
		// 名前
		std::string name;
		// 回数
		int32_t count = 0;
		// 1回分の処理(呼んだ側が持っている)
		const std::function<void(int32_t)>* body = nullptr;
		// 次に取る番号
		std::atomic<int32_t> nextIndex = 0;
		// 終わった数
		std::atomic<int32_t> doneCount = 0;
		// 失敗があったか
		std::atomic<bool> hasFailed = false;
	};

	// 待ち列に入れる
	void Push(std::shared_ptr<JobTask> task, bool isFront);
	// 作業スレッドの中身
	void WorkerLoop(uint32_t workerIndex);
	// 仕事1個の実行
	void Run(JobTask& task);
	// ParallelForの番号を取っては処理
	void ProcessParallelFor(ParallelForState& state);
	// 例外を受け止めて実行。成功したらtrue
	bool RunGuarded(const std::string& name, const std::function<void()>& func);
	// 記録の開始(実行中として書く)。記録の番号を返す
	uint64_t BeginRecord(const std::string& name, int64_t startUs);
	// 記録の終了(終了時刻と結果を書く。実行中に上書きされていたら書き直す)
	void EndRecord(uint64_t recordId, const std::string& name, int64_t startUs, JobStatus status);


	// 作業スレッド
	std::vector<std::thread> workers_;
	// 作業スレッドごとの実行中の仕事
	std::vector<std::shared_ptr<JobTask>> runningTasks_;
	// 待ち列
	std::deque<std::shared_ptr<JobTask>> queue_;
	// 待ち列と実行中の仕事を守る鍵
	std::mutex mutex_;
	// 仕事が来たことを知らせる
	std::condition_variable condition_;
	// 終了処理中か
	bool isStopping_ = false;

	// 起動時刻
	std::chrono::steady_clock::time_point startTime_;
	// 記録を守る鍵
	std::mutex recordMutex_;
	// 記録と番号の組
	struct StoredRecord
	{
		JobRecord record;
		uint64_t id = 0;
	};
	// 記録(いっぱいになったら古い物から上書き)
	std::vector<StoredRecord> records_;
	// 次に使う記録の番号(番号をkMaxRecordsで割った余りが書く場所)
	uint64_t nextRecordId_ = 0;
	// フレーム区切り
	std::deque<int64_t> frameStartsUs_;
};


template<class Func>
auto JobSystem::Submit(std::string name, Func func)
{
	// 取り消しの印を受け取らない関数も受け取る形にそろえる
	auto body = [f = std::move(func)]([[maybe_unused]] std::stop_token stopToken) mutable
		{
			if constexpr (std::is_invocable_v<Func&, std::stop_token>)
			{
				return f(stopToken);
			}
			else
			{
				return f();
			}
		};
	using Result = std::invoke_result_t<decltype(body)&, std::stop_token>;

	auto task = std::make_shared<JobTaskOf<Result>>(std::move(name), std::move(body));
	Push(task, false);
	return JobFuture<Result>(std::move(task));
}
