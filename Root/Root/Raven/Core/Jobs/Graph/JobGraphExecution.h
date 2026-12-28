#pragma once

#include "Raven/Core/Jobs/Graph/JobGraphExecutor.h"

#include <atomic>
#include <chrono>
#include <exception>
#include <list>
#include <vector>

namespace Raven
{

// runの全頂点分を受付前に確保し、リンク中はPoolがrunを保持する。
struct JobGraphReadyNode
{
    JobGraphExecution* m_pExecution = nullptr;
    JobGraphReadyNode* m_pNext = nullptr;
    std::size_t m_Index = 0;
    std::chrono::steady_clock::time_point m_QueuedAt{};
};

class JobGraphExecution
{
public:
    JobGraphExecution(JobSystem& jobs, CompiledJobGraph&& graph);

private:
    friend class JobSystem;
    friend class JobGraphRunHandle;

    enum class State { Waiting, Ready, Running, Completed, Failed, Skipped };
    struct Node
    {
        JobGraphReadyNode m_Ready;
        std::size_t m_Pending = 0;
        bool m_HasFailedPredecessor = false;
        State m_State = State::Waiting;
    };

    void PublishRoots(JobSystem& jobs);
    void PublishReady(JobSystem& jobs, std::size_t index);
    std::exception_ptr Invoke(std::size_t index) noexcept;
    void Finish(JobSystem& jobs, std::size_t index, std::exception_ptr& failure);
    void PublishCompletion() noexcept;

    // 所属判定用の識別子。完了後にPoolを参照しない。
    const std::uint64_t m_PoolId;
    CompiledJobGraph m_Graph;
    std::vector<Node> m_Nodes;
    std::vector<std::size_t> m_SkipStack;
    std::size_t m_Remaining;
    std::list<std::shared_ptr<JobGraphExecution>>::iterator m_RegistryEntry;
    JobGraphRunSummary m_Summary;
    std::size_t m_FirstFailedIndex;
    std::exception_ptr m_FirstFailure;
    std::atomic<bool> m_IsReady = false;
};

} // namespace Raven
