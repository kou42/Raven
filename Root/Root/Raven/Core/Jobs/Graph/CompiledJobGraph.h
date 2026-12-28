#pragma once

#include "Raven/Graph/Core/AdjacencySnapshot.h"

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Raven
{

// 検証済みの構造と処理を所有する。借用ビューはこのGraphの移動・破棄まで有効。
class CompiledJobGraph
{
public:
    CompiledJobGraph(const CompiledJobGraph&) = delete;
    CompiledJobGraph& operator=(const CompiledJobGraph&) = delete;
    CompiledJobGraph(CompiledJobGraph&& other) noexcept;
    CompiledJobGraph& operator=(CompiledJobGraph&& other) noexcept;

    std::size_t GetJobCount() const noexcept;
    std::string_view GetName(std::size_t index) const&;
    std::span<const std::size_t> GetSuccessors(std::size_t index) const&;
    std::span<const std::size_t> GetInitialInDegrees() const&;
    std::span<const std::size_t> GetRoots() const&;
    std::span<const std::size_t> GetTopologicalOrder() const&;

    std::string_view GetName(std::size_t) const&& = delete;
    std::span<const std::size_t> GetSuccessors(std::size_t) const&& = delete;
    std::span<const std::size_t> GetInitialInDegrees() const&& = delete;
    std::span<const std::size_t> GetRoots() const&& = delete;
    std::span<const std::size_t> GetTopologicalOrder() const&& = delete;

private:
    friend class JobGraphBuilder;
    friend class JobGraphExecution;
    friend class JobGraphExecutor;

    struct Job
    {
        std::string m_Name;
        std::function<void()> m_Function;
    };

    CompiledJobGraph(std::vector<Job> jobs, graph::AdjacencySnapshot adjacency,
        std::vector<std::size_t> inDegrees, std::vector<std::size_t> roots,
        std::vector<std::size_t> order);

    bool m_IsValid = true;
    std::vector<Job> m_Jobs;
    graph::AdjacencySnapshot m_Adjacency;
    std::vector<std::size_t> m_InitialInDegrees;
    std::vector<std::size_t> m_Roots;
    std::vector<std::size_t> m_Order;
};

} // namespace Raven
