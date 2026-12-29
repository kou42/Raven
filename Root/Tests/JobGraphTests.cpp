#include "Raven/Core/Jobs/Graph/JobGraphBuilder.h"
#include "Raven/Core/Jobs/Graph/JobGraphExecutor.h"
#include "Raven/Core/Jobs/JobSystem.h"

#include <algorithm>
#include <atomic>
#include <barrier>
#include <chrono>
#include <condition_variable>
#include <latch>
#include <limits>
#include <numeric>
#include <thread>
#include <cstdlib>
#include <future>
#include <new>
#include <iostream>
#include <memory>
#include <mutex>
#include <random>
#include <stdexcept>
#include <type_traits>
#include <utility>

// 独立テスト専用。Worker上でroot終了から次のJob開始までの通常のnewを計測する。
namespace
{
thread_local bool g_MeasureAllocations = false;
std::atomic<std::size_t> g_Allocations = 0;
}

void* operator new(std::size_t size)
{
    if (g_MeasureAllocations)
    {
        ++g_Allocations;
    }
    if (void* pMemory = std::malloc(std::max<std::size_t>(size, 1)))
    {
        return pMemory;
    }
    throw std::bad_alloc();
}

void operator delete(void* pMemory) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}

namespace Raven::tests
{
enum class FailurePoint { None, Job, Edge, Compile, Execute, Register };
FailurePoint g_FailurePoint = FailurePoint::None;

void BeforeGraphRegistration()
{
    if (g_FailurePoint == FailurePoint::Register)
    {
        throw std::bad_alloc();
    }
}

void BeforeExecutionAllocation()
{
    if (g_FailurePoint == FailurePoint::Execute)
    {
        throw std::bad_alloc();
    }
}

void BeforeJobRegistration()
{
    if (g_FailurePoint == FailurePoint::Job)
    {
        throw std::bad_alloc();
    }
}

void BeforeEdgeAppend()
{
    if (g_FailurePoint == FailurePoint::Edge)
    {
        throw std::bad_alloc();
    }
}

void BeforeGraphCompile()
{
    if (g_FailurePoint == FailurePoint::Compile)
    {
        throw std::bad_alloc();
    }
}
}

