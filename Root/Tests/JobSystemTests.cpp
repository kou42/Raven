#include "Raven/Core/Jobs/JobGroup.h"
#include "Raven/Core/Jobs/JobSystem.h"
#include "Raven/Core/Jobs/Tests/JobSystemSelfTests.h"

#include <algorithm>
#include <atomic>
#include <barrier>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace Raven::tests
{
std::size_t g_FailCreationAt = std::numeric_limits<std::size_t>::max();
bool g_FailEnqueue = false;
std::size_t g_EnqueuesBeforeFailure = 0;

void BeforeWorkerCreation(std::size_t index)
{
    if (index == g_FailCreationAt)
    {
        throw std::runtime_error("worker creation");
    }
}

void BeforeEnqueue()
{
    if (g_FailEnqueue)
    {
        if (g_EnqueuesBeforeFailure == 0)
        {
            throw std::bad_alloc();
        }
        --g_EnqueuesBeforeFailure;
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
    for (std::size_t index = 0; index < 4; ++index)
    {
        Raven::tests::g_FailCreationAt = index;
        try
        {
            JobSystem jobs(4);
            Check(false, "missing creation failure");
        }
        catch (const std::runtime_error& error)
        {
            Check(std::string_view(error.what()) == "worker creation", "creation failure");
        }
    }
    Raven::tests::g_FailCreationAt = std::numeric_limits<std::size_t>::max();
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

using JobGroup = Raven::JobGroup;

void TestGroupRegistration()
{
    JobSystem jobs(4);
    JobGroup empty(jobs);
    Check(empty.Wait() == JobGroup::WaitResult::NotSealed, "unsealed wait");
    Check(empty.Submit({}) == JobGroup::SubmitResult::InvalidCallable, "empty callable");
    empty.Seal();
    empty.Seal();
    Check(empty.Wait() == JobGroup::WaitResult::Completed, "empty group");
    Check(empty.Submit([] {}) == JobGroup::SubmitResult::Sealed, "sealed group");

    JobGroup group(jobs);
    Check(group.Submit([] {}) == JobGroup::SubmitResult::Accepted, "initial group job");
    Raven::tests::g_FailEnqueue = true;
    try
    {
        group.Submit([] {});
        Check(false, "missing group allocation failure");
    }
    catch (const std::bad_alloc&)
    {
    }
    Raven::tests::g_FailEnqueue = false;
    Check(group.GetSummary().m_Accepted == 1, "registration rollback");

    std::atomic<std::size_t> executed = 0;
    std::atomic<std::size_t> accepted = 0;
    std::atomic<std::size_t> rejected = 0;
    std::barrier start(5);
    std::vector<std::jthread> producers;
    for (int index = 0; index < 4; ++index)
    {
        producers.emplace_back([&]
        {
            // 各producerの受付成功を確保した上で、残りの登録をSealと競合させる。
            if (group.Submit([&] { ++executed; }) == JobGroup::SubmitResult::Accepted)
            {
                ++accepted;
            }
            start.arrive_and_wait();
            for (int attempt = 1; attempt < 256; ++attempt)
            {
                const auto result = group.Submit([&] { ++executed; });
                if (result == JobGroup::SubmitResult::Accepted)
                {
                    ++accepted;
                }
                else if (result == JobGroup::SubmitResult::Sealed)
                {
                    ++rejected;
                }
            }
        });
    }
    start.arrive_and_wait();
    group.Seal();
    Check(group.Wait() == JobGroup::WaitResult::Completed, "concurrent seal");
    producers.clear();
    const auto summary = group.GetSummary();
    Check(accepted >= 4 && accepted + rejected == 1024 && executed == accepted &&
        summary.m_Accepted == accepted + 1 &&
        summary.m_Pending == 0 && summary.m_Failed == 0, "group registration counters");
}

void TestGroupCompletion()
{
    JobSystem jobs(1);
    JobGroup group(jobs);
    std::promise<void> release;
    auto gate = release.get_future().share();
    std::atomic<bool> completed = false;
    group.Submit([gate] { gate.wait(); });
    group.Submit([] { throw std::logic_error("first"); });
    group.Submit([] { throw std::runtime_error("second"); });
    group.Submit([&] { completed = true; });
    group.Seal();
    const auto pending = group.GetSummary();
    auto wait = [&] { return group.Wait(); };
    auto first = std::async(std::launch::async, wait);
    auto second = std::async(std::launch::async, wait);
    const bool isBlocked = first.wait_for(std::chrono::milliseconds(10)) == std::future_status::timeout &&
        second.wait_for(std::chrono::milliseconds(10)) == std::future_status::timeout;
    release.set_value();
    Check(isBlocked && pending.m_Pending == 4 && pending.m_IsSealed, "premature completion");
    Check(first.get() == JobGroup::WaitResult::Completed && second.get() == JobGroup::WaitResult::Completed &&
        completed, "multiple waiters");
    const auto summary = group.GetSummary();
    Check(summary.m_Pending == 0 && summary.m_Accepted == 4 && summary.m_Failed == 2 &&
        summary.m_FirstFailure != nullptr, "group failure count");
    try
    {
        std::rethrow_exception(summary.m_FirstFailure);
    }
    catch (const std::logic_error& error)
    {
        Check(std::string_view(error.what()) == "first", "first failure");
    }

    std::atomic<bool> ran = false;
    std::promise<void> resume;
    auto blocked = resume.get_future().share();
    jobs.Submit([blocked] { blocked.wait(); });
    {
        JobGroup detached(jobs);
        detached.Submit([&] { ran = true; });
    }
    resume.set_value();
    jobs.Stop();
    Check(ran, "group handle lifetime");
}

void TestGroupStop()
{
    JobSystem jobs(1);
    JobGroup group(jobs);
    std::promise<void> release;
    auto gate = release.get_future().share();
    auto worker = jobs.Submit([&]
    {
        gate.wait();
        return group.Wait();
    });
    std::atomic<bool> ran = false;
    group.Submit([&] { ran = true; });
    JobGroup pending(jobs);
    pending.Submit([] {});
    group.Seal();
    JobGroup::SubmitResult rejection = JobGroup::SubmitResult::Accepted;
    std::jthread producer([&]
    {
        while (!jobs.IsStopping())
        {
            std::this_thread::yield();
        }
        rejection = pending.Submit([] {});
        pending.Seal();
        release.set_value();
    });
    Check(jobs.Stop(), "group stop");
    producer.join();
    Check(worker.get() == JobGroup::WaitResult::WorkerThread && ran, "worker wait rejection");
    Check(rejection == JobGroup::SubmitResult::PoolStopping && pending.Wait() == JobGroup::WaitResult::Completed,
        "pool rejection");
    const auto summary = pending.GetSummary();
    Check(summary.m_Accepted == 1 && summary.m_Pending == 0 && summary.m_Failed == 0, "stop rollback");
    Check(group.Wait() == JobGroup::WaitResult::Completed, "wait after stop");
}

void TestParallelRanges()
{
    constexpr auto limit = std::numeric_limits<std::size_t>::max();
    for (const auto workers : { 1u, 2u, 4u })
    {
        JobSystem jobs(workers);
        std::vector<std::atomic<int>> visits(37);
        std::vector<std::size_t> output(visits.size());
        const auto visit = [&](std::size_t index)
        {
            ++visits.at(index - 5);
            output.at(index - 5) = index * index;
        };
        jobs.ParallelFor(5, 5, 1, visit);
        jobs.ParallelFor(5, 42, 8, visit);
        for (std::size_t index = 0; index < visits.size(); ++index)
        {
            Check(visits[index] == 1 && output[index] == (index + 5) * (index + 5), "range result");
        }
        Check(jobs.GetStatistics().m_Accepted == (workers == 1 ? 0 : 5), "range count");

        std::vector<std::atomic<int>> edge(7);
        jobs.ParallelFor(limit - 7, limit, 4, [&](std::size_t index)
        {
            ++edge.at(index - (limit - 7));
        });
        for (const auto& count : edge)
        {
            Check(count == 1, "upper boundary");
        }
        const auto before = jobs.GetStatistics().m_Accepted;
        std::size_t calls = 0;
        jobs.ParallelFor(limit - 1, limit, limit, [&](std::size_t index)
        {
            Check(index == limit - 1, "single index");
            ++calls;
        });
        Check(calls == 1 && jobs.GetStatistics().m_Accepted == before, "single range");
        if (workers > 1)
        {
            // 区画数がvectorの上限を超える場合、投入前に失敗する。
            try
            {
                jobs.ParallelFor(0, limit, 1, [&](std::size_t) { ++calls; });
                Check(false, "oversized task list");
            }
            catch (const std::length_error&)
            {
                Check(calls == 1 && jobs.GetStatistics().m_Accepted == before, "oversized range admission");
            }
        }
        for (const auto grain : { 0u, 1u })
        {
            try
            {
                jobs.ParallelFor(1, grain == 0 ? 2 : 0, grain, [](std::size_t) {});
                Check(false, "invalid range accepted");
            }
            catch (const std::invalid_argument&)
            {
            }
        }
    }
}

void TestParallelFailures()
{
    JobSystem jobs(2);
    std::atomic<int> visited = 0;
    try
    {
        jobs.ParallelFor(0, 8, 1, [&](std::size_t index)
        {
            if (index == 0)
            {
                throw std::logic_error("range failure");
            }
            ++visited;
        });
        Check(false, "missing range failure");
    }
    catch (const std::logic_error& error)
    {
        Check(std::string_view(error.what()) == "range failure" && visited == 7, "exception drain");
    }

    std::promise<void> started;
    std::promise<void> release;
    auto gate = release.get_future();
    std::atomic<int> completed = 0;
    Raven::tests::g_EnqueuesBeforeFailure = 1;
    Raven::tests::g_FailEnqueue = true;
    auto partial = std::async(std::launch::async, [&]
    {
        jobs.ParallelFor(0, 8, 2, [&](std::size_t index)
        {
            if (index == 0)
            {
                started.set_value();
                gate.wait();
            }
            ++completed;
        });
    });
    started.get_future().wait();
    const bool isBlocked = partial.wait_for(std::chrono::milliseconds(10)) == std::future_status::timeout;
    release.set_value();
    try
    {
        partial.get();
        Check(false, "missing partial failure");
    }
    catch (const std::bad_alloc&)
    {
        Raven::tests::g_FailEnqueue = false;
        Check(isBlocked && completed == 2 && jobs.GetStatistics().m_Accepted == 9, "partial drain");
    }

    auto nested = jobs.Submit([&]
    {
        const auto caller = std::this_thread::get_id();
        int count = 0;
        jobs.ParallelFor(0, 10, 1, [&](std::size_t)
        {
            Check(std::this_thread::get_id() == caller, "nested thread");
            ++count;
        });
        return count;
    });
    Check(nested.get() == 10 && jobs.GetStatistics().m_Accepted == 10, "nested fallback");
    jobs.Stop();
    for (auto grain : { 1u, 8u })
    {
        bool rejected = false;
        try
        {
            jobs.ParallelFor(0, 8, grain, [&](std::size_t) { ++completed; });
        }
        catch (const std::runtime_error&)
        {
            rejected = true;
        }
        Check(rejected && completed == 2, "stopped pool");
    }
}

void MeasureParallelFor()
{
    using Clock = std::chrono::steady_clock;
    JobSystem jobs(2);
    constexpr std::size_t iterations = 1000;
    constexpr std::size_t count = 8;
    for (const auto grain : { 8u, 4u })
    {
        const auto before = jobs.GetStatistics().m_Accepted;
        std::atomic<std::size_t> total = 0;
        const auto start = Clock::now();
        for (std::size_t iteration = 0; iteration < iterations; ++iteration)
        {
            jobs.ParallelFor(0, count, grain, [&](std::size_t index) { total += index; });
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start);
        const auto submitted = jobs.GetStatistics().m_Accepted - before;
        Check(total == iterations * 28 && submitted == (grain == count ? 0 : 2 * iterations), "fast path");
        std::cout << "ParallelFor grain=" << grain << " accepted=" << submitted
            << " elapsed_us=" << elapsed.count() << '\n';
    }
}

void TestGroupsAndParallelFor()
{
    // 永久待機時はテストプロセスを失敗終了させ、CIで停止箇所を判別できるようにする。
    std::promise<void> done;
    auto completion = done.get_future();
    std::jthread watchdog([&]
    {
        if (completion.wait_for(std::chrono::seconds(30)) == std::future_status::timeout)
        {
            std::cerr << "JS05-JS08 timeout\n";
            std::abort();
        }
    });
    try
    {
        TestGroupRegistration();
        TestGroupCompletion();
        TestGroupStop();
        TestParallelRanges();
        TestParallelFailures();
        MeasureParallelFor();
    }
    catch (...)
    {
        done.set_value();
        throw;
    }
    done.set_value();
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
        TestGroupsAndParallelFor();
        Benchmark();
        std::cout << "JS01-JS08 passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
