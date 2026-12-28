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

JobResult<JobGraphRunHandle> JobGraphExecutor::Execute(CompiledJobGraph&& graph)
{
    if (graph.m_IsValid == false)
    {
        return JobError{ JobErrorCode::InvalidGraph };
    }
    try
    {
#ifdef RAVEN_JOB_GRAPH_TESTS
        tests::BeforeExecutionAllocation();
#endif
        auto execution = std::make_shared<JobGraphExecution>(m_Jobs, std::move(graph));
        if (m_Jobs.AdmitGraph(execution) == false)
        {
            return JobError{ JobErrorCode::RejectedStopping };
        }
        return JobGraphRunHandle(std::move(execution));
    }
    catch (const std::bad_alloc&)
    {
        return JobError{ JobErrorCode::ResourceFailure };
    }
    catch (const std::length_error&)
    {
        return JobError{ JobErrorCode::ResourceFailure };
    }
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

} // namespace Raven
