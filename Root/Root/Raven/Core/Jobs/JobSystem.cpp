#include "Raven/Core/Jobs/JobSystem.h"

#include "Raven/Core/Jobs/Graph/JobGraphExecution.h"

#include <algorithm>
#include <atomic>

namespace Raven
{

namespace
{
std::atomic<std::uint64_t> g_NextPoolId{ 1 };
thread_local const JobSystem* g_pWorkerPool = nullptr;
}

#ifdef RAVEN_JOB_SYSTEM_TESTS
namespace tests
{
void BeforeWorkerCreation(std::size_t index);
void BeforeEnqueue();
}
#endif

#ifdef RAVEN_JOB_GRAPH_TESTS
namespace tests
{
void BeforeGraphRegistration();
}
#endif

JobSystem::JobSystem(std::size_t workerCount)
    : JobSystem(workerCount, false)
{
}

JobSystem::JobSystem(std::size_t workerCount, bool isTimingEnabled)
    : m_PoolId(g_NextPoolId.fetch_add(1, std::memory_order_relaxed))
    , m_Owner(std::this_thread::get_id())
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
            m_Workers.emplace_back([this, workerIndex]() { WorkerLoop(workerIndex); });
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

bool JobSystem::IsCurrentWorkerOf(std::uint64_t poolId) noexcept
{
    return g_pWorkerPool != nullptr && g_pWorkerPool->m_PoolId == poolId;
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
        RecordQueuedJob();
    }
    m_Condition.notify_one();
    return true;
}

void JobSystem::RecordQueuedJob()
{
    ++m_Statistics.m_Accepted;
    ++m_Statistics.m_Pending;
    m_Statistics.m_MaxQueueDepth = std::max(m_Statistics.m_MaxQueueDepth, m_Statistics.m_Pending);
}

bool JobSystem::AdmitGraph(const std::shared_ptr<JobGraphExecution>& execution)
{
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (m_State != State::Running)
        {
            return false;
        }
        // m_Workersは構築中に伸びるが、受付は構築の完了後に限られる。
        execution->RecordAdmission(m_Workers.size());
        if (execution->m_Remaining != 0)
        {
            // registryへの登録が最後の確保処理。成功してからrootsを一括公開する。
#ifdef RAVEN_JOB_GRAPH_TESTS
            tests::BeforeGraphRegistration();
#endif
            execution->m_RegistryEntry = m_Runs.insert(m_Runs.end(), execution);
            execution->PublishRoots(*this);
            // 受付ではロックを保持したまま通知する。ロック外へ移すと小さなJobの時間は縮むが、
            // 実行可能なJobが2 msを超えて残る実行が増えた（JG09の計測）。
            WakeWorkers(execution->m_Topology->m_Roots.size(), m_WaitingWorkers);
            return true;
        }
    }
    execution->PublishCompletion();
    return true;
}

void JobSystem::EnqueueGraphNode(JobGraphReadyNode& node)
{
    // 受付済みrunの後続はDraining中も公開する。ノードはrunの固定配列内にある。
    if (m_IsTimingEnabled == true)
    {
        node.m_QueuedAt = Clock::now();
    }
    if (m_pReadyTail == nullptr)
    {
        m_pReadyHead = &node;
    }
    else
    {
        m_pReadyTail->m_pNext = &node;
    }
    m_pReadyTail = &node;
    RecordQueuedJob();
}

void JobSystem::WakeWorkers(std::size_t requestedCount, std::size_t waitingCount)
{
    if (requestedCount >= waitingCount)
    {
        // 個別に通知すると、呼び出し元が途中で実行権を失った間、残りのWorkerが眠り続ける。
        if (waitingCount != 0)
        {
            m_Condition.notify_all();
        }
        return;
    }
    for (std::size_t index = 0; index < requestedCount; ++index)
    {
        m_Condition.notify_one();
    }
}

bool JobSystem::CanExit() const noexcept
{
    return m_State == State::Draining && m_Jobs.empty() && m_pReadyHead == nullptr &&
        m_Statistics.m_Active == 0 && m_Runs.empty();
}

bool JobSystem::IsStopping() const
{
    // 停止状態はSubmitと同じMutexで保護します。
    std::lock_guard<std::mutex> lock(m_Mutex);
    return m_State != State::Running;
}

