#include "Raven/Core/Jobs/JobGroup.h"

#include "Raven/Core/Jobs/JobSystem.h"

#include <condition_variable>
#include <mutex>
#include <utility>

namespace Raven
{

struct JobGroup::State
{
    std::mutex m_Mutex;
    std::condition_variable m_Completed;
    Summary m_Summary;
};

JobGroup::JobGroup(JobSystem& jobs)
    : m_Jobs(jobs)
    , m_State(std::make_shared<State>())
{
}

JobGroup::SubmitResult JobGroup::Submit(std::function<void()> function)
{
    if (function == nullptr)
    {
        return SubmitResult::InvalidCallable;
    }

    // 拒否時にもユーザーのcaptureをロック外で破棄できるよう、登録元にも所有権を残す。
    auto task = std::make_shared<std::function<void()>>(std::move(function));
    std::lock_guard<std::mutex> lock(m_State->m_Mutex);
    Summary& summary = m_State->m_Summary;
    if (summary.m_IsSealed == true)
    {
        return SubmitResult::Sealed;
    }

    // Group → Poolの順で取得。WorkerはPoolのロックを解放してからRunを呼ぶ。
    // Sealと終端通知は受付結果が確定するまで同じGroup mutexで待つ。
    ++summary.m_Pending;
    try
    {
        if (m_Jobs.Enqueue([state = m_State, task]() { Run(state, *task); }) == false)
        {
            --summary.m_Pending;
            return SubmitResult::PoolStopping;
        }
    }
    catch (...)
    {
        --summary.m_Pending;
        throw;
    }

    ++summary.m_Accepted;
    return SubmitResult::Accepted;
}

void JobGroup::Run(const std::shared_ptr<State>& state, std::function<void()>& function)
{
    std::exception_ptr failure;
    try
    {
        function();
    }
    catch (...)
    {
        failure = std::current_exception();
    }

    // 例外も終端として一度だけ数える。待機側に結果を公開する前に借用を解放する。
    function = nullptr;
    std::lock_guard<std::mutex> lock(state->m_Mutex);
    Summary& summary = state->m_Summary;
    if (failure != nullptr)
    {
        ++summary.m_Failed;
        if (summary.m_FirstFailure == nullptr)
        {
            summary.m_FirstFailure = std::move(failure);
        }
    }
    --summary.m_Pending;
    if (summary.m_IsSealed == true && summary.m_Pending == 0)
    {
        state->m_Completed.notify_all();
    }
}

void JobGroup::Seal()
{
    std::lock_guard<std::mutex> lock(m_State->m_Mutex);
    m_State->m_Summary.m_IsSealed = true;
}

JobGroup::WaitResult JobGroup::Wait() const
{
    if (m_Jobs.IsWorkerThread() == true)
    {
        return WaitResult::WorkerThread;
    }

    std::unique_lock<std::mutex> lock(m_State->m_Mutex);
    if (m_State->m_Summary.m_IsSealed == false)
    {
        return WaitResult::NotSealed;
    }
    m_State->m_Completed.wait(lock, [this]() { return m_State->m_Summary.m_Pending == 0; });
    return WaitResult::Completed;
}

JobGroup::Summary JobGroup::GetSummary() const
{
    std::lock_guard<std::mutex> lock(m_State->m_Mutex);
    return m_State->m_Summary;
}

} // namespace Raven
