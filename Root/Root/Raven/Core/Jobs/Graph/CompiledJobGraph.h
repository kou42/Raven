#pragma once

#include "Raven/Core/Jobs/JobResult.h"
#include "Raven/Graph/Core/AdjacencySnapshot.h"

#include <chrono>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Raven
{

struct JobGraphBinding;

// 構築後は変更しない。実行中のrunと診断結果も共有するため、Graphの破棄後も構造を参照できる。
struct JobGraphTopology
{
    std::uint64_t m_GraphId;
    std::uint64_t m_Generation;
    std::vector<std::string> m_Names;
    graph::AdjacencySnapshot m_Adjacency;
    std::size_t m_ArcCount;
    std::vector<std::size_t> m_InitialInDegrees;
    std::vector<std::size_t> m_Roots;
    std::vector<std::size_t> m_Order;
    std::chrono::nanoseconds m_CompileTime;
};

// 検証済みの構造と処理を所有する。借用ビューはこのGraphの移動・破棄まで有効。
// 構造は固定で、処理だけをrunの合間に差し替えられる。構造の変更には新しいGraphを構築する。
class CompiledJobGraph
{
public:
    CompiledJobGraph(const CompiledJobGraph&) = delete;
    CompiledJobGraph& operator=(const CompiledJobGraph&) = delete;
    CompiledJobGraph(CompiledJobGraph&& other) noexcept = default;
    CompiledJobGraph& operator=(CompiledJobGraph&& other) noexcept = default;

    std::size_t GetJobCount() const noexcept;
    std::string_view GetName(std::size_t index) const&;
    std::span<const std::size_t> GetSuccessors(std::size_t index) const&;
    std::span<const std::size_t> GetInitialInDegrees() const&;
    std::span<const std::size_t> GetRoots() const&;
    std::span<const std::size_t> GetTopologicalOrder() const&;

    // 次回以降のrunで使う処理を差し替える。HandleはこのGraphを構築したBuilderのものに限る。
    // 実行中はAlreadyRunningを返し、進行中のrunが使う処理は変更しない。
    JobResult<void> Rebind(JobGraphNodeHandle handle, std::function<void()> function);

    std::string_view GetName(std::size_t) const&& = delete;
    std::span<const std::size_t> GetSuccessors(std::size_t) const&& = delete;
    std::span<const std::size_t> GetInitialInDegrees() const&& = delete;
    std::span<const std::size_t> GetRoots() const&& = delete;
    std::span<const std::size_t> GetTopologicalOrder() const&& = delete;

private:
    friend class JobGraphBuilder;
    friend class JobGraphExecutor;

    struct Job
    {
        std::string m_Name;
        std::function<void()> m_Function;
    };

    CompiledJobGraph(std::shared_ptr<const JobGraphTopology> topology, std::shared_ptr<JobGraphBinding> binding);

    // 移動後は両方ともnullになり、無効なGraphとして扱う。
    std::shared_ptr<const JobGraphTopology> m_Topology;
    std::shared_ptr<JobGraphBinding> m_Binding;
};

} // namespace Raven