void JobSystem::WorkerLoop(std::size_t workerIndex)
{
    g_pWorkerPool = this;
    // GraphのJobでは、終端処理のロックを次の仕事の取得まで保持し、1 Jobあたりのロック取得を1回にする。
    // ユーザー処理、captureと例外の破棄、完了の公開は、必ずロックを解放してから行う。
    std::unique_lock<std::mutex> lock(m_Mutex, std::defer_lock);
    // 直前の終端処理で決めた通知。次の仕事を取り、ロックを解放した後に送る。
    std::size_t wakeCount = 0;
    std::size_t waitingCount = 0;
    for (;;)
    {
        Job job;
        std::shared_ptr<JobGraphExecution> execution;
        std::size_t index = 0;
        Clock::time_point started;
        if (lock.owns_lock() == false)
        {
            lock.lock();
        }
        ++m_WaitingWorkers;
        m_Condition.wait(lock, [this]()
        {
            return !m_Jobs.empty() || m_pReadyHead != nullptr || CanExit();
        });
        --m_WaitingWorkers;

        if (CanExit())
        {
            g_pWorkerPool = nullptr;
            return;
        }

        // 両方に仕事がある場合は交互に選択し、通常Job間のFIFOを維持する。
        if (m_pReadyHead != nullptr && (m_Jobs.empty() || m_PreferGraph))
        {
            JobGraphReadyNode* pReady = m_pReadyHead;
            m_pReadyHead = pReady->m_pNext;
            if (m_pReadyHead == nullptr)
            {
                m_pReadyTail = nullptr;
            }
            execution = *pReady->m_pExecution->m_RegistryEntry;
            index = pReady->m_Index;
            execution->m_Binding->m_Nodes[index].m_State = JobGraphExecution::State::Running;
            job.m_QueuedAt = pReady->m_QueuedAt;
            m_PreferGraph = false;
        }
        else
        {
            job = std::move(m_Jobs.front());
            m_Jobs.pop();
            m_PreferGraph = true;
        }
        --m_Statistics.m_Pending;
        ++m_Statistics.m_Active;
        ++m_Statistics.m_Started;
        if (m_IsTimingEnabled == true)
        {
            started = Clock::now();
            m_Statistics.m_TotalWait += std::chrono::duration_cast<std::chrono::nanoseconds>(
                started - job.m_QueuedAt);
        }
        lock.unlock();

        // 起こしたWorkerが同じmutexで直ちに止まらないよう、ロックの解放後に通知する。
        // 通知が残るのは後続を2件以上公開した直後だけで、Queueに仕事があるため上の待機では眠らない。
        WakeWorkers(wakeCount, waitingCount);
        wakeCount = 0;

        // ユーザー処理中はPoolのロックを保持しない。
        std::exception_ptr failure;
        if (execution != nullptr)
        {
            failure = execution->Invoke(index, workerIndex);
        }
        else
        {
            job.m_Function();
        }
        const auto finished = m_IsTimingEnabled ? Clock::now() : Clock::time_point{};

        lock.lock();
        --m_Statistics.m_Active;
        ++m_Statistics.m_Finished;
        if (m_IsTimingEnabled == true)
        {
            m_Statistics.m_TotalExecution += std::chrono::duration_cast<std::chrono::nanoseconds>(
                finished - started);
        }
        bool isComplete = false;
        if (execution != nullptr)
        {
            const std::size_t publishedCount = execution->Finish(*this, index, failure);
            // このWorkerは続けて1件を引き受けるため、残りの件数だけを起こす。
            // 通常Jobを先に取った場合も、そのJobの投入時に通知したWorkerがGraphのJobを引き受ける。
            wakeCount = publishedCount > 1 ? publishedCount - 1 : 0;
            isComplete = execution->m_Remaining == 0;
            if (isComplete == true)
            {
                // Workerのローカル所有権で、通知までrunの寿命を保証する。
                m_Runs.erase(execution->m_RegistryEntry);
            }
        }
        waitingCount = m_WaitingWorkers;
        const bool canExit = CanExit();
        if (execution != nullptr && isComplete == false && canExit == false && failure == nullptr)
        {
            // 通常Jobはcaptureの破棄が残る。計測でも改善がなかったため、ロックを解放する経路を維持する。
            // 未完了のrunはregistryも所有しているため、ロック中にローカル所有権を手放しても破棄されない。
            continue;
        }
        lock.unlock();

        if (canExit == true)
        {
            // 停止時は公開済みの仕事がなく、待機中の全Workerを終了させる。
            WakeWorkers(waitingCount, waitingCount);
        }
        if (isComplete == true)
        {
            execution->PublishCompletion();
        }
    }
}

} // namespace Raven
