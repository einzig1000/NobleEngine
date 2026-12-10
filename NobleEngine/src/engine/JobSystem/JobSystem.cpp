#include "JobSystem.h"
#include <Utilities/Logger/Logger.h>
#include <Windows.h>
#include <algorithm>
#include <exception>

namespace
{
	// 今のスレッドの番号(-1はメインスレッド)
	thread_local int32_t tWorkerIndex = -1;
	// 今のスレッドで実行中の記録の数(入れ子の深さ)
	thread_local uint8_t tRecordDepth = 0;

	// 巻き戻し前に呼ばれる
	int OnJobException(EXCEPTION_POINTERS* info)
	{
#ifdef _DEBUG
		// C++のthrowの例外コード
		constexpr DWORD kCppExceptionCode = 0xE06D7363;

		// throwした場所で止める
		if (info->ExceptionRecord->ExceptionCode == kCppExceptionCode && IsDebuggerPresent())
		{
			__debugbreak();
		}
#else
		(void)info;
#endif
		return EXCEPTION_CONTINUE_SEARCH;
	}

	// __tryはデストラクタを持つ変数と同じ関数に書けないので分ける
	void CallWithExceptionFilter(const std::function<void()>& func)
	{
		__try
		{
			func();
		}
		__except (OnJobException(GetExceptionInformation()))
		{
		}
	}
}

JobSystem::JobSystem()
	: startTime_(std::chrono::steady_clock::now())
{
	// コア数を取得
	const uint32_t threadCount = std::thread::hardware_concurrency();
	// 作業スレッドの数(メインスレッドの分を残す)
	const uint32_t workerCount = std::max(2u, threadCount) - 1u;

	records_.resize(kMaxRecords);
	runningTasks_.resize(workerCount);
	for (uint32_t i = 0; i < workerCount; ++i)
	{
		workers_.emplace_back(&JobSystem::WorkerLoop, this, i);
	}
}

JobSystem::~JobSystem()
{
	Shutdown();
}

bool JobSystem::ParallelFor(const std::string& name, int32_t count, const std::function<void(int32_t)>& body)
{
	if (count <= 0) return true;

	auto state = std::make_shared<ParallelForState>();
	state->name = name;
	state->count = count;
	state->body = &body;

	// 手伝いは列の先頭に入れる(呼んだ側が待っているため)
	const uint32_t helperCount = std::min(GetWorkerCount(), static_cast<uint32_t>(count - 1));
	for (uint32_t i = 0; i < helperCount; ++i)
	{
		auto helper = std::make_shared<JobTaskOf<void>>(name, [this, state](std::stop_token) { ProcessParallelFor(*state); }, false);
		Push(std::move(helper), true);
	}

	// 自分も手伝う
	ProcessParallelFor(*state);

	// 全部終わるまで待つ
	for (int32_t done = state->doneCount.load(); done < count; done = state->doneCount.load())
	{
		state->doneCount.wait(done);
	}
	return !state->hasFailed.load();
}

void JobSystem::Shutdown()
{
	std::deque<std::shared_ptr<JobTask>> discarded;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (isStopping_) return;
		isStopping_ = true;
		discarded.swap(queue_);

		// 実行中の仕事に合図
		for (std::shared_ptr<JobTask>& task : runningTasks_)
		{
			if (task) task->Cancel();
		}
	}

	// 待ち列の仕事は実行せずに取り消し
	for (std::shared_ptr<JobTask>& task : discarded)
	{
		task->Cancel();
	}

	// 寝ているスレッドを起こして終わるまで待つ
	condition_.notify_all();
	for (std::thread& worker : workers_)
	{
		worker.join();
	}
}

void JobSystem::BeginFrame()
{
	std::lock_guard<std::mutex> lock(recordMutex_);
	frameStartsUs_.push_back(GetNowUs());
	if (frameStartsUs_.size() > kMaxFrames) frameStartsUs_.pop_front();
}

size_t JobSystem::GetQueuedCount()
{
	std::lock_guard<std::mutex> lock(mutex_);
	return queue_.size();
}

uint32_t JobSystem::GetRunningCount()
{
	std::lock_guard<std::mutex> lock(mutex_);
	uint32_t count = 0;
	for (const std::shared_ptr<JobTask>& task : runningTasks_)
	{
		if (task) count++;
	}
	return count;
}

int64_t JobSystem::GetNowUs() const
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - startTime_).count();
}

void JobSystem::CopyRecords(int64_t sinceUs, std::vector<JobRecord>& records, std::vector<int64_t>& frameStartsUs)
{
	records.clear();
	frameStartsUs.clear();
	const int64_t nowUs = GetNowUs();

	std::lock_guard<std::mutex> lock(recordMutex_);
	const size_t recordCount = static_cast<size_t>(std::min<uint64_t>(nextRecordId_, kMaxRecords));
	for (size_t i = 0; i < recordCount; ++i)
	{
		const JobRecord& record = records_[i].record;
		// 実行中の物は今まで伸ばす
		const int64_t endUs = record.status == JobStatus::Running ? nowUs : record.endUs;
		if (endUs < sinceUs) continue;

		records.push_back(record);
		records.back().endUs = endUs;
	}
	for (int64_t frameUs : frameStartsUs_)
	{
		if (frameUs >= sinceUs) frameStartsUs.push_back(frameUs);
	}
}

