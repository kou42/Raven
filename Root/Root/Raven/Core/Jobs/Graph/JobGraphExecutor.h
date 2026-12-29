#pragma once

#include "Raven/Core/Jobs/Graph/CompiledJobGraph.h"
#include "Raven/Core/Jobs/Graph/JobGraphProfile.h"
#include "Raven/Core/Jobs/JobResult.h"

#include <memory>

namespace Raven
{

class JobSystem;
class JobGraphExecution;

struct JobGraphRunSummary
{
    std::size_t m_Completed = 0;
    std::size_t m_Failed = 0;
    std::size_t m_Skipped = 0;
};

struct JobGraphRunOptions
{
    // 有効時だけ頂点ごとの時刻を記録する。記録領域は受付前に確保する。
    bool m_IsProfileEnabled = false;
};

// 破棄は待機・取消を行わない。完了後はPoolの破棄後も結果を取得できる。
class JobGraphRunHandle
{
public:
    JobGraphRunHandle() = default;

    bool Valid() const noexcept;
    bool IsReady() const noexcept;
    JobResult<void> Wait() const;
    JobResult<JobGraphRunSummary> GetSummary() const;
    // 外部スレッドで完了を待ち、失敗した頂点のうち最小IDの例外を再送出する。
    JobResult<void> RethrowIfFailed() const;
    // 完了したrunの記録を複製する。記録を有効にしていない場合はProfileNotCollectedを返す。
    JobResult<JobGraphProfile> GetProfile() const;

private:
    friend class JobGraphExecutor;
    explicit JobGraphRunHandle(std::shared_ptr<JobGraphExecution> execution);

    std::shared_ptr<JobGraphExecution> m_Execution;
};

class JobGraphExecutor
{
public:
    explicit JobGraphExecutor(JobSystem& jobs);

    // Poolを借用する。Graphは一回限りで、Jobの借用先は実行完了まで呼び出し側が保持する。
    JobResult<JobGraphRunHandle> Execute(CompiledJobGraph&& graph, JobGraphRunOptions options = {});
    // Graphを消費せずに実行し、完了後に同じGraphを再び実行できる。実行中の再実行はAlreadyRunningで拒否する。
    // 処理とcaptureはrunの後も残るため、借用先はGraphを破棄するか差し替えるまで有効に保つ。
    // 実行中にGraphを破棄しても、受付済みのrunは最後まで実行する。
    JobResult<JobGraphRunHandle> Execute(CompiledJobGraph& graph, JobGraphRunOptions options = {});

private:
    JobResult<JobGraphRunHandle> Start(CompiledJobGraph& graph, JobGraphRunOptions options, bool isReusable);

    JobSystem& m_Jobs;
};

} // namespace Raven
