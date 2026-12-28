#pragma once

#include "Raven/Core/Jobs/Graph/CompiledJobGraph.h"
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
    JobResult<JobGraphRunHandle> Execute(CompiledJobGraph&& graph);

private:
    JobSystem& m_Jobs;
};

} // namespace Raven