namespace
{
using Builder = Raven::JobGraphBuilder;
using Graph = Raven::CompiledJobGraph;
using Handle = Raven::JobGraphNodeHandle;
using Error = Raven::JobErrorCode;

static_assert(!std::is_copy_constructible_v<Builder>);
static_assert(!std::is_copy_constructible_v<Graph>);
static_assert(std::is_nothrow_move_constructible_v<Graph>);

void Check(bool passed, const char* message)
{
    if (passed == false)
    {
        throw std::runtime_error(message);
    }
}

template<typename TValue>
void CheckError(const Raven::JobResult<TValue>& result, Error expected)
{
    Check(!result.HasValue() && result.GetError().m_Code == expected, "unexpected error");
}

struct Edge
{
    std::size_t m_From;
    std::size_t m_To;
};

void VerifyGraph(std::size_t count, const std::vector<Edge>& edges)
{
    Builder builder;
    std::vector<Handle> handles;
    bool invoked = false;
    for (std::size_t index = 0; index < count; ++index)
    {
        auto name = std::to_string(index);
        auto added = builder.AddJob(name, [&] { invoked = true; });
        Check(added.HasValue(), "add job");
        handles.push_back(added.GetValue());
        name.clear();
    }

    // 入力から直接求めた期待値を使い、Graph側の作業領域や並べ替えを再利用しない。
    std::vector<std::size_t> degrees(count);
    std::vector<std::vector<std::size_t>> successors(count);
    for (const auto& edge : edges)
    {
        Check(builder.AddDependency(handles[edge.m_From], handles[edge.m_To]).HasValue(), "add edge");
        ++degrees[edge.m_To];
        successors[edge.m_From].push_back(edge.m_To);
    }
    std::vector<std::size_t> roots;
    for (std::size_t index = 0; index < count; ++index)
    {
        if (degrees[index] == 0)
        {
            roots.push_back(index);
        }
    }

    auto result = std::move(builder).Compile();
    Check(result.HasValue() && !invoked, "compile must not execute");
    auto graph = std::move(result).GetValue();
    Check(graph.GetJobCount() == count, "job count");
    Check(std::ranges::equal(graph.GetInitialInDegrees(), degrees), "initial degrees");
    Check(std::ranges::equal(graph.GetRoots(), roots), "roots");
    const auto order = graph.GetTopologicalOrder();
    Check(order.size() == count, "order size");
    std::vector<std::size_t> positions(count, count);
    for (std::size_t position = 0; position < count; ++position)
    {
        const auto index = order[position];
        Check(index < count && positions[index] == count, "order permutation");
        positions[index] = position;
        Check(graph.GetName(index) == std::to_string(index), "owned name");
        Check(std::ranges::equal(graph.GetSuccessors(index), successors[index]), "successors");
    }
    for (const auto& edge : edges)
    {
        Check(positions[edge.m_From] < positions[edge.m_To], "dependency order");
    }
    CheckError(std::move(builder).Compile(), Error::ConsumedBuilder);
}

void TestOwnership()
{
    std::weak_ptr<int> lifetime;
    {
        auto graph = [&]
        {
            Builder builder;
            auto value = std::make_shared<int>(42);
            lifetime = value;
            Check(builder.AddJob("owned", [value] { static_cast<void>(*value); }).HasValue(), "owned job");
            return std::move(builder).Compile().GetValue();
        }();
        Check(!lifetime.expired() && graph.GetName(0) == "owned", "graph lost callable");
        auto moved = std::move(graph);
        Check(!lifetime.expired() && moved.GetRoots().size() == 1, "graph move");
    }
    Check(lifetime.expired(), "callable lifetime");
}

void TestShapes()
{
    VerifyGraph(0, {});
    VerifyGraph(3, {});
    VerifyGraph(4, { {0, 1}, {1, 2}, {2, 3} });
    VerifyGraph(5, { {0, 1}, {0, 2}, {0, 3}, {1, 4}, {2, 4}, {3, 4} });
    VerifyGraph(4, { {0, 1}, {0, 2}, {1, 3}, {2, 3} });
    VerifyGraph(7, { {2, 0}, {5, 3}, {3, 4} });
    constexpr std::size_t depth = 20000;
    std::vector<Edge> chain;
    for (std::size_t index = 1; index < depth; ++index)
    {
        chain.push_back({ index - 1, index });
    }
    VerifyGraph(depth, chain);
}

void TestInvalidInput()
{
    Builder builder;
    Builder other;
    const auto first = builder.AddJob("first", [] {}).GetValue();
    const auto second = builder.AddJob("second", [] {}).GetValue();
    const auto foreign = other.AddJob("foreign", [] {}).GetValue();
    CheckError(builder.AddJob("empty", std::function<void()>{}), Error::InvalidCallable);
    CheckError(builder.AddDependency(first, first), Error::SelfDependency);
    CheckError(builder.AddDependency(first, foreign), Error::InvalidHandle);
    CheckError(builder.AddDependency({}, second), Error::InvalidHandle);
    auto stale = first;
    ++stale.m_Generation;
    CheckError(builder.AddDependency(stale, second), Error::InvalidHandle);
    auto invalid = first;
    invalid.m_Index = 2;
    CheckError(builder.AddDependency(first, invalid), Error::InvalidHandle);
    Check(builder.AddDependency(first, second).HasValue(), "valid dependency");
    CheckError(builder.AddDependency(first, second), Error::DuplicateDependency);
    auto result = std::move(builder).Compile();
    Check(result.HasValue() && result.GetValue().GetJobCount() == 2 &&
        result.GetValue().GetInitialInDegrees()[1] == 1, "rejected inputs changed graph");
    CheckError(builder.AddJob("consumed", [] {}), Error::ConsumedBuilder);
    CheckError(builder.AddDependency(first, second), Error::ConsumedBuilder);

    Builder cycle;
    const auto a = cycle.AddJob("a", [] {}).GetValue();
    const auto b = cycle.AddJob("b", [] {}).GetValue();
    const auto c = cycle.AddJob("c", [] {}).GetValue();
    Check(cycle.AddJob("isolated", [] {}).HasValue(), "isolated node");
    Check(cycle.AddDependency(a, b).HasValue() && cycle.AddDependency(b, c).HasValue() &&
        cycle.AddDependency(c, a).HasValue(), "cycle setup");
    const auto failed = std::move(cycle).Compile();
    CheckError(failed, Error::CycleDetected);
    const auto& detail = failed.GetError().m_GraphError;
    Check(detail.has_value() && detail->m_Status == Raven::graph::GraphStatus::CycleDetected, "cycle detail");
    try
    {
        failed.GetValue();
        Check(false, "partial graph exposed");
    }
    catch (const std::bad_variant_access&)
    {
    }
}

void TestAllocationFailures()
{
    using FailurePoint = Raven::tests::FailurePoint;
    Builder builder;
    const auto first = builder.AddJob("first", [] {}).GetValue();
    Raven::tests::g_FailurePoint = FailurePoint::Job;
    CheckError(builder.AddJob("lost", [] {}), Error::ResourceFailure);
    Raven::tests::g_FailurePoint = FailurePoint::None;
    const auto second = builder.AddJob("second", [] {}).GetValue();
    Check(second.m_Index == 1, "job rollback");
    Raven::tests::g_FailurePoint = FailurePoint::Edge;
    CheckError(builder.AddDependency(first, second), Error::ResourceFailure);
    Raven::tests::g_FailurePoint = FailurePoint::None;
    Check(builder.AddDependency(first, second).HasValue(), "edge rollback");
    auto result = std::move(builder).Compile();
    Check(result.HasValue() && result.GetValue().GetSuccessors(0).size() == 1, "edge count");

    Builder failed;
    Check(failed.AddJob("job", [] {}).HasValue(), "compile failure setup");
    Raven::tests::g_FailurePoint = FailurePoint::Compile;
    CheckError(std::move(failed).Compile(), Error::ResourceFailure);
    Raven::tests::g_FailurePoint = FailurePoint::None;
    CheckError(std::move(failed).Compile(), Error::ConsumedBuilder);
}

void TestRandomGraphs()
{
    std::mt19937 random(20261229);
    for (std::size_t count = 1; count <= 128; ++count)
    {
        std::vector<std::size_t> indices;
        for (std::size_t index = 0; index < count; ++index)
        {
            indices.push_back(index);
        }
        std::shuffle(indices.begin(), indices.end(), random);
        std::vector<Edge> edges;
        for (std::size_t from = 0; from < count; ++from)
        {
            for (std::size_t to = from + 1; to < count; ++to)
            {
                if (random() % 8 == 0)
                {
                    edges.push_back({ indices[from], indices[to] });
                }
            }
        }
        VerifyGraph(count, edges);
    }
}
using Executor = Raven::JobGraphExecutor;
using Run = Raven::JobGraphRunHandle;

Run Execute(Executor& executor, Builder& builder)
{
    auto graph = std::move(builder).Compile();
    Check(graph.HasValue(), "compile for execution");
    auto result = executor.Execute(std::move(graph.GetValue()));
    Check(result.HasValue(), "execute");
    return std::move(result).GetValue();
}

void CheckSummary(const Run& run, std::size_t completed, std::size_t failed, std::size_t skipped)
{
    Check(run.Valid() && run.Wait().HasValue() && run.IsReady(), "run completion");
    const auto summary = run.GetSummary().GetValue();
    Check(summary.m_Completed == completed && summary.m_Failed == failed && summary.m_Skipped == skipped,
        "terminal counts");
}

void TestExecution()
{
    for (auto workers : { 1u, 2u, 4u })
    {
        Raven::JobSystem jobs(workers);
        Executor executor(jobs);
        Builder builder;
        std::vector<int> values(7);
        std::vector<std::atomic<int>> visits(7);
        const auto add = [&](std::size_t index, std::vector<std::size_t> parents)
        {
            return builder.AddJob("node", [&, index, parents = std::move(parents)]
            {
                ++visits[index];
                values[index] = 1;
                for (const auto parent : parents)
                {
                    values[index] += values[parent];
                }
            }).GetValue();
        };
        const auto a = add(0, {});
        const auto b = add(1, {0});
        const auto c = add(2, {0});
        const auto d = add(3, {1, 2});
        const auto e = add(4, {3});
        const auto f = add(5, {});
        const auto g = add(6, {5});
        Check(builder.AddDependency(a, b).HasValue() && builder.AddDependency(a, c).HasValue() &&
            builder.AddDependency(b, d).HasValue() && builder.AddDependency(c, d).HasValue() &&
            builder.AddDependency(d, e).HasValue() && builder.AddDependency(f, g).HasValue(), "diamond");
        auto run = Execute(executor, builder);
        CheckSummary(run, 7, 0, 0);
        Check(run.RethrowIfFailed().HasValue(), "successful run");
        Check(values == std::vector<int>{1, 2, 2, 5, 6, 1, 2}, "predecessor visibility");
        for (const auto& count : visits)
        {
            Check(count == 1, "exactly once");
        }
        Check(jobs.Stop(), "execution stop");
        const auto stats = jobs.GetStatistics();
        Check(stats.m_Accepted == 7 && stats.m_Finished == 7 && stats.m_Active == 0 &&
            stats.m_Pending == 0, "pool counters");
    }
}

void TestFailures()
{
    Raven::JobSystem jobs(1);
    Executor executor(jobs);
    Builder builder;
    std::atomic<int> calls = 0;
    const auto low = builder.AddJob("low", [] { throw std::logic_error("lowest ID"); }).GetValue();
    const auto high = builder.AddJob("high", [] { throw std::runtime_error("first observed"); }).GetValue();
    const auto parent = builder.AddJob("parent", [&] { ++calls; }).GetValue();
    const auto merge = builder.AddJob("merge", [&] { ++calls; }).GetValue();
    Check(builder.AddDependency(parent, low).HasValue() && builder.AddDependency(low, merge).HasValue() &&
        builder.AddDependency(high, merge).HasValue(), "failure edges");
    auto run = Execute(executor, builder);
    CheckSummary(run, 1, 2, 1);
    Check(calls == 1, "independent branch");
    try
    {
        Check(run.RethrowIfFailed().HasValue(), "rethrow result");
        Check(false, "missing exception");
    }
    catch (const std::logic_error& error)
    {
        Check(std::string_view(error.what()) == "lowest ID", "exception order");
    }

    Builder chain;
    auto previous = chain.AddJob("failed", [] { throw std::runtime_error("root"); }).GetValue();
    constexpr std::size_t depth = 20000;
    for (std::size_t index = 0; index < depth; ++index)
    {
        auto next = chain.AddJob("skipped", [&] { ++calls; }).GetValue();
        Check(chain.AddDependency(previous, next).HasValue(), "skip chain");
        previous = next;
    }
    CheckSummary(Execute(executor, chain), 0, 1, depth);
    Check(calls == 1, "skipped callback");

    Builder roots;
    const auto first = roots.AddJob("first", [] { throw 1; }).GetValue();
    const auto second = roots.AddJob("second", [] { throw 2; }).GetValue();
    const auto child = roots.AddJob("child", [&] { ++calls; }).GetValue();
    Check(roots.AddDependency(first, child).HasValue() && roots.AddDependency(second, child).HasValue(),
        "all failed roots");
    CheckSummary(Execute(executor, roots), 0, 2, 1);
}

void TestAdmission()
{
    Run invalid;
    Check(!invalid.Valid() && !invalid.IsReady(), "invalid handle");
    CheckError(invalid.Wait(), Error::InvalidHandle);
    CheckError(invalid.GetSummary(), Error::InvalidHandle);
    CheckError(invalid.RethrowIfFailed(), Error::InvalidHandle);

    Raven::JobSystem jobs(2);
    Executor executor(jobs);
    Builder empty;
    auto run = Execute(executor, empty);
    Check(run.IsReady(), "empty graph not ready");
    CheckSummary(run, 0, 0, 0);
    std::atomic<int> calls = 0;
    Builder builder;
    Check(builder.AddJob("never", [&] { ++calls; }).HasValue(), "rejection setup");
    auto graph = std::move(builder).Compile().GetValue();
    Raven::tests::g_FailurePoint = Raven::tests::FailurePoint::Execute;
    CheckError(executor.Execute(std::move(graph)), Error::ResourceFailure);
    Raven::tests::g_FailurePoint = Raven::tests::FailurePoint::None;
    Raven::tests::g_FailurePoint = Raven::tests::FailurePoint::Register;
    CheckError(executor.Execute(std::move(graph)), Error::ResourceFailure);
    Raven::tests::g_FailurePoint = Raven::tests::FailurePoint::None;
    CheckError(executor.Execute(std::move(graph)), Error::InvalidGraph);
    Builder stopped;
    Check(stopped.AddJob("stopped", [&] { ++calls; }).HasValue(), "stopped setup");
    graph = std::move(stopped).Compile().GetValue();
    Check(jobs.Stop(), "admission stop");
    CheckError(executor.Execute(std::move(graph)), Error::RejectedStopping);
    CheckError(executor.Execute(std::move(graph)), Error::InvalidGraph);
    Check(calls == 0 && jobs.GetStatistics().m_Accepted == 0, "rejected graph executed");
}

void TestStopAndLifetime()
{
    Run retained;
    std::atomic<int> completed = 0;
    {
        Raven::JobSystem jobs(2);
        Executor executor(jobs);
        std::promise<void> release;
        auto gate = release.get_future().share();
        Builder builder;
        auto root = builder.AddJob("root", [gate] { gate.wait(); }).GetValue();
        auto child = builder.AddJob("child", [&] { ++completed; }).GetValue();
        Check(builder.AddDependency(root, child).HasValue(), "stop edge");
        retained = Execute(executor, builder);
        Check(!retained.IsReady(), "premature ready");
        CheckError(retained.GetSummary(), Error::NotReady);
        auto worker = jobs.Submit([&] { return retained.Wait(); });
        CheckError(worker.get(), Error::InvalidWorkerContext);
        auto rethrow = jobs.Submit([&] { return retained.RethrowIfFailed(); });
        CheckError(rethrow.get(), Error::InvalidWorkerContext);
        Builder detached;
        Check(detached.AddJob("detached", [&, gate] { gate.wait(); ++completed; }).HasValue(), "detached");
        {
            auto run = Execute(executor, detached);
            Check(run.Valid(), "detached handle");
        }
        std::jthread unblock([&]
        {
            while (!jobs.IsStopping())
            {
                std::this_thread::yield();
            }
            release.set_value();
        });
        Check(jobs.Stop(), "drain graph");
    }
    Check(completed == 2, "lost graph on stop");
    CheckSummary(retained, 2, 0, 0);
    Check(retained.RethrowIfFailed().HasValue(), "post-pool result");
}

void TestFairnessAndAllocation()
{
    Raven::JobSystem jobs(1);
    Executor executor(jobs);
    std::promise<void> release;
    auto gate = release.get_future().share();
    auto blocker = jobs.Submit([gate] { gate.wait(); });
    std::vector<int> order;
    order.reserve(4);
    Builder builder;
    auto root = builder.AddJob("root", [&]
    {
        order.push_back(1);
        g_MeasureAllocations = true;
    }).GetValue();
    auto next = builder.AddJob("next", [&]
    {
        g_MeasureAllocations = false;
        order.push_back(3);
    }).GetValue();
    Check(builder.AddDependency(root, next).HasValue(), "allocation edge");
    auto run = Execute(executor, builder);
    auto first = jobs.Submit([&] { order.push_back(2); });
    auto second = jobs.Submit([&] { order.push_back(4); });
    release.set_value();
    blocker.get();
    first.get();
    second.get();
    CheckSummary(run, 2, 0, 0);
    Check(order == std::vector<int>{1, 2, 3, 4}, "fairness and FIFO");
    Check(g_Allocations == 0, "allocation on successor path");
}

void CheckPoolDrained(const Raven::JobSystem& jobs, std::size_t expected)
{
    const auto stats = jobs.GetStatistics();
    Check(stats.m_Accepted == expected && stats.m_Started == expected && stats.m_Finished == expected &&
        stats.m_Active == 0 && stats.m_Pending == 0, "pool totals after join");
}

void CheckPoolSnapshot(const Raven::JobSystem& jobs)
{
    const auto stats = jobs.GetStatistics();
    Check(stats.m_Accepted == stats.m_Started + stats.m_Pending &&
        stats.m_Started == stats.m_Finished + stats.m_Active &&
        stats.m_Active <= jobs.GetWorkerCount(), "pool counters while running");
}

void TestConcurrentRuns()
{
    constexpr std::size_t producers = 8;
    constexpr std::size_t rounds = 32;
    Raven::JobSystem jobs(4);
    Executor executor(jobs);
    std::barrier start(producers);
    std::atomic<std::size_t> invoked = 0;
    std::atomic<std::size_t> ordinary = 0;
    std::vector<std::future<void>> submissions;
    for (std::size_t producer = 0; producer < producers; ++producer)
    {
        submissions.push_back(std::async(std::launch::async, [&, producer]
        {
            start.arrive_and_wait();
            std::vector<Run> runs;
            std::vector<std::future<void>> futures;
            for (std::size_t index = 0; index < rounds; ++index)
            {
                Builder builder;
                const bool shouldFail = (producer + index) % 2 == 0;
                const auto a = builder.AddJob("a", [&, shouldFail]
                {
                    ++invoked;
                    if (shouldFail)
                    {
                        throw std::runtime_error("injected");
                    }
                }).GetValue();
                const auto b = builder.AddJob("b", [&] { ++invoked; }).GetValue();
                const auto join = builder.AddJob("join", [&] { ++invoked; }).GetValue();
                Check(builder.AddDependency(a, join).HasValue() && builder.AddDependency(b, join).HasValue(),
                    "mixed dependencies");
                runs.push_back(Execute(executor, builder));
                futures.push_back(jobs.Submit([&] { ++ordinary; }));
                CheckPoolSnapshot(jobs);
            }
            for (std::size_t index = 0; index < rounds; ++index)
            {
                futures[index].get();
                if ((producer + index) % 2 == 0)
                {
                    CheckSummary(runs[index], 1, 1, 1);
                }
                else
                {
                    CheckSummary(runs[index], 3, 0, 0);
                }
            }
        }));
    }
    for (auto& submission : submissions)
    {
        submission.get();
    }
    Check(jobs.Stop(), "mixed stop");
    constexpr auto count = producers * rounds;
    Check(invoked == count * 5 / 2 && ordinary == count, "mixed execution counts");
    CheckPoolDrained(jobs, count * 7 / 2);
}

void TestShutdownRace()
{
    constexpr std::size_t producers = 8;
    constexpr std::size_t attempts = 16;
    Raven::JobSystem jobs(4);
    Executor executor(jobs);
    std::latch started(1);
    std::latch release(1);
    std::atomic<std::size_t> completed = 0;
    Builder blocked;
    auto root = blocked.AddJob("blocked", [&]
    {
        started.count_down();
        release.wait();
    }).GetValue();
    auto child = blocked.AddJob("successor", [&] { ++completed; }).GetValue();
    Check(blocked.AddDependency(root, child).HasValue(), "blocked dependency");
    auto run = Execute(executor, blocked);
    started.wait();
    const auto blockedStats = jobs.GetStatistics();
    Check(blockedStats.m_Active == 1 && blockedStats.m_Pending == 0 && blockedStats.m_Finished == 0,
        "blocked root and unpublished successor");

    // 同じrunを複数の外部スレッドから観測する。完了前は集計を取得できない。
    std::latch observing(4);
    std::vector<std::future<void>> waiters;
    for (int index = 0; index < 4; ++index)
    {
        waiters.push_back(std::async(std::launch::async, [&, run]
        {
            const bool isWaiting = !run.IsReady() && !run.GetSummary().HasValue();
            observing.count_down();
            Check(isWaiting, "premature completion");
            CheckSummary(run, 2, 0, 0);
        }));
    }
    observing.wait();

    std::barrier start(producers + 1);
    std::atomic<std::size_t> accepted = 0;
    std::atomic<std::size_t> rejected = 0;
    std::atomic<std::size_t> destroyed = 0;
    std::vector<std::future<void>> submissions;
    for (std::size_t index = 0; index < producers; ++index)
    {
        submissions.push_back(std::async(std::launch::async, [&]
        {
            for (std::size_t attempt = 0; attempt < attempts; ++attempt)
            {
                Builder builder;
                auto owned = std::shared_ptr<int>(new int(1), [&](int* pValue)
                {
                    delete pValue;
                    ++destroyed;
                });
                auto first = builder.AddJob("owned", [&, owned] { completed += *owned; }).GetValue();
                auto next = builder.AddJob("continued", [&] { ++completed; }).GetValue();
                Check(builder.AddDependency(first, next).HasValue(), "race edge");
                auto graph = std::move(builder).Compile().GetValue();
                if (attempt == 1)
                {
                    start.arrive_and_wait();
                }
                if (attempt + 1 == attempts)
                {
                    while (!jobs.IsStopping())
                    {
                        std::this_thread::yield();
                    }
                }
                auto result = executor.Execute(std::move(graph));
                if (result.HasValue())
                {
                    ++accepted;
                }
                else
                {
                    CheckError(result, Error::RejectedStopping);
                    ++rejected;
                }
                // 受付直後にhandleを破棄し、runが所有するデータの寿命を検証する。
            }
        }));
    }
    start.arrive_and_wait();
    std::jthread unblock([&]
    {
        while (!jobs.IsStopping())
        {
            std::this_thread::yield();
        }
        release.count_down();
    });
    Check(jobs.Stop(), "shutdown race");
    for (auto& submission : submissions)
    {
        submission.get();
    }
    for (auto& waiter : waiters)
    {
        waiter.get();
    }
    Check(accepted >= producers && rejected >= producers && accepted + rejected == producers * attempts,
        "admission counts");
    Check(completed == 1 + accepted * 2 && destroyed == producers * attempts, "lifetime counts");
    CheckPoolDrained(jobs, 2 + accepted * 2);
}

void TestReadyAllocationPressure()
{
    constexpr std::size_t width = 4096;
    Raven::JobSystem jobs(1);
    Executor executor(jobs);
    Builder builder;
    const auto root = builder.AddJob("root", [] { g_MeasureAllocations = true; }).GetValue();
    const auto join = builder.AddJob("join", [] { g_MeasureAllocations = false; }).GetValue();
    for (std::size_t index = 0; index < width; ++index)
    {
        const auto branch = builder.AddJob("branch", [] {}).GetValue();
        Check(builder.AddDependency(root, branch).HasValue() &&
            builder.AddDependency(branch, join).HasValue(), "allocation pressure edges");
    }
    g_Allocations = 0;
    CheckSummary(Execute(executor, builder), width + 2, 0, 0);
    Check(g_Allocations == 0, "allocation during fan-out and fan-in");
    Check(jobs.Stop(), "allocation pressure stop");
    CheckPoolDrained(jobs, width + 2);
}

void TestDeepExecution()
{
    constexpr std::size_t count = 100000;
    Raven::JobSystem jobs(4);
    Executor executor(jobs);
    std::vector<std::size_t> values(count);
    for (bool shouldFail : { false, true })
    {
        Builder builder;
        auto previous = builder.AddJob("root", [&]
        {
            if (shouldFail)
            {
                throw std::runtime_error("deep failure");
            }
            values[0] = 1;
        }).GetValue();
        for (std::size_t index = 1; index < count; ++index)
        {
            auto next = builder.AddJob("next", [&, index] { values[index] = values[index - 1] + 1; }).GetValue();
            Check(builder.AddDependency(previous, next).HasValue(), "deep edge");
            previous = next;
        }
        auto run = Execute(executor, builder);
        if (shouldFail)
        {
            CheckSummary(run, 0, 1, count - 1);
        }
        else
        {
            CheckSummary(run, count, 0, 0);
            Check(values.back() == count, "deep visibility");
            std::fill(values.begin(), values.end(), 0);
        }
    }
    Check(std::ranges::all_of(values, [](auto value) { return value == 0; }), "skipped chain ran");
    Check(jobs.Stop(), "deep stop");
    CheckPoolDrained(jobs, count + 1);
}

void VerifyScheduledDag(Executor& executor, const std::vector<std::size_t>& referenceOrder,
    const std::vector<Edge>& edges)
{
    const auto count = referenceOrder.size();
    std::vector<std::vector<std::size_t>> parents(count);
    for (const auto& edge : edges)
    {
        parents[edge.m_To].push_back(edge.m_From);
    }
    // 生成時の独立した順序で期待値を算出する。実行側のTopo順序やカウンタは使わない。
    std::vector<std::uint64_t> expected(count);
    for (const auto index : referenceOrder)
    {
        expected[index] = index + 1;
        for (const auto parent : parents[index])
        {
            expected[index] += expected[parent];
        }
    }

    Builder builder;
    std::vector<Handle> handles;
    std::vector<std::uint64_t> values(count);
    std::vector<std::atomic<int>> visits(count);
    for (std::size_t index = 0; index < count; ++index)
    {
        handles.push_back(builder.AddJob("vertex", [&, index]
        {
            if (++visits[index] != 1)
            {
                throw std::runtime_error("duplicate visit");
            }
            std::uint64_t value = index + 1;
            for (const auto parent : parents[index])
            {
                // 各頂点の出力は非atomic。先行完了による可視性だけに依存する。
                value += values[parent];
            }
            values[index] = value;
        }).GetValue());
    }
    for (const auto& edge : edges)
    {
        Check(builder.AddDependency(handles[edge.m_From], handles[edge.m_To]).HasValue(), "scheduled edge");
    }
    CheckSummary(Execute(executor, builder), count, 0, 0);
    Check(values == expected, "reference result");
    for (const auto& visit : visits)
    {
        Check(visit == 1, "scheduled visit count");
    }
}

void TestScheduledDags()
{
    constexpr std::size_t width = 4096;
    std::vector<std::size_t> order(width + 2);
    std::iota(order.begin(), order.end(), 0);
    std::vector<Edge> edges;
    for (std::size_t index = 1; index <= width; ++index)
    {
        edges.push_back({ 0, index });
        edges.push_back({ index, width + 1 });
    }
    for (auto workers : { 1u, 2u, 4u })
    {
        Raven::JobSystem jobs(workers);
        Executor executor(jobs);
        VerifyScheduledDag(executor, order, edges);
        std::mt19937 random(20261229);
        std::vector<std::size_t> permutation(512);
        std::iota(permutation.begin(), permutation.end(), 0);
        for (int trial = 0; trial < 16; ++trial)
        {
            std::shuffle(permutation.begin(), permutation.end(), random);
            std::vector<Edge> sparse;
            for (std::size_t from = 0; from < permutation.size(); ++from)
            {
                for (std::size_t to = from + 1; to < permutation.size(); ++to)
                {
                    if (random() % 128 == 0)
                    {
                        sparse.push_back({ permutation[from], permutation[to] });
                    }
                }
            }
            VerifyScheduledDag(executor, permutation, sparse);
        }
        Check(jobs.Stop(), "scheduled stop");
        CheckPoolDrained(jobs, width + 2 + 16 * permutation.size());
    }
}

// DG09: 同じGraphの再実行、処理の差し替え、run単位の記録。
struct ReusableDag
{
    std::vector<std::vector<std::size_t>> m_Parents;
    std::vector<std::uint64_t> m_Values;
    std::vector<int> m_Visits;
    std::vector<Handle> m_Handles;
    std::uint64_t m_Seed = 0;
    std::size_t m_FailedIndex = std::numeric_limits<std::size_t>::max();
};

Graph BuildReusableDag(ReusableDag& dag, std::size_t count)
{
    // 固定seedの疎DAG。辺は常に小さい添字から大きい添字へ向けるため、添字順で期待値を計算できる。
    std::mt19937 random(20261229);
    Builder builder;
    dag.m_Parents.assign(count, {});
    dag.m_Values.assign(count, 0);
    dag.m_Visits.assign(count, 0);
    for (std::size_t index = 0; index < count; ++index)
    {
        dag.m_Handles.push_back(builder.AddJob("node" + std::to_string(index), [&dag, index]
        {
            ++dag.m_Visits[index];
            if (index == dag.m_FailedIndex)
            {
                throw std::runtime_error("requested failure");
            }
            std::uint64_t value = dag.m_Seed + index;
            for (const auto parent : dag.m_Parents[index])
            {
                value += dag.m_Values[parent];
            }
            dag.m_Values[index] = value;
        }).GetValue());
        for (std::size_t parent = 0; parent < index; ++parent)
        {
            if (random() % 32 == 0)
            {
                dag.m_Parents[index].push_back(parent);
                Check(builder.AddDependency(dag.m_Handles[parent], dag.m_Handles[index]).HasValue(), "reusable edge");
            }
        }
    }
    return std::move(builder).Compile().GetValue();
}

struct ExpectedRun
{
    std::vector<Raven::JobGraphNodeStatus> m_Status;
    std::vector<std::uint64_t> m_Values;
    std::size_t m_Completed = 0;
    std::size_t m_Failed = 0;
    std::size_t m_Skipped = 0;
};

ExpectedRun CalculateExpected(const ReusableDag& dag)
{
    using Status = Raven::JobGraphNodeStatus;
    ExpectedRun expected;
    expected.m_Values.assign(dag.m_Parents.size(), 0);
    for (std::size_t index = 0; index < dag.m_Parents.size(); ++index)
    {
        std::uint64_t value = dag.m_Seed + index;
        bool isBlocked = false;
        for (const auto parent : dag.m_Parents[index])
        {
            value += expected.m_Values[parent];
            isBlocked = isBlocked || expected.m_Status[parent] != Status::Completed;
        }
        if (isBlocked)
        {
            expected.m_Status.push_back(Status::Skipped);
            ++expected.m_Skipped;
        }
        else if (index == dag.m_FailedIndex)
        {
            expected.m_Status.push_back(Status::Failed);
            ++expected.m_Failed;
        }
        else
        {
            expected.m_Status.push_back(Status::Completed);
            expected.m_Values[index] = value;
            ++expected.m_Completed;
        }
    }
    return expected;
}

void CheckProfile(const Raven::JobGraphProfile& profile, const ReusableDag& dag, const ExpectedRun& expected,
    std::size_t workers)
{
    using Status = Raven::JobGraphNodeStatus;
    struct Interval
    {
        std::chrono::nanoseconds m_Start;
        std::chrono::nanoseconds m_Finish;
    };
    std::vector<std::vector<Interval>> intervals(workers);
    std::size_t arcs = 0;
    Check(profile.m_Nodes.size() == dag.m_Parents.size() && profile.m_WorkerCount == workers, "profile size");
    for (std::size_t index = 0; index < profile.m_Nodes.size(); ++index)
    {
        const auto& node = profile.m_Nodes[index];
        arcs += dag.m_Parents[index].size();
        Check(node.m_Name == "node" + std::to_string(index) && node.m_Status == expected.m_Status[index],
            "profile status");
        if (node.m_Status == Status::Skipped)
        {
            Check(!node.m_WorkerIndex.has_value() && node.m_FinishedAt.count() == 0, "skipped profile");
            continue;
        }
        Check(node.m_WorkerIndex.has_value() && *node.m_WorkerIndex < workers, "profile worker");
        Check(node.m_ReadyAt.count() >= 0 && node.m_StartedAt >= node.m_ReadyAt &&
            node.m_FinishedAt >= node.m_StartedAt && profile.m_Makespan >= node.m_FinishedAt, "profile times");
        for (const auto parent : dag.m_Parents[index])
        {
            Check(node.m_ReadyAt >= profile.m_Nodes[parent].m_FinishedAt, "ready before predecessor");
            Check(std::ranges::count(profile.m_Nodes[parent].m_Successors, index) == 1, "profile successors");
        }
        intervals[*node.m_WorkerIndex].push_back({ node.m_StartedAt, node.m_FinishedAt });
    }
    Check(profile.m_ArcCount == arcs && profile.m_CompileTime.count() > 0, "profile totals");
    Check(profile.GetWorkerUtilization() >= 0.0 && profile.GetWorkerUtilization() <= 1.0, "profile utilization");
    // 一つのWorkerが同時に二つのJobを実行した記録になっていないことを確認する。
    for (auto& worker : intervals)
    {
        // 時計の分解能より短いJobは開始と終了が同時刻になる。同じ開始時刻では、長さ0の記録を先に並べる。
        std::ranges::sort(worker, {}, [](const Interval& interval)
        {
            return std::pair{ interval.m_Start, interval.m_Finish };
        });
        for (std::size_t index = 1; index < worker.size(); ++index)
        {
            Check(worker[index].m_Start >= worker[index - 1].m_Finish, "overlapping worker profile");
        }
    }
}

void TestRepeatedRuns()
{
    constexpr std::size_t count = 128;
    for (const std::size_t workers : { 1u, 2u, 4u })
    {
        Raven::JobSystem jobs(workers);
        Executor executor(jobs);
        ReusableDag dag;
        auto graph = BuildReusableDag(dag, count);
        std::size_t executed = 0;
        std::uint64_t previousRunId = 0;
        for (std::size_t frame = 0; frame < 120; ++frame)
        {
            // 成功と失敗、記録の有無、入力を交互に変え、前のrunの状態が残れば期待値と異なるようにする。
            dag.m_Seed = frame * 1000;
            dag.m_FailedIndex = frame % 3 == 1 ? frame % 16 : std::numeric_limits<std::size_t>::max();
            std::ranges::fill(dag.m_Values, 0);
            std::ranges::fill(dag.m_Visits, 0);
            const auto expected = CalculateExpected(dag);
            const bool isProfiled = frame / 3 % 2 == 0;
            auto run = executor.Execute(graph, { isProfiled }).GetValue();
            CheckSummary(run, expected.m_Completed, expected.m_Failed, expected.m_Skipped);
            Check(dag.m_Values == expected.m_Values, "reused graph result");
            for (std::size_t index = 0; index < count; ++index)
            {
                const int visits = expected.m_Status[index] == Raven::JobGraphNodeStatus::Skipped ? 0 : 1;
                Check(dag.m_Visits[index] == visits, "reused graph visits");
            }
            executed += expected.m_Completed + expected.m_Failed;
            if (expected.m_Failed == 0)
            {
                Check(run.RethrowIfFailed().HasValue(), "stale exception");
            }
            else
            {
                bool hasThrown = false;
                try
                {
                    static_cast<void>(run.RethrowIfFailed());
                }
                catch (const std::runtime_error&)
                {
                    hasThrown = true;
                }
                Check(hasThrown, "missing reused exception");
            }
            if (isProfiled)
            {
                const auto profile = run.GetProfile().GetValue();
                CheckProfile(profile, dag, expected, workers);
                Check(profile.m_RunId > previousRunId, "run ID");
                previousRunId = profile.m_RunId;
            }
            else
            {
                CheckError(run.GetProfile(), Error::ProfileNotCollected);
            }
        }
        Check(jobs.Stop(), "reuse stop");
        CheckPoolDrained(jobs, executed);
    }
}

void TestReuseContract()
{
    Raven::JobSystem jobs(2);
    Executor executor(jobs);
    std::latch started(1);
    std::latch release(1);
    int result = 0;
    Builder builder;
    const auto root = builder.AddJob("root", [&]
    {
        started.count_down();
        release.wait();
    }).GetValue();
    const auto child = builder.AddJob("child", [&] { result = 1; }).GetValue();
    Check(builder.AddDependency(root, child).HasValue(), "contract edge");
    auto graph = std::move(builder).Compile().GetValue();

    auto first = executor.Execute(graph, { true }).GetValue();
    started.wait();
    CheckError(first.GetProfile(), Error::NotReady);
    CheckError(executor.Execute(graph), Error::AlreadyRunning);
    CheckError(executor.Execute(std::move(graph)), Error::AlreadyRunning);
    CheckError(graph.Rebind(child, [] {}), Error::AlreadyRunning);
    Check(graph.GetJobCount() == 2, "busy graph consumed");
    release.count_down();
    CheckSummary(first, 2, 0, 0);
    Check(result == 1, "original binding");

    // 差し替えは次のrunから有効。別GraphのHandleと範囲外・別世代のHandleは拒否する。
    Builder other;
    const auto foreign = other.AddJob("foreign", [] {}).GetValue();
    auto stale = child;
    ++stale.m_Generation;
    auto outside = child;
    outside.m_Index = 2;
    CheckError(graph.Rebind(foreign, [] {}), Error::InvalidHandle);
    CheckError(graph.Rebind(stale, [] {}), Error::InvalidHandle);
    CheckError(graph.Rebind(outside, [] {}), Error::InvalidHandle);
    CheckError(graph.Rebind(child, nullptr), Error::InvalidCallable);
    auto input = std::make_shared<int>(42);
    std::weak_ptr<int> lifetime = input;
    Check(graph.Rebind(root, [] { throw std::runtime_error("second run"); }).HasValue(), "rebind root");
    auto second = executor.Execute(graph).GetValue();
    CheckSummary(second, 0, 1, 1);
    Check(graph.Rebind(root, [] {}).HasValue() &&
        graph.Rebind(child, [&result, input] { result = *input; }).HasValue(), "rebind context");
    input.reset();
    CheckSummary(executor.Execute(graph).GetValue(), 2, 0, 0);
    Check(result == 42 && !lifetime.expired(), "rebound result");

    // 以前のHandleは、同じGraphを再実行した後も自分のrunの結果を返す。
    CheckSummary(first, 2, 0, 0);
    CheckSummary(second, 0, 1, 1);
    Check(first.GetProfile().GetValue().m_Nodes[1].m_Status == Raven::JobGraphNodeStatus::Completed,
        "retained profile");

    // 受付前の失敗では消費せず、同じGraphを再実行できる。
    using FailurePoint = Raven::tests::FailurePoint;
    for (const auto point : { FailurePoint::Execute, FailurePoint::Register })
    {
        Raven::tests::g_FailurePoint = point;
        CheckError(executor.Execute(graph), Error::ResourceFailure);
        Raven::tests::g_FailurePoint = FailurePoint::None;
        CheckSummary(executor.Execute(graph).GetValue(), 2, 0, 0);
    }
    Check(jobs.Stop(), "contract stop");
    CheckError(executor.Execute(graph), Error::RejectedStopping);
    Raven::JobSystem replacement(1);
    CheckSummary(Executor(replacement).Execute(graph).GetValue(), 2, 0, 0);
    // 最後に一回限りの実行へ渡すと、完了までにcaptureを破棄する。
    auto last = Executor(replacement).Execute(std::move(graph)).GetValue();
    CheckSummary(last, 2, 0, 0);
    Check(lifetime.expired(), "consumed capture lifetime");
    CheckError(Executor(replacement).Execute(graph), Error::InvalidGraph);
    CheckError(graph.Rebind(child, [] {}), Error::InvalidGraph);

    Builder emptyBuilder;
    auto empty = std::move(emptyBuilder).Compile().GetValue();
    for (int run = 0; run < 2; ++run)
    {
        auto handle = Executor(replacement).Execute(empty, { true }).GetValue();
        CheckSummary(handle, 0, 0, 0);
        Check(handle.GetProfile().GetValue().m_Nodes.empty(), "empty profile");
    }
}

void TestReuseLifetime()
{
    Raven::JobSystem jobs(2);
    Executor executor(jobs);
    std::latch release(1);
    auto capture = std::make_shared<int>(7);
    std::weak_ptr<int> lifetime = capture;
    std::atomic<int> result = 0;
    Run run;
    {
        Builder builder;
        const auto root = builder.AddJob("root", [&] { release.wait(); }).GetValue();
        const auto child = builder.AddJob("child", [&result, capture] { result = *capture; }).GetValue();
        Check(builder.AddDependency(root, child).HasValue(), "lifetime edge");
        auto graph = std::move(builder).Compile().GetValue();
        run = executor.Execute(graph).GetValue();
    }
    capture.reset();
    Check(!lifetime.expired(), "running graph lost capture");
    release.count_down();
    CheckSummary(run, 2, 0, 0);
    Check(result == 7 && lifetime.expired(), "destroyed graph completion");

    // 複数スレッドが同じGraphを奪い合っても、同時に受け付けるrunは一つだけになる。
    std::atomic<int> active = 0;
    std::atomic<int> executed = 0;
    std::atomic<bool> hasOverlap = false;
    Builder builder;
    Check(builder.AddJob("exclusive", [&]
    {
        if (active.fetch_add(1) != 0)
        {
            hasOverlap = true;
        }
        ++executed;
        active.fetch_sub(1);
    }).HasValue(), "exclusive job");
    auto shared = std::move(builder).Compile().GetValue();
    std::barrier start(4);
    std::vector<std::future<int>> callers;
    for (int caller = 0; caller < 4; ++caller)
    {
        callers.push_back(std::async(std::launch::async, [&]
        {
            int accepted = 0;
            start.arrive_and_wait();
            for (int attempt = 0; attempt < 500; ++attempt)
            {
                auto admitted = executor.Execute(shared);
                if (admitted.HasValue())
                {
                    ++accepted;
                    Check(admitted.GetValue().Wait().HasValue(), "exclusive wait");
                }
                else
                {
                    CheckError(admitted, Error::AlreadyRunning);
                }
            }
            return accepted;
        }));
    }
    int accepted = 0;
    for (auto& caller : callers)
    {
        accepted += caller.get();
    }
    Check(!hasOverlap && accepted > 0 && accepted == executed, "exclusive reuse");
}

void TestProfileTimesAndExport()
{
    Raven::JobSystem jobs(1);
    Executor executor(jobs);
    constexpr auto duration = std::chrono::milliseconds(5);
    Builder builder;
    const auto first = builder.AddJob("first", [&] { std::this_thread::sleep_for(duration); }).GetValue();
    Check(builder.AddJob("second", [] {}).HasValue(), "independent root");
    const auto last = builder.AddJob("last", [] {}).GetValue();
    Check(builder.AddDependency(first, last).HasValue(), "timed edge");
    auto graph = std::move(builder).Compile().GetValue();
    auto run = executor.Execute(graph, { true }).GetValue();
    CheckSummary(run, 3, 0, 0);
    const auto profile = run.GetProfile().GetValue();
    // 1 Workerなので、2番目のrootはQueueで、後続は依存関係で最初のJobを待つ。
    Check(profile.m_Nodes[0].GetExecutionTime() >= duration &&
        profile.m_Nodes[1].GetQueueWait() >= duration &&
        profile.m_Nodes[2].GetDependencyWait() >= duration &&
        profile.GetTotalExecutionTime() >= duration, "separated wait times");

    Raven::JobGraphProfile sample;
    sample.m_RunId = 3;
    sample.m_ArcCount = 1;
    sample.m_WorkerCount = 2;
    sample.m_CompileTime = std::chrono::nanoseconds(10);
    sample.m_PrepareTime = std::chrono::nanoseconds(20);
    sample.m_Makespan = std::chrono::nanoseconds(100);
    sample.m_Nodes.resize(2);
    sample.m_Nodes[0].m_Name = "a\"\\\n";
    sample.m_Nodes[0].m_Successors = { 1 };
    sample.m_Nodes[0].m_Status = Raven::JobGraphNodeStatus::Failed;
    sample.m_Nodes[0].m_WorkerIndex = 1;
    sample.m_Nodes[0].m_ReadyAt = std::chrono::nanoseconds(5);
    sample.m_Nodes[0].m_StartedAt = std::chrono::nanoseconds(15);
    sample.m_Nodes[0].m_FinishedAt = std::chrono::nanoseconds(65);
    sample.m_Nodes[1].m_Name = "b";
    Check(sample.GetWorkerUtilization() == 0.25, "utilization value");
    Check(Raven::ToJson(sample) ==
        R"({"runId":3,"nodeCount":2,"arcCount":1,"workerCount":2,"compileNs":10,"prepareNs":20,"makespanNs":100,"nodes":[)"
        R"({"index":0,"name":"a\"\\\u000a","status":"Failed","worker":1,"readyNs":5,"startedNs":15,"finishedNs":65,"successors":[1]},)"
        R"({"index":1,"name":"b","status":"Skipped","worker":null,"readyNs":0,"startedNs":0,"finishedNs":0,"successors":[]}]})",
        "JSON export");
    Check(Raven::ToDot(sample) ==
        "digraph JobGraph {\n  node [shape=box, style=filled];\n"
        "  n0 [label=\"a\\\"\\\\ \\nFailed\\nworker 1\\nqueue 10 ns\\nrun 50 ns\", fillcolor=salmon];\n"
        "  n1 [label=\"b\\nSkipped\", fillcolor=lightgray];\n  n0 -> n1;\n}\n", "DOT export");
}

