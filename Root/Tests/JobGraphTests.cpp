#include "Raven/Core/Jobs/Graph/JobGraphBuilder.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <type_traits>

namespace Raven::tests
{
enum class FailurePoint { None, Job, Edge, Compile };
FailurePoint g_FailurePoint = FailurePoint::None;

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
        std::cout << "DG01-DG03 passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
