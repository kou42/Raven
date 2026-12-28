#pragma once

#include "Raven/Core/Jobs/Graph/CompiledJobGraph.h"
#include "Raven/Core/Jobs/JobResult.h"

#include <unordered_set>

namespace Raven
{

// 単一スレッドで構築する。Compileは成功・失敗にかかわらずBuilderを消費する。
class JobGraphBuilder
{
public:
    JobGraphBuilder();
    JobGraphBuilder(const JobGraphBuilder&) = delete;
    JobGraphBuilder& operator=(const JobGraphBuilder&) = delete;

    template<typename TFunction>
    JobResult<JobGraphNodeHandle> AddJob(std::string_view name, TFunction&& function);

    JobResult<void> AddDependency(JobGraphNodeHandle predecessor, JobGraphNodeHandle successor);
    JobResult<CompiledJobGraph> Compile() &&;

private:
    struct Edge
    {
        std::size_t m_Predecessor;
        std::size_t m_Successor;
        bool operator==(const Edge&) const = default;
    };

    struct EdgeHash
    {
        std::size_t operator()(const Edge& edge) const noexcept;
    };

    bool Owns(JobGraphNodeHandle handle) const noexcept;
    JobResult<JobGraphNodeHandle> RegisterJob(std::string_view name, std::function<void()> function);

    const std::uint64_t m_GraphId;
    std::uint64_t m_Generation = 1;
    bool m_IsConsumed = false;
    std::vector<CompiledJobGraph::Job> m_Jobs;
    std::vector<graph::AdjacencyEdge> m_Edges;
    std::unordered_set<Edge, EdgeHash> m_Membership;
};

} // namespace Raven

#include "Raven/Core/Jobs/Graph/JobGraphBuilder.inl"