std::size_t MeasureWarmAllocations(Executor& executor, std::size_t count, bool isProfiled)
{
    Builder builder;
    for (std::size_t index = 0; index < count; ++index)
    {
        Check(builder.AddJob("allocation", [] {}).HasValue(), "allocation job");
    }
    auto graph = std::move(builder).Compile().GetValue();
    CheckSummary(executor.Execute(graph, { isProfiled }).GetValue(), count, 0, 0);
    const auto before = g_Allocations.load();
    g_MeasureAllocations = true;
    auto run = executor.Execute(graph, { isProfiled });
    g_MeasureAllocations = false;
    CheckSummary(run.GetValue(), count, 0, 0);
    return g_Allocations.load() - before;
}

void TestWarmAllocations()
{
    Raven::JobSystem jobs(1);
    Executor executor(jobs);
    // 作業領域を再利用するため、2回目以降の割当回数は頂点数に依存しない。
    const auto small = MeasureWarmAllocations(executor, 4, false);
    const auto profiled = MeasureWarmAllocations(executor, 4, true);
    Check(MeasureWarmAllocations(executor, 4096, false) == small, "warm allocation count");
    Check(MeasureWarmAllocations(executor, 4096, true) == profiled && profiled > small, "warm profile allocation");
}

// OPT01: 公開した件数に見合うWorkerを起こすことを、同時に実行しなければ進めないJobで検査する。
class Rendezvous
{
public:
    explicit Rendezvous(std::size_t expected)
        : m_Remaining(expected)
    {
    }

