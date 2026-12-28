#include "Raven/Core/Jobs/Graph/CompiledJobGraph.h"

#include <stdexcept>
#include <utility>

namespace Raven
{

CompiledJobGraph::CompiledJobGraph(std::vector<Job> jobs, graph::AdjacencySnapshot adjacency,
    std::vector<std::size_t> inDegrees, std::vector<std::size_t> roots,
    std::vector<std::size_t> order)
    : m_Jobs(std::move(jobs))
    , m_Adjacency(std::move(adjacency))
    , m_InitialInDegrees(std::move(inDegrees))
    , m_Roots(std::move(roots))
    , m_Order(std::move(order))
{
}

CompiledJobGraph::CompiledJobGraph(CompiledJobGraph&& other) noexcept
    : m_IsValid(std::exchange(other.m_IsValid, false))
    , m_Jobs(std::move(other.m_Jobs))
    , m_Adjacency(std::move(other.m_Adjacency))
    , m_InitialInDegrees(std::move(other.m_InitialInDegrees))
    , m_Roots(std::move(other.m_Roots))
    , m_Order(std::move(other.m_Order))
{
}

CompiledJobGraph& CompiledJobGraph::operator=(CompiledJobGraph&& other) noexcept
{
    if (this != &other)
    {
        m_IsValid = std::exchange(other.m_IsValid, false);
        m_Jobs = std::move(other.m_Jobs);
        m_Adjacency = std::move(other.m_Adjacency);
        m_InitialInDegrees = std::move(other.m_InitialInDegrees);
        m_Roots = std::move(other.m_Roots);
        m_Order = std::move(other.m_Order);
    }
    return *this;
}

std::size_t CompiledJobGraph::GetJobCount() const noexcept
{
    return m_Jobs.size();
}

std::string_view CompiledJobGraph::GetName(std::size_t index) const&
{
    return m_Jobs.at(index).m_Name;
}

std::span<const std::size_t> CompiledJobGraph::GetSuccessors(std::size_t index) const&
{
    if (index >= m_Jobs.size())
    {
        throw std::out_of_range("JobGraph node");
    }
    return m_Adjacency.GetOutNeighbors(index);
}

std::span<const std::size_t> CompiledJobGraph::GetInitialInDegrees() const&
{
    return m_InitialInDegrees;
}

std::span<const std::size_t> CompiledJobGraph::GetRoots() const&
{
    return m_Roots;
}

std::span<const std::size_t> CompiledJobGraph::GetTopologicalOrder() const&
{
    return m_Order;
}

} // namespace Raven
