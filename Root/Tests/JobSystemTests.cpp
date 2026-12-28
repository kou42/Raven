#include "Raven/Core/Jobs/JobSystem.h"
#include "Raven/Core/Jobs/Tests/JobSystemSelfTests.h"

#include <algorithm>
#include <atomic>
#include <barrier>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace Raven::tests
{
bool g_FailCreation = false;
bool g_FailEnqueue = false;

void BeforeWorkerCreation(std::size_t index)
{
    if (g_FailCreation && index == 1)
    {
        throw std::runtime_error("worker creation");
    }
}

void BeforeEnqueue()
{
    if (g_FailEnqueue)
    {
        throw std::bad_alloc();
    }
}
}

namespace
{
using JobSystem = Raven::JobSystem;

void Check(bool passed, const char* message)
{
    if (passed == false)
    {
        throw std::runtime_error(message);
    }
}

void CheckDrained(const JobSystem& jobs, std::size_t count)
{
    const auto stats = jobs.GetStatistics();
    Check(stats.m_Accepted == count && stats.m_Started == count && stats.m_Finished == count &&
        stats.m_Active == 0 && stats.m_Pending == 0, "drain counters");
}

void TestSubmit()
{
    JobSystem jobs(1);
    JobSystem other(1);
    auto value = jobs.Submit([pValue = std::make_unique<int>(42)] { return *pValue; });
    auto failure = jobs.Submit([] { throw std::logic_error("job"); });
    auto worker = jobs.Submit([&]
    {
        return jobs.IsWorkerThread() && !other.IsWorkerThread() && !jobs.Stop();
    });
    Check(value.get() == 42 && worker.get() && !jobs.IsWorkerThread(), "value or ownership");
    try
    {
        failure.get();
        Check(false, "missing exception");
    }
    catch (const std::logic_error&)
    {
    }
    Check(jobs.Stop(), "owner stop");
    CheckDrained(jobs, 3);
}

void TestProducers(std::size_t workers)
{
    JobSystem jobs(workers);
    std::vector<std::atomic<int>> hits(1024);
    std::vector<std::jthread> producers;
    for (std::size_t producer = 0; producer < 4; ++producer)
    {
        producers.emplace_back([&, producer]
        {
            for (std::size_t index = producer; index < hits.size(); index += 4)
            {
                jobs.Submit([&, index] { ++hits[index]; });
            }
        });
    }
    producers.clear();
    Check(jobs.Stop(), "stop");
    CheckDrained(jobs, hits.size());
    for (const auto& hit : hits)
    {
        Check(hit == 1, "exactly once");
    }
}

void TestFailures()
{
    Raven::tests::g_FailCreation = true;
    try
    {
        JobSystem jobs(2);
        Check(false, "missing creation failure");
    }
    catch (const std::runtime_error& error)
    {
        Check(std::string_view(error.what()) == "worker creation", "creation failure");
    }
    Raven::tests::g_FailCreation = false;
    JobSystem jobs(1);
    Raven::tests::g_FailEnqueue = true;
    try
    {
        jobs.Submit([] {});
        Check(false, "missing allocation failure");
    }
    catch (const std::bad_alloc&)
    {
    }
    Raven::tests::g_FailEnqueue = false;
    CheckDrained(jobs, 0);
    jobs.Submit([] {}).get();
}

void TestStopRace()
{
    JobSystem jobs(2);
    std::barrier start(2);
    std::atomic<int> executed = 0;
    std::size_t accepted = 0;
    std::jthread producer([&]
    {
        start.arrive_and_wait();
        for (int index = 0; index < 1000; ++index)
        {
            if (jobs.Submit([&] { ++executed; }).valid())
            {
                ++accepted;
            }
        }
    });
    start.arrive_and_wait();
    Check(jobs.Stop(), "concurrent stop");
    producer.join();
    CheckDrained(jobs, accepted);
    Check(jobs.GetStatistics().m_Rejected + accepted == 1000 &&
        static_cast<std::size_t>(executed.load()) == accepted, "stop race");
}

void TestStop()
{
    JobSystem jobs(1, true);
    std::promise<void> started;
    std::promise<void> release;
    auto gate = release.get_future();
    auto first = jobs.Submit([&]
    {
        started.set_value();
        gate.wait();
    });
    started.get_future().wait();
    auto queued = jobs.Submit([] { return 7; });
    const auto busy = jobs.GetStatistics();
    bool rejected = false;
    std::jthread producer([&]
    {
        while (!jobs.IsStopping())
        {
            std::this_thread::yield();
        }
        rejected = !jobs.Submit([] {}).valid();
        release.set_value();
    });
    Check(jobs.Stop(), "stop during work");
    producer.join();
    first.get();
    Check(queued.get() == 7 && rejected && !jobs.Submit([] {}).valid(), "drain and reject");
    Check(busy.m_Active == 1 && busy.m_Pending == 1 && busy.m_MaxQueueDepth == 1, "busy counters");
    const auto done = jobs.GetStatistics();
    Check(done.m_Rejected == 2 && done.m_TotalWait.count() > 0 &&
        done.m_TotalExecution.count() > 0 && jobs.Stop(), "timing or repeated stop");
    CheckDrained(jobs, 2);
}

void TestCallerContracts()
{
    // SceneのLoading分岐を再現。拒否時はvalid条件が成立しない。
    JobSystem stopped(1);
    stopped.Stop();
    auto preparation = stopped.Submit([] { return true; });
    const bool canLeaveLoading = preparation.valid() &&
        preparation.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    Check(!preparation.valid() && !canLeaveLoading, "Scene rejection");

    // SPHの先行get失敗時、後続の借用が残ることを寿命を切らずに確認する。
    std::promise<void> release;
    auto gate = release.get_future();
    int borrowed = 0;
    JobSystem jobs(1);
    auto failed = jobs.Submit([] { throw std::logic_error("force"); });
    auto remaining = jobs.Submit([&]
    {
        gate.wait();
        ++borrowed;
    });
    bool outstanding = false;
    try
    {
        failed.get();
    }
    catch (const std::logic_error&)
    {
        outstanding = remaining.wait_for(std::chrono::seconds(0)) == std::future_status::timeout;
    }
    release.set_value();
    remaining.get();
    Check(outstanding && borrowed == 1, "SPH outstanding borrow");
    std::cout << "Scene invalid future and SPH outstanding borrow reproduced in isolated models\n";
}

void Benchmark()
{
    using Clock = std::chrono::steady_clock;
    constexpr int count = 10000;
    std::vector<long long> durations[2];
    for (int round = 0; round < 20; ++round)
    {
        for (bool timing : { false, true })
        {
            JobSystem jobs(2, timing);
            const auto start = Clock::now();
            for (int index = 0; index < count; ++index)
            {
                jobs.Submit([] {});
            }
            jobs.Stop();
            durations[timing].push_back(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count());
            CheckDrained(jobs, count);
        }
    }
    for (bool timing : { false, true })
    {
        auto& samples = durations[timing];
        std::sort(samples.begin(), samples.end());
        std::cout << "timing=" << timing << " median_us=" << (samples[9] + samples[10]) / 2
            << " p95_us=" << samples[18] << '\n';
    }
}
}

int main()
{
    try
    {
#ifndef NDEBUG
        Raven::tests::RunJobSystemSelfTests();
#endif
        TestSubmit();
        for (auto workers : { 1u, 2u, 4u, 0u })
        {
            TestProducers(workers);
        }
        TestFailures();
        TestStop();
        TestStopRace();
        TestCallerContracts();
        Benchmark();
        std::cout << "JS01-JS04 passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
