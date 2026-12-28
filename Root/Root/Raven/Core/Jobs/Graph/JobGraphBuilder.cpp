#include "Raven/Core/Jobs/Graph/JobGraphBuilder.h"

#include "Raven/Graph/Dependency/TopologicalSort.h"

#include <atomic>

namespace Raven
{

namespace
{
// アドレスの再利用で以前のBuilderのHandleが有効になることを防ぐ。
std::atomic<std::uint64_t> g_NextGraphId{ 1 };

JobError ConvertError(graph::GraphError error)
{
    if (error.m_Status == graph::GraphStatus::CycleDetected)
    {
        return { JobErrorCode::CycleDetected, error };
    }
    if (error.m_Status == graph::GraphStatus::CapacityExceeded)
    {
        return { JobErrorCode::ResourceFailure, error };
    }
    return { JobErrorCode::InvalidGraph, error };
}
}

#ifdef RAVEN_JOB_GRAPH_TESTS
namespace tests
{
void BeforeJobRegistration();
void BeforeEdgeAppend();
void BeforeGraphCompile();
}
#endif

JobGraphBuilder::JobGraphBuilder()
    : m_GraphId(g_NextGraphId.fetch_add(1, std::memory_order_relaxed))
{
}

std::size_t JobGraphBuilder::EdgeHash::operator()(const Edge& edge) const noexcept
{
    const std::size_t source = std::hash<std::size_t>{}(edge.m_Predecessor);
    const std::size_t target = std::hash<std::size_t>{}(edge.m_Successor);
    return source ^ (target + (source << 6) + (source >> 2));
}

bool JobGraphBuilder::Owns(JobGraphNodeHandle handle) const noexcept
{
    return handle.m_GraphId == m_GraphId && handle.m_Generation == m_Generation &&
        handle.m_Index < m_Jobs.size();
}

JobResult<JobGraphNodeHandle> JobGraphBuilder::RegisterJob(std::string_view name, std::function<void()> function)
{
    if (function == nullptr)
    {
        return JobError{ JobErrorCode::InvalidCallable };
    }
    const std::size_t index = m_Jobs.size();
#ifdef RAVEN_JOB_GRAPH_TESTS
    tests::BeforeJobRegistration();
#endif
    m_Jobs.push_back({ std::string(name), std::move(function) });
    return JobGraphNodeHandle{ m_GraphId, m_Generation, index };
}

JobResult<void> JobGraphBuilder::AddDependency(JobGraphNodeHandle predecessor, JobGraphNodeHandle successor)
{
    if (m_IsConsumed == true)
    {
        return JobError{ JobErrorCode::ConsumedBuilder };
    }
    if (Owns(predecessor) == false || Owns(successor) == false)
    {
        return JobError{ JobErrorCode::InvalidHandle };
    }
    if (predecessor.m_Index == successor.m_Index)
    {
        return JobError{ JobErrorCode::SelfDependency };
    }

    try
    {
        const auto [entry, inserted] = m_Membership.insert({ predecessor.m_Index, successor.m_Index });
        if (inserted == false)
        {
            return JobError{ JobErrorCode::DuplicateDependency };
        }
        try
        {
#ifdef RAVEN_JOB_GRAPH_TESTS
            tests::BeforeEdgeAppend();
#endif
            m_Edges.push_back({ predecessor.m_Index, successor.m_Index });
        }
        catch (...)
        {
            // 再試行時に未登録の辺を重複と判定しないよう、索引も元に戻す。
            m_Membership.erase(entry);
            throw;
        }
        return {};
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

JobResult<CompiledJobGraph> JobGraphBuilder::Compile() &&
{
    if (m_IsConsumed == true)
    {
        return JobError{ JobErrorCode::ConsumedBuilder };
    }
    m_IsConsumed = true;
    ++m_Generation;
    try
    {
        auto adjacency = graph::AdjacencySnapshot::CreateFromEdges(
            graph::GraphDirection::Directed, m_Jobs.size(), m_Edges);
        if (adjacency.HasValue() == false)
        {
            return ConvertError(adjacency.GetError());
        }
        auto order = graph::TopologicalSort(*adjacency);
        if (order.HasValue() == false)
        {
            return ConvertError(order.GetError());
        }

#ifdef RAVEN_JOB_GRAPH_TESTS
        tests::BeforeGraphCompile();
#endif
        // TopologicalSortの作業用入次数は減算済み。実行開始時の値を元の辺から復元する。
        std::vector<std::size_t> inDegrees(m_Jobs.size());
        for (const auto& edge : m_Edges)
        {
            ++inDegrees[edge.m_Target];
        }
        std::vector<std::size_t> roots;
        for (std::size_t index = 0; index < inDegrees.size(); ++index)
        {
            if (inDegrees[index] == 0)
            {
                roots.push_back(index);
            }
        }
        return CompiledJobGraph(std::move(m_Jobs), std::move(*adjacency),
            std::move(inDegrees), std::move(roots), std::move(order->m_Order));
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

} // namespace Raven