    // 起こし忘れがあるとWorkerが足りず、全員は揃わない。永久待機にせず、試験の失敗として報告する。
    void Arrive()
    {
        std::unique_lock<std::mutex> lock(m_Mutex);
        --m_Remaining;
        if (m_Remaining == 0)
        {
            m_Condition.notify_all();
            return;
        }
        const bool isComplete = m_Condition.wait_for(lock, std::chrono::seconds(20), [this] { return m_Remaining == 0; });
        Check(isComplete, "idle worker was not woken");
    }

private:
    std::mutex m_Mutex;
    std::condition_variable m_Condition;
    std::size_t m_Remaining;
};

void TestWorkerWakeup()
{
    constexpr std::size_t workers = 4;
    constexpr std::size_t repeats = 200;
    Raven::JobSystem jobs(workers);
    Executor executor(jobs);
    const auto addFan = [](Builder& builder, std::size_t count, const std::function<void()>& function)
    {
        const auto root = builder.AddJob("root", [] {}).GetValue();
        for (std::size_t index = 0; index < count; ++index)
        {
            const auto child = builder.AddJob("child", function).GetValue();
            Check(builder.AddDependency(root, child).HasValue(), "fan edge");
        }
    };
    for (std::size_t repeat = 0; repeat < repeats; ++repeat)
    {
        // rootsの公開で全Workerが動く。
        Rendezvous roots(workers);
        Builder independent;
        for (std::size_t index = 0; index < workers; ++index)
        {
            Check(independent.AddJob("root", [&] { roots.Arrive(); }).HasValue(), "independent root");
        }
        auto rootRun = Execute(executor, independent);
        Check(rootRun.RethrowIfFailed().HasValue(), "root wakeup");

        // 後続の公開では、公開したWorker自身と、起こした3 Workerが揃う。
        Rendezvous successors(workers);
        Builder fan;
        addFan(fan, workers, [&] { successors.Arrive(); });
        auto fanRun = Execute(executor, fan);
        Check(fanRun.RethrowIfFailed().HasValue(), "successor wakeup");

        // 通常Jobと二つのGraphを同時に投入しても、仕事を残したままWorkerが眠らない。
        Rendezvous mixed(workers);
        Builder first;
        Builder second;
        addFan(first, 1, [&] { mixed.Arrive(); });
        addFan(second, 2, [&] { mixed.Arrive(); });
        auto firstRun = Execute(executor, first);
        auto submitted = jobs.Submit([&] { mixed.Arrive(); });
        auto secondRun = Execute(executor, second);
        submitted.get();
        Check(firstRun.RethrowIfFailed().HasValue() && secondRun.RethrowIfFailed().HasValue(), "mixed wakeup");
    }

    // 停止開始後に公開した後続でも、待機中のWorkerを起こす。
    std::latch started(1);
    std::latch release(1);
    Rendezvous draining(workers);
    Builder builder;
    const auto root = builder.AddJob("root", [&]
    {
        started.count_down();
        release.wait();
    }).GetValue();
    for (std::size_t index = 0; index < workers; ++index)
    {
        const auto child = builder.AddJob("child", [&] { draining.Arrive(); }).GetValue();
        Check(builder.AddDependency(root, child).HasValue(), "draining edge");
    }
    auto run = Execute(executor, builder);
    started.wait();
    std::jthread unblock([&]
    {
        while (jobs.IsStopping() == false)
        {
            std::this_thread::yield();
        }
        release.count_down();
    });
    Check(jobs.Stop(), "wakeup stop");
    Check(run.RethrowIfFailed().HasValue(), "draining wakeup");
    CheckPoolDrained(jobs, repeats * (4 + 5 + 2 + 3 + 1) + 5);
}