void JobSystem::Run(JobTask& task)
{
	// 記録する仕事は始めた時点で実行中として書く
	const int64_t startUs = GetNowUs();
	const uint64_t recordId = task.IsRecorded() ? BeginRecord(task.GetName(), startUs) : 0;

	const bool isSucceeded = RunGuarded(task.GetName(), [&task]() { task.Execute(); });

	// 結果の状態を決める
	JobStatus result = JobStatus::Finished;
	if (!isSucceeded) result = JobStatus::Failed;
	else if (task.IsStopRequested()) result = JobStatus::Cancelled;

	if (task.IsRecorded()) EndRecord(recordId, task.GetName(), startUs, result);
	task.Finish(result);
}

void JobSystem::ProcessParallelFor(ParallelForState& state)
{
	int64_t startUs = -1;
	uint64_t recordId = 0;
	bool hasFailed = false;
	for (int32_t i = state.nextIndex++; i < state.count; i = state.nextIndex++)
	{
		// 1個目を取れた時に実行中として書く
		if (startUs < 0)
		{
			startUs = GetNowUs();
			recordId = BeginRecord(state.name, startUs);
		}

		if (!RunGuarded(state.name, [&state, i]() { (*state.body)(i); }))
		{
			hasFailed = true;
			state.hasFailed = true;
		}

		// 最後の1個なら待っている側を起こす
		if (++state.doneCount == state.count) state.doneCount.notify_all();
	}

	// 1個でも処理したスレッドだけ記録
	if (startUs >= 0) EndRecord(recordId, state.name, startUs, hasFailed ? JobStatus::Failed : JobStatus::Finished);
}

uint64_t JobSystem::BeginRecord(const std::string& name, int64_t startUs)
{
	std::lock_guard<std::mutex> lock(recordMutex_);
	const uint64_t recordId = nextRecordId_++;
	StoredRecord& stored = records_[recordId % kMaxRecords];
	stored.id = recordId;
	stored.record.name = name;
	stored.record.threadIndex = tWorkerIndex;
	stored.record.startUs = startUs;
	stored.record.endUs = startUs;
	stored.record.status = JobStatus::Running;
	stored.record.depth = tRecordDepth++;
	return recordId;
}

void JobSystem::EndRecord(uint64_t recordId, const std::string& name, int64_t startUs, JobStatus status)
{
	const int64_t endUs = GetNowUs();
	std::lock_guard<std::mutex> lock(recordMutex_);
	--tRecordDepth;

	// 上書きされていなければ、その記録を終わらせる
	StoredRecord& stored = records_[recordId % kMaxRecords];
	if (stored.id == recordId)
	{
		stored.record.endUs = endUs;
		stored.record.status = status;
		return;
	}

	// 実行中に古い物として上書きされていたら、新しく書き直す
	const uint64_t newId = nextRecordId_++;
	StoredRecord& added = records_[newId % kMaxRecords];
	added.id = newId;
	added.record = JobRecord{ name, tWorkerIndex, startUs, endUs, status, tRecordDepth };
}

void JobSystem::Push(std::shared_ptr<JobTask> task, bool isFront)
{
	std::unique_lock<std::mutex> lock(mutex_);

	// 終了処理の後は受け付けない
	if (isStopping_)
	{
		lock.unlock();
		task->Cancel();
		return;
	}

	if (isFront) queue_.push_front(std::move(task));
	else queue_.push_back(std::move(task));

	lock.unlock();
	condition_.notify_one();
}

void JobSystem::WorkerLoop(uint32_t workerIndex)
{
	tWorkerIndex = static_cast<int32_t>(workerIndex);

	// デバッガのスレッド一覧に出る名前
	const std::wstring threadName = L"Job " + std::to_wstring(workerIndex);
	SetThreadDescription(GetCurrentThread(), threadName.c_str());

	for (;;)
	{
		std::shared_ptr<JobTask> task;
		{
			std::unique_lock<std::mutex> lock(mutex_);
			// 仕事が来るか終了の合図まで寝る
			condition_.wait(lock, [this]() { return isStopping_ || !queue_.empty(); });
			if (queue_.empty()) return;

			task = std::move(queue_.front());
			queue_.pop_front();

			// 取り消し済みなら飛ばす
			if (!task->TryStart()) continue;
			runningTasks_[workerIndex] = task;
		}

		Run(*task);

		std::lock_guard<std::mutex> lock(mutex_);
		runningTasks_[workerIndex].reset();
	}
}

bool JobSystem::RunGuarded(const std::string& name, const std::function<void()>& func)
{
	try
	{
		CallWithExceptionFilter(func);
		return true;
	}
	catch (const std::exception& exception)
	{
		Logger::Error("仕事 %s で例外が発生しました。%s", name, exception.what());
	}
	catch (...)
	{
		Logger::Error("仕事 %s で例外が発生しました。", name);
	}
	return false;
}
