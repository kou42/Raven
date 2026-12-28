#include "Raven/Core/Jobs/JobSystem.h"

#include <algorithm>

namespace Raven
{

namespace
{
thread_local const JobSystem* g_pWorkerPool = nullptr;
}

#ifdef RAVEN_JOB_SYSTEM_TESTS
namespace tests
{
void BeforeWorkerCreation(std::size_t index);
void BeforeEnqueue();
}
#endif

JobSystem::JobSystem(std::size_t workerCount)
    : JobSystem(workerCount, false)
{
}

JobSystem::JobSystem(std::size_t workerCount, bool isTimingEnabled)
    : m_Owner(std::this_thread::get_id())
    , m_IsTimingEnabled(isTimingEnabled)
{
    if (workerCount == 0u)
    {
        const unsigned int hardwareThreads = std::thread::hardware_concurrency();
        // Main/Application Threadを1本残しつつ、hardware_concurrency不明時も最低1 Workerを確保します。
        workerCount = hardwareThreads > 1u
            ? static_cast<std::size_t>(hardwareThreads - 1u)
            : 1u;
    }

    m_Workers.reserve(workerCount);
    try
    {
        for (std::size_t workerIndex = 0u; workerIndex < workerCount; ++workerIndex)
        {
#ifdef RAVEN_JOB_SYSTEM_TESTS
            tests::BeforeWorkerCreation(workerIndex);
#endif
            m_Workers.emplace_back([this]() { WorkerLoop(); });
        }
    }
    catch (...)
    {
        // 構築失敗時はデストラクタが走らないため、生成済みWorkerをここで回収する。
        Stop();
        throw;
    }
}

JobSystem::~JobSystem()
{
    if (Stop() == false)
    {
        std::terminate();
    }
}

bool JobSystem::Stop()
{
    if (std::this_thread::get_id() != m_Owner || IsWorkerThread() == true)
    {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (m_State == State::Stopped)
        {
            return true;
        }
        m_State = State::Draining;
    }
    m_Condition.notify_all();

    for (std::thread& worker : m_Workers)
    {
        if (worker.joinable() == true)
        {
            worker.join();
        }
    }
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_State = State::Stopped;
    return true;
}

bool JobSystem::IsWorkerThread() const noexcept
{
    return g_pWorkerPool == this;
}

JobSystem::Statistics JobSystem::GetStatistics() const
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    return m_Statistics;
}

bool JobSystem::Enqueue(std::function<void()> function)
{
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (m_State != State::Running)
        {
            ++m_Statistics.m_Rejected;
            return false;
        }
#ifdef RAVEN_JOB_SYSTEM_TESTS
        tests::BeforeEnqueue();
#endif
        // 確保失敗時には受付数を増やさない。
        m_Jobs.push({ std::move(function), m_IsTimingEnabled ? Clock::now() : Clock::time_point{} });
        ++m_Statistics.m_Accepted;
        ++m_Statistics.m_Pending;
        m_Statistics.m_MaxQueueDepth = std::max(m_Statistics.m_MaxQueueDepth, m_Statistics.m_Pending);
    }
    m_Condition.notify_one();
    return true;
}

bool JobSystem::IsStopping() const
{
    // 停止状態はSubmitと同じMutexで保護します。
    std::lock_guard<std::mutex> lock(m_Mutex);
    return m_State != State::Running;
}

void JobSystem::WorkerLoop()
{
    g_pWorkerPool = this;
    for (;;)
    {
        Job job;
        Clock::time_point started;
        {
            std::unique_lock<std::mutex> lock(m_Mutex);
            m_Condition.wait(lock, [this]()
            {
                return m_State != State::Running || m_Jobs.empty() == false;
            });

            if (m_State != State::Running && m_Jobs.empty() == true)
            {
                g_pWorkerPool = nullptr;
                return;
            }

            job = std::move(m_Jobs.front());
            m_Jobs.pop();
            --m_Statistics.m_Pending;
            ++m_Statistics.m_Active;
            ++m_Statistics.m_Started;
            if (m_IsTimingEnabled == true)
            {
                started = Clock::now();
                m_Statistics.m_TotalWait += std::chrono::duration_cast<std::chrono::nanoseconds>(
                    started - job.m_QueuedAt);
            }
        }

        // 個別Jobはfutureに、Groupは共有状態に例外を格納するため、終端数には失敗も含む。
        job.m_Function();
        const auto finished = m_IsTimingEnabled ? Clock::now() : Clock::time_point{};
        std::lock_guard<std::mutex> lock(m_Mutex);
        --m_Statistics.m_Active;
        ++m_Statistics.m_Finished;
        if (m_IsTimingEnabled == true)
        {
            m_Statistics.m_TotalExecution += std::chrono::duration_cast<std::chrono::nanoseconds>(
                finished - started);
        }
    }
}

} // namespace Raven