// OPT02: WorkerはGraphのJobの終端処理のロックを、次の仕事の取得まで保持する。その間にユーザーのデストラクタを
// 動かすと、Poolを使うデストラクタが停止する。破棄中に別スレッドからロックを取れることを検査する。
class DestructionProbe
{
public:
    explicit DestructionProbe(Raven::JobSystem& jobs)
        : m_Jobs(jobs)
    {
    }

    // 所有権を共有するcaptureまたは例外が破棄されたとき、deleterで検査する。
    std::shared_ptr<int> Create()
    {
        return std::shared_ptr<int>(new int(0), [this](int* pValue)
        {
            delete pValue;
            auto pAcquired = std::make_shared<std::promise<void>>();
            auto acquired = pAcquired->get_future();
            // デストラクタ内でjoinするとロック保持時に戻れないため、スレッドは検査側が所有する。
            m_Threads.emplace_back([this, pAcquired]
            {
                m_Jobs.GetStatistics();
                pAcquired->set_value();
            });
            if (acquired.wait_for(std::chrono::seconds(5)) == std::future_status::ready &&
                m_Jobs.IsWorkerThread() == true)
            {
                ++m_UnlockedCount;
            }
        });
    }

    // Workerが1本のPoolを停止した後に呼ぶ。
    std::size_t GetUnlockedCount() const
    {
        return m_UnlockedCount;
    }

private:
    Raven::JobSystem& m_Jobs;
    std::size_t m_UnlockedCount = 0;
    std::vector<std::jthread> m_Threads;
};

