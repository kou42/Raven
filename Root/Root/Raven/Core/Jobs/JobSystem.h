#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <list>
#include <future>
#include <mutex>
#include <queue>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace Raven
{

class JobGraphExecution;
struct JobGraphReadyNode;

// Engine全体から再利用する最小Worker Poolです。
// JobはCPU側処理だけを対象とし、Renderer / Window / Scene等のMain Thread専用Objectへ触れません。
class JobSystem
{
public:
    explicit JobSystem(std::size_t workerCount = 0u);
    ~JobSystem();

    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    struct Statistics
    {
        std::uint64_t m_Accepted = 0;
        std::uint64_t m_Started = 0;
        std::uint64_t m_Finished = 0;
        std::uint64_t m_Rejected = 0;
        std::size_t m_Pending = 0;
        std::size_t m_Active = 0;
        std::size_t m_MaxQueueDepth = 0;
        std::chrono::nanoseconds m_TotalWait{};
        std::chrono::nanoseconds m_TotalExecution{};
    };

    JobSystem(std::size_t workerCount, bool isTimingEnabled);
    // 所有スレッドのみ停止可能。Submitとの競合は許可し、破棄前には外部呼び出しを終了する。
    bool Stop();
    bool IsWorkerThread() const noexcept;
    Statistics GetStatistics() const;

    template<typename Function>
    auto Submit(Function&& function) -> std::future<std::invoke_result_t<Function>>;

    // [begin, end) の各Indexを成功時に一度ずつ処理し、全Jobの終端を待つ。
    // 同じCallableを並行して呼ぶため、共有状態は同期し、書き込み先はIndexごとに分離する。
    // 失敗時は処理済みの副作用が残る。借用先は呼び出しが戻るまで生存させる。
    // 不正範囲・粒度はinvalid_argument、停止による拒否はruntime_errorを送出する。
    // 空区間は何も行わない。複数区画の並列実行では区画数に比例する作業領域を確保する。
    template<typename Function>
    void ParallelFor(std::size_t begin, std::size_t end, std::size_t grainSize, Function&& function);

    std::size_t GetWorkerCount() const { return m_Workers.size(); }
    bool IsStopping() const;

private:
    friend class JobGroup;
    friend class JobGraphExecutor;
    friend class JobGraphExecution;
    friend class JobGraphRunHandle;

    static bool IsCurrentWorkerOf(std::uint64_t poolId) noexcept;
    bool AdmitGraph(const std::shared_ptr<JobGraphExecution>& execution);
    void EnqueueGraphNode(JobGraphReadyNode& node);
    bool CanExit() const noexcept;
    void RecordQueuedJob();
    // waitingCountには、仕事の公開と同じロック区間で読んだm_WaitingWorkersを渡す。
    void WakeWorkers(std::size_t requestedCount, std::size_t waitingCount);
    void WorkerLoop(std::size_t workerIndex);

    bool Enqueue(std::function<void()> function);
    enum class State { Running, Draining, Stopped };
    using Clock = std::chrono::steady_clock;
    struct Job
    {
        std::function<void()> m_Function;
        Clock::time_point m_QueuedAt;
    };

    const std::uint64_t m_PoolId;
    const std::thread::id m_Owner;
    const bool m_IsTimingEnabled;
    Statistics m_Statistics;
    std::vector<std::thread> m_Workers;
    std::queue<Job> m_Jobs;
    // Readyノードはrunが所有し、registryは終端までrunを保持する。
    std::list<std::shared_ptr<JobGraphExecution>> m_Runs;
    JobGraphReadyNode* m_pReadyHead = nullptr;
    JobGraphReadyNode* m_pReadyTail = nullptr;
    bool m_PreferGraph = false;
    // 条件変数で待機中のWorker数。通知済みで未復帰のWorkerも含む。
    std::size_t m_WaitingWorkers = 0;
    mutable std::mutex m_Mutex;
    std::condition_variable m_Condition;
    State m_State = State::Running;
};

} // namespace Raven

#include "Raven/Core/Jobs/JobSystem.inl"
