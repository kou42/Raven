#include "Raven/Core/Jobs/Graph/CompiledJobGraph.h"

#include "Raven/Core/Jobs/Graph/JobGraphExecution.h"

#include <stdexcept>
#include <utility>

namespace Raven
{

CompiledJobGraph::CompiledJobGraph(std::shared_ptr<const JobGraphTopology> topology,
    std::shared_ptr<JobGraphBinding> binding)
    : m_Topology(std::move(topology))
    , m_Binding(std::move(binding))
{
}

std::size_t CompiledJobGraph::GetJobCount() const noexcept
{
    return m_Topology == nullptr ? 0 : m_Topology->m_Names.size();
}

std::string_view CompiledJobGraph::GetName(std::size_t index) const&
{
    if (index >= GetJobCount())
    {
        throw std::out_of_range("JobGraph node");
    }
    return m_Topology->m_Names[index];
}

std::span<const std::size_t> CompiledJobGraph::GetSuccessors(std::size_t index) const&
{
    if (index >= GetJobCount())
    {
        throw std::out_of_range("JobGraph node");
    }
    return m_Topology->m_Adjacency.GetOutNeighbors(index);
}

std::span<const std::size_t> CompiledJobGraph::GetInitialInDegrees() const&
{
    if (m_Topology == nullptr)
    {
        return {};
    }
    return m_Topology->m_InitialInDegrees;
}

std::span<const std::size_t> CompiledJobGraph::GetRoots() const&
{
    if (m_Topology == nullptr)
    {
        return {};
    }
    return m_Topology->m_Roots;
}

std::span<const std::size_t> CompiledJobGraph::GetTopologicalOrder() const&
{
    if (m_Topology == nullptr)
    {
        return {};
    }
    return m_Topology->m_Order;
}

JobResult<void> CompiledJobGraph::Rebind(JobGraphNodeHandle handle, std::function<void()> function)
{
    if (m_Topology == nullptr)
    {
        return JobError{ JobErrorCode::InvalidGraph };
    }
    if (handle.m_GraphId != m_Topology->m_GraphId || handle.m_Generation != m_Topology->m_Generation ||
        handle.m_Index >= GetJobCount())
    {
        return JobError{ JobErrorCode::InvalidHandle };
    }
    if (function == nullptr)
    {
        return JobError{ JobErrorCode::InvalidCallable };
    }
    if (m_Binding->TryAcquire() == false)
    {
        return JobError{ JobErrorCode::AlreadyRunning };
    }
    // 以前の処理は引数へ移し、使用権を返した後に破棄する。
    m_Binding->m_Functions[handle.m_Index].swap(function);
    m_Binding->Release();
    return {};
}

} // namespace Raven