struct ProbeError : std::runtime_error
{
    explicit ProbeError(std::shared_ptr<int> pProbe)
        : std::runtime_error("probe")
        , m_pProbe(std::move(pProbe))
    {
    }

    std::shared_ptr<int> m_pProbe;
};

void TestDestructionOutsideLock()
{
    Raven::JobSystem jobs(1);
    Executor executor(jobs);
    DestructionProbe probe(jobs);
    std::latch release(1);
    auto gate = jobs.Submit([&] { release.wait(); });

    // futureを先に手放し、captureをWorkerで破棄させる。Graphと交互に実行し、両方の経路を通す。
    constexpr std::size_t submittedCount = 3;
    for (std::size_t index = 0; index < submittedCount; ++index)
    {
        (void)jobs.Submit([pProbe = probe.Create()] {});
    }

    // 小さい番号の失敗を後に実行し、保存済みの例外を差し替える。最後の失敗は保存されずに破棄される。
    Builder builder;
    const auto first = builder.AddJob("first", [&] { throw ProbeError(nullptr); }).GetValue();
    Check(builder.AddJob("replaced", [&] { throw ProbeError(probe.Create()); }).HasValue(), "probe job");
    const auto between = builder.AddJob("between", [] {}).GetValue();
    const auto last = builder.AddJob("last", [&] { throw ProbeError(probe.Create()); }).GetValue();
    const auto tail = builder.AddJob("tail", [] {}).GetValue();
    Check(builder.AddDependency(between, first).HasValue() && builder.AddDependency(between, last).HasValue() &&
        builder.AddDependency(between, tail).HasValue(), "probe edge");
    auto run = Execute(executor, builder);
    (void)jobs.Submit([] {});
    release.count_down();
    gate.get();
    Check(run.Wait().HasValue(), "probe wait");
    const auto summary = run.GetSummary().GetValue();
    Check(summary.m_Failed == 3 && summary.m_Completed == 2, "probe summary");
    Check(jobs.Stop(), "probe stop");
    Check(probe.GetUnlockedCount() == submittedCount + 2, "user destruction under pool lock");
    CheckPoolDrained(jobs, 1 + submittedCount + 5 + 1);
}

}

int main()
{
    try
    {
        TestOwnership();
        TestShapes();
        TestInvalidInput();
        TestAllocationFailures();
        TestRandomGraphs();
        TestExecution();
        TestFailures();
        TestAdmission();
        TestStopAndLifetime();
        TestFairnessAndAllocation();
        std::cout << "DG01-DG06 passed" << std::endl;
        TestConcurrentRuns();
        TestShutdownRace();
        std::cout << "DG07 passed" << std::endl;
        TestReadyAllocationPressure();
        TestDeepExecution();
        TestScheduledDags();
        std::cout << "DG08 passed" << std::endl;
        TestRepeatedRuns();
        TestReuseContract();
        TestReuseLifetime();
        TestProfileTimesAndExport();
        TestWarmAllocations();
        std::cout << "DG09 passed" << std::endl;
        TestWorkerWakeup();
        std::cout << "OPT01 passed" << std::endl;
        TestDestructionOutsideLock();
        std::cout << "OPT02 passed" << std::endl;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
