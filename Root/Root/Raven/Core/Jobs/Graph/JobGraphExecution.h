#pragma once

#include "Raven/Core/Jobs/Graph/JobGraphExecutor.h"

#include <atomic>
#include <chrono>
#include <exception>
#include <functional>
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

enum class JobGraphNodeState { Waiting, Ready, Running, Completed, Failed, Skipped };

struct JobGraphNode
{
    JobGraphReadyNode m_Ready;
    std::size_t m_Pending = 0;
    bool m_HasFailedPredecessor = false;
    JobGraphNodeState m_State = JobGraphNodeState::Waiting;
};

// 処理と頂点ごとの作業領域。使用権を持つrunだけが参照し、完了後は次のrunが同じ領域を使う。
struct JobGraphBinding
{
    bool TryAcquire() noexcept;
    // 使用権を返した後は、共有所有権を持つ場合でも内容に触れない。
    void Release() noexcept;

    std::vector<std::function<void()>> m_Functions;
    std::vector<JobGraphNode> m_Nodes;
    std::vector<std::size_t> m_SkipStack;

private:
    std::atomic<bool> m_IsAcquired = false;
};

class JobGraphExecution
{
public:
    using Clock = std::chrono::steady_clock;

    // bindingの使用権を取得済みであること。受付に失敗した場合は呼び出し側が返す。
    JobGraphExecution(JobSystem& jobs, std::shared_ptr<const JobGraphTopology> topology,
        std::shared_ptr<JobGraphBinding> binding, JobGraphRunOptions options, Clock::time_point started);

private:
    friend class JobSystem;
    friend class JobGraphRunHandle;

    using State = JobGraphNodeState;
    using Node = JobGraphNode;

    // 実行時刻は担当Workerだけがロック外で書き、readyと状態はPoolのmutex配下で書く。
    struct NodeRecord
    {
        Clock::time_point m_ReadyAt{};
        Clock::time_point m_StartedAt{};
        Clock::time_point m_FinishedAt{};
        std::size_t m_WorkerIndex = 0;
        JobGraphNodeStatus m_Status = JobGraphNodeStatus::Skipped;
    };

    void RecordAdmission(std::size_t workerCount) noexcept;
    void RecordStatus(std::size_t index, JobGraphNodeStatus status) noexcept;
    JobGraphProfile CreateProfile() const;
    void PublishRoots(JobSystem& jobs);
    void PublishReady(JobSystem& jobs, std::size_t index);
    std::exception_ptr Invoke(std::size_t index, std::size_t workerIndex) noexcept;
    // 実行可能として新しく公開した後続の件数を返す。
    std::size_t Finish(JobSystem& jobs, std::size_t index, std::exception_ptr& failure);
    void PublishCompletion() noexcept;

    // 所属判定用の識別子。完了後にPoolを参照しない。
    const std::uint64_t m_PoolId;
    const std::shared_ptr<const JobGraphTopology> m_Topology;
    // 完了の公開前に手放す。以後は同じGraphの次のrunが内容を書き換える。
    std::shared_ptr<JobGraphBinding> m_Binding;
    std::size_t m_Remaining;
    std::list<std::shared_ptr<JobGraphExecution>>::iterator m_RegistryEntry;
    JobGraphRunSummary m_Summary;
    std::size_t m_FirstFailedIndex;
    std::exception_ptr m_FirstFailure;
    std::atomic<bool> m_IsReady = false;

    const bool m_IsProfileEnabled;
    std::uint64_t m_RunId = 0;
    std::size_t m_WorkerCount = 0;
    Clock::time_point m_ExecuteStartedAt;
    Clock::time_point m_AdmittedAt{};
    Clock::time_point m_CompletedAt{};
    std::vector<NodeRecord> m_Records;
};

} // namespace Raven
