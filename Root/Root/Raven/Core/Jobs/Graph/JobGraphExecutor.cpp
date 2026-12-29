#include "Raven/Core/Jobs/Graph/JobGraphExecutor.h"

#include "Raven/Core/Jobs/Graph/JobGraphExecution.h"
#include "Raven/Core/Jobs/JobSystem.h"

#include <new>
#include <stdexcept>
#include <utility>

namespace Raven
{

#ifdef RAVEN_JOB_GRAPH_TESTS
namespace tests
{
void BeforeExecutionAllocation();
}
#endif

JobGraphExecutor::JobGraphExecutor(JobSystem& jobs)
    : m_Jobs(jobs)
{
}

JobResult<JobGraphRunHandle> JobGraphExecutor::Execute(CompiledJobGraph&& graph, JobGraphRunOptions options)
{
    return Start(graph, options, false);
}

JobResult<JobGraphRunHandle> JobGraphExecutor::Execute(CompiledJobGraph& graph, JobGraphRunOptions options)
{
    return Start(graph, options, true);
}

JobResult<JobGraphRunHandle> JobGraphExecutor::Start(CompiledJobGraph& graph, JobGraphRunOptions options,
    bool isReusable)
{
    if (graph.m_Topology == nullptr)
    {
        return JobError{ JobErrorCode::InvalidGraph };
    }
    const auto started = options.m_IsProfileEnabled ? std::chrono::steady_clock::now()
        : std::chrono::steady_clock::time_point{};
    if (graph.m_Binding->TryAcquire() == false)
    {
        return JobError{ JobErrorCode::AlreadyRunning };
    }
    JobErrorCode error = JobErrorCode::ResourceFailure;
    try
    {
#ifdef RAVEN_JOB_GRAPH_TESTS
        tests::BeforeExecutionAllocation();
#endif
        // 一回限りの実行では所有権をrunへ移し、完了時にcaptureを破棄できるようにする。
        auto topology = isReusable ? graph.m_Topology : std::move(graph.m_Topology);
        auto binding = isReusable ? graph.m_Binding : std::move(graph.m_Binding);
        auto execution = std::make_shared<JobGraphExecution>(
            m_Jobs, std::move(topology), std::move(binding), options, started);
        if (m_Jobs.AdmitGraph(execution) == true)
        {
            return JobGraphRunHandle(std::move(execution));
        }
        error = JobErrorCode::RejectedStopping;
    }
    catch (const std::bad_alloc&)
    {
    }
    catch (const std::length_error&)
    {
    }
    catch (...)
    {
        if (graph.m_Binding != nullptr)
        {
            graph.m_Binding->Release();
        }
        throw;
    }
    // 受付前の失敗では使用権を返し、同じGraphを再試行できる状態に戻す。
    if (graph.m_Binding != nullptr)
    {
        graph.m_Binding->Release();
    }
    return JobError{ error };
}

JobGraphRunHandle::JobGraphRunHandle(std::shared_ptr<JobGraphExecution> execution)
    : m_Execution(std::move(execution))
{
}

bool JobGraphRunHandle::Valid() const noexcept
{
    return m_Execution != nullptr;
}

bool JobGraphRunHandle::IsReady() const noexcept
{
    return Valid() && m_Execution->m_IsReady.load(std::memory_order_acquire);
}

JobResult<void> JobGraphRunHandle::Wait() const
{
    if (Valid() == false)
    {
        return JobError{ JobErrorCode::InvalidHandle };
    }
    if (JobSystem::IsCurrentWorkerOf(m_Execution->m_PoolId))
    {
        return JobError{ JobErrorCode::InvalidWorkerContext };
    }
    m_Execution->m_IsReady.wait(false, std::memory_order_acquire);
    return {};
}

JobResult<JobGraphRunSummary> JobGraphRunHandle::GetSummary() const
{
    if (Valid() == false)
    {
        return JobError{ JobErrorCode::InvalidHandle };
    }
    if (IsReady() == false)
    {
        return JobError{ JobErrorCode::NotReady };
    }
    return m_Execution->m_Summary;
}

JobResult<void> JobGraphRunHandle::RethrowIfFailed() const
{
    const auto result = Wait();
    if (result.HasValue() == false)
    {
        return result.GetError();
    }
    if (m_Execution->m_FirstFailure != nullptr)
    {
        std::rethrow_exception(m_Execution->m_FirstFailure);
    }
    return {};
}

JobResult<JobGraphProfile> JobGraphRunHandle::GetProfile() const
{
    if (Valid() == false)
    {
        return JobError{ JobErrorCode::InvalidHandle };
    }
    if (IsReady() == false)
    {
        return JobError{ JobErrorCode::NotReady };
    }
    if (m_Execution->m_IsProfileEnabled == false)
    {
        return JobError{ JobErrorCode::ProfileNotCollected };
    }
    try
    {
        return m_Execution->CreateProfile();
    }
    catch (const std::bad_alloc&)
    {
        return JobError{ JobErrorCode::ResourceFailure };
    }
}

} // namespace Raven
