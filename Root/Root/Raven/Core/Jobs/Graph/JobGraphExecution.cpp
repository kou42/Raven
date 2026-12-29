#include "Raven/Core/Jobs/Graph/JobGraphExecution.h"

#include "Raven/Core/Jobs/JobSystem.h"

#include <utility>

namespace Raven
{

namespace
{
std::atomic<std::uint64_t> g_NextRunId{ 1 };
}

bool JobGraphBinding::TryAcquire() noexcept
{
    // 前のrunが書いた作業領域と結果を、次の使用者から参照できるようにする。
    return m_IsAcquired.exchange(true, std::memory_order_acquire) == false;
}

void JobGraphBinding::Release() noexcept
{
    m_IsAcquired.store(false, std::memory_order_release);
}

JobGraphExecution::JobGraphExecution(JobSystem& jobs, std::shared_ptr<const JobGraphTopology> topology,
    std::shared_ptr<JobGraphBinding> binding, JobGraphRunOptions options, Clock::time_point started)
    : m_PoolId(jobs.m_PoolId)
    , m_Topology(std::move(topology))
    , m_Binding(std::move(binding))
    , m_Remaining(m_Topology->m_Names.size())
    , m_FirstFailedIndex(m_Remaining)
    , m_IsProfileEnabled(options.m_IsProfileEnabled)
    , m_ExecuteStartedAt(started)
{
    // 受付後の後続公開と失敗伝播は確保なしで完了させる。2回目以降は前のrunの容量を使う。
    // 連結先・失敗フラグ・状態を残さないよう、毎回すべての頂点を初期値から作り直す。
    m_Binding->m_Nodes.assign(m_Remaining, Node{});
    m_Binding->m_SkipStack.clear();
    m_Binding->m_SkipStack.reserve(m_Remaining);
    for (std::size_t index = 0; index < m_Remaining; ++index)
    {
        Node& node = m_Binding->m_Nodes[index];
        node.m_Pending = m_Topology->m_InitialInDegrees[index];
        node.m_Ready.m_pExecution = this;
        node.m_Ready.m_Index = index;
    }
    if (m_IsProfileEnabled == true)
    {
        m_Records.resize(m_Remaining);
        m_RunId = g_NextRunId.fetch_add(1, std::memory_order_relaxed);
    }
}

void JobGraphExecution::RecordAdmission(std::size_t workerCount) noexcept
{
    if (m_IsProfileEnabled == true)
    {
        m_WorkerCount = workerCount;
        m_AdmittedAt = Clock::now();
    }
}

void JobGraphExecution::RecordStatus(std::size_t index, JobGraphNodeStatus status) noexcept
{
    if (m_IsProfileEnabled == true)
    {
        m_Records[index].m_Status = status;
    }
}

JobGraphProfile JobGraphExecution::CreateProfile() const
{
    const auto toDuration = [](Clock::duration duration)
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(duration);
    };
    JobGraphProfile profile;
    profile.m_RunId = m_RunId;
    profile.m_ArcCount = m_Topology->m_ArcCount;
    profile.m_WorkerCount = m_WorkerCount;
    profile.m_CompileTime = m_Topology->m_CompileTime;
    profile.m_PrepareTime = toDuration(m_AdmittedAt - m_ExecuteStartedAt);
    profile.m_Makespan = toDuration(m_CompletedAt - m_AdmittedAt);
    profile.m_Nodes.reserve(m_Records.size());
    for (std::size_t index = 0; index < m_Records.size(); ++index)
    {
        const NodeRecord& record = m_Records[index];
        const auto successors = m_Topology->m_Adjacency.GetOutNeighbors(index);
        JobGraphNodeProfile node;
        node.m_Name = m_Topology->m_Names[index];
        node.m_Successors.assign(successors.begin(), successors.end());
        node.m_Status = record.m_Status;
        if (record.m_Status != JobGraphNodeStatus::Skipped)
        {
            node.m_WorkerIndex = record.m_WorkerIndex;
            node.m_ReadyAt = toDuration(record.m_ReadyAt - m_AdmittedAt);
            node.m_StartedAt = toDuration(record.m_StartedAt - m_AdmittedAt);
            node.m_FinishedAt = toDuration(record.m_FinishedAt - m_AdmittedAt);
        }
        profile.m_Nodes.push_back(std::move(node));
    }
    return profile;
}

