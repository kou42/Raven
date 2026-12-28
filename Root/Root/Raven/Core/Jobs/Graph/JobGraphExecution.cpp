#include "Raven/Core/Jobs/Graph/JobGraphExecution.h"

#include "Raven/Core/Jobs/JobSystem.h"

#include <utility>

namespace Raven
{

JobGraphExecution::JobGraphExecution(JobSystem& jobs, CompiledJobGraph&& graph)
    : m_PoolId(jobs.m_PoolId)
    , m_Graph(std::move(graph))
    , m_Nodes(m_Graph.GetJobCount())
    , m_Remaining(m_Nodes.size())
    , m_FirstFailedIndex(m_Nodes.size())
{
    // 受付後の後続公開と失敗伝播は確保なしで完了させる。
    m_SkipStack.reserve(m_Nodes.size());
    const auto degrees = m_Graph.GetInitialInDegrees();
    for (std::size_t index = 0; index < m_Nodes.size(); ++index)
    {
        Node& node = m_Nodes[index];
        node.m_Pending = degrees[index];
        node.m_Ready.m_pExecution = this;
        node.m_Ready.m_Index = index;
    }
}

void JobGraphExecution::PublishRoots(JobSystem& jobs)
{
    for (const auto index : m_Graph.GetRoots())
    {
        PublishReady(jobs, index);
    }
}

void JobGraphExecution::PublishReady(JobSystem& jobs, std::size_t index)
{
    Node& node = m_Nodes[index];
    node.m_State = State::Ready;
    jobs.EnqueueGraphNode(node.m_Ready);
}

std::exception_ptr JobGraphExecution::Invoke(std::size_t index) noexcept
{
    try
    {
        m_Graph.m_Jobs[index].m_Function();
        return {};
    }
    catch (...)
    {
        return std::current_exception();
    }
}

void JobGraphExecution::Finish(JobSystem& jobs, std::size_t index, std::exception_ptr& failure)
{
    // Poolのmutex配下で終端を一度だけ公開し、最後の先行が後続の状態を決める。
    if (failure != nullptr)
    {
        m_Nodes[index].m_State = State::Failed;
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
        m_Nodes[index].m_State = State::Completed;
        ++m_Summary.m_Completed;
    }

    // 深い失敗連鎖でも再帰を使わない。各頂点が積まれるのは一度だけ。
    m_SkipStack.push_back(index);
    while (m_SkipStack.empty() == false)
    {
        const auto parent = m_SkipStack.back();
        m_SkipStack.pop_back();
        --m_Remaining;
        for (const auto successor : m_Graph.GetSuccessors(parent))
        {
            Node& child = m_Nodes[successor];
            if (m_Nodes[parent].m_State != State::Completed)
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
                m_SkipStack.push_back(successor);
            }
            else
            {
                PublishReady(jobs, successor);
            }
        }
    }
}

void JobGraphExecution::PublishCompletion() noexcept
{
    // ユーザーのcapture破棄はロック外で行い、完了後に借用中の処理を残さない。
    for (auto& job : m_Graph.m_Jobs)
    {
        job.m_Function = nullptr;
    }
    m_IsReady.store(true, std::memory_order_release);
    m_IsReady.notify_all();
}

} // namespace Raven
