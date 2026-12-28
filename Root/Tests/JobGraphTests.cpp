#include "Raven/Core/Jobs/Graph/JobGraphBuilder.h"
#include "Raven/Core/Jobs/Graph/JobGraphExecutor.h"
#include "Raven/Core/Jobs/JobSystem.h"

#include <algorithm>
#include <atomic>
#include <barrier>
#include <latch>
#include <numeric>
#include <thread>
#include <cstdlib>
#include <future>
#include <new>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <type_traits>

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
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