void JobGraphExecution::PublishRoots(JobSystem& jobs)
{
    for (const auto index : m_Topology->m_Roots)
    {
        PublishReady(jobs, index);
    }
}

void JobGraphExecution::PublishReady(JobSystem& jobs, std::size_t index)
{
    Node& node = m_Binding->m_Nodes[index];
    node.m_State = State::Ready;
    if (m_IsProfileEnabled == true)
    {
        m_Records[index].m_ReadyAt = Clock::now();
    }
    jobs.EnqueueGraphNode(node.m_Ready);
}

std::exception_ptr JobGraphExecution::Invoke(std::size_t index, std::size_t workerIndex) noexcept
{
    if (m_IsProfileEnabled == true)
    {
        m_Records[index].m_WorkerIndex = workerIndex;
        m_Records[index].m_StartedAt = Clock::now();
    }
    std::exception_ptr failure;
    try
    {
        m_Binding->m_Functions[index]();
    }
    catch (...)
    {
        failure = std::current_exception();
    }
    if (m_IsProfileEnabled == true)
    {
        m_Records[index].m_FinishedAt = Clock::now();
    }
    return failure;
}

std::size_t JobGraphExecution::Finish(JobSystem& jobs, std::size_t index, std::exception_ptr& failure)
{
    auto& nodes = m_Binding->m_Nodes;
    auto& skipStack = m_Binding->m_SkipStack;
    // Poolのmutex配下で終端を一度だけ公開し、最後の先行が後続の状態を決める。
    if (failure != nullptr)
    {
        nodes[index].m_State = State::Failed;
        RecordStatus(index, JobGraphNodeStatus::Failed);
        ++m_Summary.m_Failed;
        if (index < m_FirstFailedIndex)
        {
            m_FirstFailedIndex = index;
            // 以前の例外の破棄はWorkerのローカル変数に移し、ロック外で行う。
            std::swap(m_FirstFailure, failure);
        }
    }
    else
    {
        nodes[index].m_State = State::Completed;
        RecordStatus(index, JobGraphNodeStatus::Completed);
        ++m_Summary.m_Completed;
    }

    // 深い失敗連鎖でも再帰を使わない。各頂点が積まれるのは一度だけ。
    std::size_t publishedCount = 0;
    skipStack.push_back(index);
    while (skipStack.empty() == false)
    {
        const auto parent = skipStack.back();
        skipStack.pop_back();
        --m_Remaining;
        for (const auto successor : m_Topology->m_Adjacency.GetOutNeighbors(parent))
        {
            Node& child = nodes[successor];
            if (nodes[parent].m_State != State::Completed)
            {
                child.m_HasFailedPredecessor = true;
            }
            --child.m_Pending;
            if (child.m_Pending != 0)
            {
                continue;
            }
            if (child.m_HasFailedPredecessor == true)
            {
                child.m_State = State::Skipped;
                ++m_Summary.m_Skipped;
                skipStack.push_back(successor);
            }
            else
            {
                PublishReady(jobs, successor);
                ++publishedCount;
            }
        }
    }
    return publishedCount;
}

void JobGraphExecution::PublishCompletion() noexcept
{
    if (m_IsProfileEnabled == true)
    {
        m_CompletedAt = Clock::now();
    }
    // 使用権を先に返し、Waitから戻った利用側が直ちに再実行できるようにする。
    // 他に所有者がいなければ、ユーザーのcaptureもここで破棄する。Workerはロックを保持していない。
    m_Binding->Release();
    m_Binding.reset();
    m_IsReady.store(true, std::memory_order_release);
    m_IsReady.notify_all();
}

} // namespace Raven
