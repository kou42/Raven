// Graph Theory ロードマップ GT03（TopologicalSort / 閉路検出）のテストです。
// ビルド: Raven/Graph/Core/GraphResult.cpp と Raven/Graph/Core/AdjacencySnapshot.cpp を一緒にコンパイルしてリンクします。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
#include "Raven/Graph/Core/AdjacencySnapshot.h"
#include "Raven/Graph/Core/GraphConcept.h"
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include "Raven/Graph/Dependency/TopologicalSort.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <random>
#include <ranges>
#include <span>
#include <vector>
using namespace Raven::graph;

namespace
{
int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

template<class TValue>
bool FailsWith(const GraphResult<TValue>& result, GraphStatus status, std::uint64_t element)
{
    return result.HasValue() == false && result.GetStatus() == status && result.GetError().m_Element == element;
}

AdjacencySnapshot MakeGraph(GraphDirection direction, std::size_t vertexCount, const std::vector<AdjacencyEdge>& edges)
{
    GraphResult<AdjacencySnapshot> result = AdjacencySnapshot::CreateFromEdges(direction, vertexCount, edges);
    if (result.HasValue() == false)
    {
        std::printf("FAILED: test graph construction\n");
        ++g_FailureCount;
        return AdjacencySnapshot(direction);
    }
    return std::move(*result);
}

// 順序が [0, V) の順列で、位置配列と対応し、辺リストのすべての辺 u → v（並行辺・自己ループを含む）で u が v より先にあるかを確認します。
// アルゴリズムの出力とは独立に、入力の辺リストから直接判定します。
bool IsValidTopologicalOrder(std::size_t vertexCount, const std::vector<AdjacencyEdge>& edges, const TopologicalSortResult& result)
{
    if (result.m_Order.size() != vertexCount || result.m_Position.size() != vertexCount)
    {
        return false;
    }
    std::vector<std::size_t> position(vertexCount, TopologicalSortResult::NoPosition);
    for (std::size_t index = 0; index < vertexCount; ++index)
    {
        const VertexIndex vertex = result.m_Order[index];
        if (vertex >= vertexCount || position[vertex] != TopologicalSortResult::NoPosition)
        {
            return false;
        }
        position[vertex] = index;
    }
    if (position != result.m_Position)
    {
        return false;
    }
    for (const AdjacencyEdge& edge : edges)
    {
        if (position[edge.m_Source] >= position[edge.m_Target])
        {
            return false;
        }
    }
    return true;
}

// 独立参照: 推移閉包（Floyd–Warshall の到達版）で、ある頂点が長さ 1 以上の路で自分自身に戻れるか（= 閉路があるか）を判定します。
bool ReferenceHasCycle(std::size_t vertexCount, const std::vector<AdjacencyEdge>& edges)
{
    std::vector<std::uint8_t> reach(vertexCount * vertexCount, 0);
    for (const AdjacencyEdge& edge : edges)
    {
        reach[edge.m_Source * vertexCount + edge.m_Target] = 1;
    }
    for (std::size_t middle = 0; middle < vertexCount; ++middle)
    {
        for (std::size_t source = 0; source < vertexCount; ++source)
        {
            if (reach[source * vertexCount + middle] == 0)
            {
                continue;
            }
            for (std::size_t target = 0; target < vertexCount; ++target)
            {
                if (reach[middle * vertexCount + target] != 0)
                {
                    reach[source * vertexCount + target] = 1;
                }
            }
        }
    }
    for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (reach[vertex * vertexCount + vertex] != 0)
        {
            return true;
        }
    }
    return false;
}

// 独立参照: 全順列を試して、すべての辺を満たす順序が存在するかを判定します（小規模用）。
bool ReferenceHasOrderByBruteForce(std::size_t vertexCount, const std::vector<AdjacencyEdge>& edges)
{
    std::vector<VertexIndex> order(vertexCount);
    std::iota(order.begin(), order.end(), VertexIndex{0});
    std::vector<std::size_t> position(vertexCount);
    do
    {
        for (std::size_t index = 0; index < vertexCount; ++index)
        {
            position[order[index]] = index;
        }
        const bool isValid = std::ranges::all_of(edges, [&position](const AdjacencyEdge& edge)
        {
            return position[edge.m_Source] < position[edge.m_Target];
        });
        if (isValid == true)
        {
            return true;
        }
    }
    while (std::next_permutation(order.begin(), order.end()));
    return false;
}

// 頂点 1 の出隣接に範囲外の添字を返す、壊れた信頼済み有向 view です（0 → 1 → 7）。
class OutOfRangeDirectedView
{
public:
    std::size_t GetVertexCount() const noexcept
    {
        return 3;
    }

    GraphDirection GetDirection() const noexcept
    {
        return GraphDirection::Directed;
    }

    std::span<const VertexIndex> GetOutNeighbors(VertexIndex index) const
    {
        if (index == 0)
        {
            return std::span<const VertexIndex>(m_Arcs.data(), 1);
        }
        if (index == 1)
        {
            return std::span<const VertexIndex>(m_Arcs.data() + 1, 1);
        }
        return {};
    }

private:
    std::vector<VertexIndex> m_Arcs{1, 7};
};

// 呼出のたびに頂点 0 の隣接が増える、契約違反の view です（1 回目 0 → 1、2 回目 0 → 1, 1）。
// 入次数の巻き戻りを InvalidConnectivity で止めることを確認します。
class GrowingView
{
public:
    std::size_t GetVertexCount() const noexcept
    {
        return 2;
    }

    GraphDirection GetDirection() const noexcept
    {
        return GraphDirection::Directed;
    }

    std::span<const VertexIndex> GetOutNeighbors(VertexIndex index) const
    {
        if (index != 0)
        {
            return {};
        }
        ++m_CallCount;
        return std::span<const VertexIndex>(m_Arcs.data(), m_CallCount == 1 ? 1 : 2);
    }

private:
    mutable std::size_t m_CallCount = 0;
    std::vector<VertexIndex> m_Arcs{1, 1};
};

// 隣接を遅延評価の input range（views::transform）で返す有向の鎖です（v → v + 1）。span 以外の range を受け付けることを確認します。
class ChainRangeView
{
public:
    explicit ChainRangeView(std::size_t vertexCount) : m_VertexCount(vertexCount)
    {
    }

    std::size_t GetVertexCount() const noexcept
    {
        return m_VertexCount;
    }

    GraphDirection GetDirection() const noexcept
    {
        return GraphDirection::Directed;
    }

    auto GetOutNeighbors(VertexIndex index) const
    {
        const std::size_t end = index + 1 < m_VertexCount ? index + 1 : index;
        return std::views::iota(index, end) | std::views::transform([](VertexIndex value)
        {
            return static_cast<VertexIndex>(value + 1);
        });
    }

private:
    std::size_t m_VertexCount = 0;
};

static_assert(AdjacencyView<OutOfRangeDirectedView>);
static_assert(AdjacencyView<GrowingView>);
static_assert(AdjacencyView<ChainRangeView>);

// 固定 seed の DAG: 頂点の乱数順位を作り、順位の低い頂点から高い頂点へだけ辺を張ります（並行辺を含み得ます）。
std::vector<AdjacencyEdge> MakeRandomDagEdges(std::mt19937& random, std::size_t vertexCount, std::size_t edgeCount)
{
    std::vector<VertexIndex> rank(vertexCount);
    std::iota(rank.begin(), rank.end(), VertexIndex{0});
    std::shuffle(rank.begin(), rank.end(), random);
    std::uniform_int_distribution<std::size_t> pick(0, vertexCount - 1);
    std::vector<AdjacencyEdge> edges;
    for (std::size_t index = 0; index < edgeCount; ++index)
    {
        std::size_t first = pick(random);
        std::size_t second = pick(random);
        if (first == second)
        {
            continue;
        }
        if (first > second)
        {
            std::swap(first, second);
        }
        edges.push_back(AdjacencyEdge{rank[first], rank[second]});
    }
    return edges;
}

std::vector<AdjacencyEdge> MakeRandomEdges(std::mt19937& random, std::size_t vertexCount, std::size_t edgeCount)
{
    std::uniform_int_distribution<std::size_t> pick(0, vertexCount - 1);
    std::vector<AdjacencyEdge> edges;
    for (std::size_t index = 0; index < edgeCount; ++index)
    {
        const VertexIndex source = pick(random);
        const VertexIndex target = pick(random);
        edges.push_back(AdjacencyEdge{source, target});
    }
    return edges;
}
}

// 初期の入次数 0 の頂点が添字の昇順、以後 FIFO・隣接順であることを手計算の順序と比べます。複数 root と孤立頂点を含みます。
void TestHandComputedOrder()
{
    // 5 → 2, 5 → 0, 4 → 0, 4 → 1, 2 → 3, 3 → 1 / 6 孤立。
    // 入次数 0: 4, 5, 6（昇順）。4 を処理（0, 1 は残る）→ 5 を処理（2, 0 が 0 に）→ 6 → 2（3 が 0 に）→ 0 → 3（1 が 0 に）→ 1。
    const std::vector<AdjacencyEdge> edges{{5, 2}, {5, 0}, {4, 0}, {4, 1}, {2, 3}, {3, 1}};
    const AdjacencySnapshot graph = MakeGraph(GraphDirection::Directed, 7, edges);
    const GraphResult<TopologicalSortResult> result = TopologicalSort(graph);
    Check(result.HasValue() == true, "hand: success");
    if (result.HasValue() == false)
    {
        return;
    }
    Check(result->m_Order == std::vector<VertexIndex>{4, 5, 6, 2, 0, 3, 1}, "hand: Kahn order (ascending roots, FIFO, adjacency order)");
    Check(result->m_Position == std::vector<std::size_t>{4, 6, 3, 5, 0, 1, 2}, "hand: positions");
    Check(IsValidTopologicalOrder(7, edges, *result) == true, "hand: all edge constraints");
}

// 並行辺は入次数を本数分数えることを確認します（1 本としか数えないと 2 が 1 より先に出ます）。
void TestParallelEdges()
{
    // 0 → 2, 0 → 2, 0 → 1, 1 → 2: 2 の入次数は 3。0 の処理後も 1 が残るので順序は 0, 1, 2。
    const std::vector<AdjacencyEdge> edges{{0, 2}, {0, 2}, {0, 1}, {1, 2}};
    const AdjacencySnapshot graph = MakeGraph(GraphDirection::Directed, 3, edges);
    const GraphResult<TopologicalSortResult> result = TopologicalSort(graph);
    Check(result.HasValue() == true && result->m_Order == std::vector<VertexIndex>{0, 1, 2}, "parallel: counted individually");
    Check(result.HasValue() == true && IsValidTopologicalOrder(3, edges, *result) == true, "parallel: all edge constraints");

    // 同じ 2 頂点間の 3 重辺だけの graph。
    const std::vector<AdjacencyEdge> triple{{1, 0}, {1, 0}, {1, 0}};
    const AdjacencySnapshot tripleGraph = MakeGraph(GraphDirection::Directed, 2, triple);
    const GraphResult<TopologicalSortResult> tripleResult = TopologicalSort(tripleGraph);
    Check(tripleResult.HasValue() == true && tripleResult->m_Order == std::vector<VertexIndex>{1, 0}, "parallel: triple edge");

    // 並行辺だけで閉路にはなりません。逆向きの辺が 1 本あれば閉路です。
    const std::vector<AdjacencyEdge> backEdge{{1, 0}, {1, 0}, {0, 1}};
    const AdjacencySnapshot backGraph = MakeGraph(GraphDirection::Directed, 2, backEdge);
    Check(FailsWith(TopologicalSort(backGraph), GraphStatus::CycleDetected, GraphError::NoElement), "parallel: two-cycle with parallel edges");
}

void TestCycles()
{
    const AdjacencySnapshot selfLoop = MakeGraph(GraphDirection::Directed, 1, {{0, 0}});
    Check(FailsWith(TopologicalSort(selfLoop), GraphStatus::CycleDetected, GraphError::NoElement), "cycle: single self-loop");

    // DAG の途中に自己ループが 1 つあるだけでも閉路です。
    const AdjacencySnapshot selfLoopInDag = MakeGraph(GraphDirection::Directed, 4, {{0, 1}, {1, 2}, {2, 2}, {2, 3}});
    Check(FailsWith(TopologicalSort(selfLoopInDag), GraphStatus::CycleDetected, GraphError::NoElement), "cycle: self-loop inside DAG");

    // root から到達できる閉路（0 → 1 → 2 → 1）と、閉路から出る尾（2 → 3）。
    const AdjacencySnapshot reachable = MakeGraph(GraphDirection::Directed, 4, {{0, 1}, {1, 2}, {2, 1}, {2, 3}});
    Check(FailsWith(TopologicalSort(reachable), GraphStatus::CycleDetected, GraphError::NoElement), "cycle: reachable from root");

    // どの root からも到達できない閉路（3 → 4 → 5 → 3）と、無関係な DAG 部分。
    const AdjacencySnapshot isolatedCycle = MakeGraph(GraphDirection::Directed, 6, {{0, 1}, {1, 2}, {3, 4}, {4, 5}, {5, 3}});
    Check(FailsWith(TopologicalSort(isolatedCycle), GraphStatus::CycleDetected, GraphError::NoElement), "cycle: unreachable from roots");

    // 入次数 0 の頂点がない（全頂点が閉路上）。
    const AdjacencySnapshot ring = MakeGraph(GraphDirection::Directed, 3, {{0, 1}, {1, 2}, {2, 0}});
    Check(FailsWith(TopologicalSort(ring), GraphStatus::CycleDetected, GraphError::NoElement), "cycle: no zero in-degree vertex");
}

void TestEmptyAndInvalid()
{
    const AdjacencySnapshot empty(GraphDirection::Directed);
    const GraphResult<TopologicalSortResult> emptyResult = TopologicalSort(empty);
    Check(emptyResult.HasValue() == true && emptyResult->m_Order.empty() == true && emptyResult->m_Position.empty() == true, "empty: empty order is success");

    const AdjacencySnapshot isolated = MakeGraph(GraphDirection::Directed, 4, {});
    const GraphResult<TopologicalSortResult> isolatedResult = TopologicalSort(isolated);
    Check(isolatedResult.HasValue() == true && isolatedResult->m_Order == std::vector<VertexIndex>{0, 1, 2, 3}, "isolated: index order");

    const AdjacencySnapshot undirected = MakeGraph(GraphDirection::Undirected, 3, {{0, 1}});
    Check(FailsWith(TopologicalSort(undirected), GraphStatus::InvalidDirection, GraphError::NoElement), "invalid: undirected view rejected");
    const AdjacencySnapshot undirectedEmpty(GraphDirection::Undirected);
    Check(FailsWith(TopologicalSort(undirectedEmpty), GraphStatus::InvalidDirection, GraphError::NoElement), "invalid: undirected empty view rejected");

    const OutOfRangeDirectedView broken;
    Check(FailsWith(TopologicalSort(broken), GraphStatus::InvalidVertex, 1), "invalid: out-of-range neighbor");

    const GrowingView growing;
    Check(FailsWith(TopologicalSort(growing), GraphStatus::InvalidConnectivity, 0), "invalid: inconsistent enumeration does not wrap in-degree");

    // 結果と作業領域を再利用する overload は、失敗時に結果を空にします。
    TopologicalSortResult reused;
    TopologicalSortWorkspace workspace;
    const std::vector<AdjacencyEdge> dagEdges{{2, 1}, {1, 0}};
    const AdjacencySnapshot dag = MakeGraph(GraphDirection::Directed, 3, dagEdges);
    Check(TopologicalSort(dag, reused, workspace).HasValue() == true && reused.m_Order == std::vector<VertexIndex>{2, 1, 0}, "reuse: first call");
    const AdjacencySnapshot ring = MakeGraph(GraphDirection::Directed, 2, {{0, 1}, {1, 0}});
    Check(FailsWith(TopologicalSort(ring, reused, workspace), GraphStatus::CycleDetected, GraphError::NoElement), "reuse: cycle failure");
    Check(reused.m_Order.empty() == true && reused.m_Position.empty() == true, "reuse: cycle failure clears result");
    Check(TopologicalSort(dag, reused, workspace).HasValue() == true && IsValidTopologicalOrder(3, dagEdges, reused) == true, "reuse: success after failure");
    Check(FailsWith(TopologicalSort(undirected, reused, workspace), GraphStatus::InvalidDirection, GraphError::NoElement), "reuse: direction failure");
    Check(reused.m_Order.empty() == true && reused.m_Position.empty() == true, "reuse: direction failure clears result");
    Check(TopologicalSort(dag, reused, workspace).HasValue() == true, "reuse: success again");
    Check(FailsWith(TopologicalSort(broken, reused, workspace), GraphStatus::InvalidVertex, 1), "reuse: out-of-range failure");
    Check(reused.m_Order.empty() == true && reused.m_Position.empty() == true, "reuse: out-of-range failure clears result");
}

// 深い鎖（再帰しないこと）、span 以外の range、星、密 DAG。
void TestLargeShapes()
{
    constexpr std::size_t chainCount = 1000000;
    // 辺を v → v - 1 で張ると、順序は添字の降順になります。
    std::vector<AdjacencyEdge> chain;
    chain.reserve(chainCount - 1);
    for (VertexIndex vertex = chainCount - 1; vertex > 0; --vertex)
    {
        chain.push_back(AdjacencyEdge{vertex, vertex - 1});
    }
    const AdjacencySnapshot chainGraph = MakeGraph(GraphDirection::Directed, chainCount, chain);
    const GraphResult<TopologicalSortResult> chainResult = TopologicalSort(chainGraph);
    Check(chainResult.HasValue() == true && chainResult->m_Order.front() == chainCount - 1 && chainResult->m_Order.back() == 0, "chain: descending order");
    Check(chainResult.HasValue() == true && IsValidTopologicalOrder(chainCount, chain, *chainResult) == true, "chain: all edge constraints");

    // 鎖の末尾から先頭へ 1 本戻すと閉路です。
    chain.push_back(AdjacencyEdge{0, chainCount - 1});
    const AdjacencySnapshot chainCycle = MakeGraph(GraphDirection::Directed, chainCount, chain);
    Check(FailsWith(TopologicalSort(chainCycle), GraphStatus::CycleDetected, GraphError::NoElement), "chain: long cycle");

    const ChainRangeView rangeChain(chainCount);
    const GraphResult<TopologicalSortResult> rangeResult = TopologicalSort(rangeChain);
    bool isIdentity = rangeResult.HasValue() == true && rangeResult->m_Order.size() == chainCount;
    for (std::size_t index = 0; isIdentity == true && index < chainCount; ++index)
    {
        isIdentity = rangeResult->m_Order[index] == index;
    }
    Check(isIdentity == true, "range view: lazy input range chain");

    // 星: 中心 5000 から全葉へ。中心は最大添字でも先頭に来ます。
    std::vector<AdjacencyEdge> star;
    for (VertexIndex leaf = 0; leaf < 5000; ++leaf)
    {
        star.push_back(AdjacencyEdge{5000, leaf});
    }
    const AdjacencySnapshot starGraph = MakeGraph(GraphDirection::Directed, 5001, star);
    const GraphResult<TopologicalSortResult> starResult = TopologicalSort(starGraph);
    Check(starResult.HasValue() == true && starResult->m_Order.front() == 5000 && IsValidTopologicalOrder(5001, star, *starResult) == true, "star: center first");

    // 密 DAG: 添字の大きい頂点から小さい頂点へ全対を 2 重に張ります（順序は降順に一意）。
    std::vector<AdjacencyEdge> dense;
    for (VertexIndex source = 0; source < 60; ++source)
    {
        for (VertexIndex target = 0; target < source; ++target)
        {
            dense.push_back(AdjacencyEdge{source, target});
            dense.push_back(AdjacencyEdge{source, target});
        }
    }
    const AdjacencySnapshot denseGraph = MakeGraph(GraphDirection::Directed, 60, dense);
    const GraphResult<TopologicalSortResult> denseResult = TopologicalSort(denseGraph);
    std::vector<VertexIndex> descending(60);
    std::iota(descending.rbegin(), descending.rend(), VertexIndex{0});
    Check(denseResult.HasValue() == true && denseResult->m_Order == descending, "dense: unique order with parallel edges");
}

// 3 頂点・4 頂点の全有向 graph（自己ループを含む全 arc の有無）を、全順列の参照と照合します。
void TestExhaustiveSmall()
{
    int mismatch = 0;
    std::size_t graphCount = 0;
    TopologicalSortResult reused;
    TopologicalSortWorkspace workspace;
    for (std::size_t vertexCount = 1; vertexCount <= 4; ++vertexCount)
    {
        const std::size_t arcSlotCount = vertexCount * vertexCount;
        for (std::uint32_t mask = 0; mask < (std::uint32_t{1} << arcSlotCount); ++mask)
        {
            std::vector<AdjacencyEdge> edges;
            for (std::size_t slot = 0; slot < arcSlotCount; ++slot)
            {
                if (((mask >> slot) & 1u) != 0)
                {
                    edges.push_back(AdjacencyEdge{slot / vertexCount, slot % vertexCount});
                }
            }
            const AdjacencySnapshot graph = MakeGraph(GraphDirection::Directed, vertexCount, edges);
            const bool hasOrder = ReferenceHasOrderByBruteForce(vertexCount, edges);
            const GraphResult<void> status = TopologicalSort(graph, reused, workspace);
            ++graphCount;
            if (hasOrder == true)
            {
                if (status.HasValue() == false || IsValidTopologicalOrder(vertexCount, edges, reused) == false)
                {
                    ++mismatch;
                }
            }
            else if (FailsWith(status, GraphStatus::CycleDetected, GraphError::NoElement) == false || reused.m_Order.empty() == false)
            {
                ++mismatch;
            }
        }
    }
    Check(graphCount == 2 + 16 + 512 + 65536, "exhaustive: graph count");
    Check(mismatch == 0, "exhaustive: matches brute-force reference (V <= 4)");
}

// 固定 seed の乱数 DAG・一般 graph を参照と照合し、頂点番号の付け替えと辺の入力順の入れ替えで DAG 判定が変わらないことを確認します。
void TestRandomAndPermutation()
{
    std::mt19937 random(20261215u);
    TopologicalSortResult reused;
    TopologicalSortWorkspace workspace;
    int dagMismatch = 0;
    int generalMismatch = 0;
    int permutationMismatch = 0;
    int cycleCount = 0;
    int acyclicCount = 0;
    for (int trial = 0; trial < 300; ++trial)
    {
        const std::size_t vertexCount = 1 + random() % 80;
        const std::vector<AdjacencyEdge> dagEdges = MakeRandomDagEdges(random, vertexCount, random() % (3 * vertexCount + 1));
        const AdjacencySnapshot dag = MakeGraph(GraphDirection::Directed, vertexCount, dagEdges);
        if (TopologicalSort(dag, reused, workspace).HasValue() == false || IsValidTopologicalOrder(vertexCount, dagEdges, reused) == false)
        {
            ++dagMismatch;
        }
        const GraphResult<TopologicalSortResult> fresh = TopologicalSort(dag);
        if (fresh.HasValue() == false || fresh->m_Order != reused.m_Order)
        {
            ++dagMismatch;
        }

        // 一般の乱数 graph（自己ループ・並行辺・閉路を含み得る）は推移閉包の参照と DAG 判定を比べます。
        const std::size_t generalCount = 1 + random() % 40;
        const std::vector<AdjacencyEdge> edges = MakeRandomEdges(random, generalCount, random() % (2 * generalCount + 1));
        const AdjacencySnapshot graph = MakeGraph(GraphDirection::Directed, generalCount, edges);
        const bool hasCycle = ReferenceHasCycle(generalCount, edges);
        const GraphResult<TopologicalSortResult> result = TopologicalSort(graph);
        if (hasCycle == true)
        {
            ++cycleCount;
            if (FailsWith(result, GraphStatus::CycleDetected, GraphError::NoElement) == false)
            {
                ++generalMismatch;
            }
        }
        else
        {
            ++acyclicCount;
            if (result.HasValue() == false || IsValidTopologicalOrder(generalCount, edges, *result) == false)
            {
                ++generalMismatch;
            }
        }

        // 付け替え: 頂点番号を乱数順列で写し、辺の入力順も入れ替えます。順序の一致は要求せず、DAG 判定と順序制約だけを確認します。
        std::vector<VertexIndex> permutation(generalCount);
        std::iota(permutation.begin(), permutation.end(), VertexIndex{0});
        std::shuffle(permutation.begin(), permutation.end(), random);
        std::vector<AdjacencyEdge> permutedEdges;
        for (const AdjacencyEdge& edge : edges)
        {
            permutedEdges.push_back(AdjacencyEdge{permutation[edge.m_Source], permutation[edge.m_Target]});
        }
        std::shuffle(permutedEdges.begin(), permutedEdges.end(), random);
        const AdjacencySnapshot permutedGraph = MakeGraph(GraphDirection::Directed, generalCount, permutedEdges);
        const GraphResult<TopologicalSortResult> permuted = TopologicalSort(permutedGraph);
        if (permuted.HasValue() != result.HasValue())
        {
            ++permutationMismatch;
        }
        else if (permuted.HasValue() == true && IsValidTopologicalOrder(generalCount, permutedEdges, *permuted) == false)
        {
            ++permutationMismatch;
        }
    }
    Check(dagMismatch == 0, "random DAG: valid order and deterministic");
    Check(generalMismatch == 0, "random graph: matches transitive-closure reference");
    Check(permutationMismatch == 0, "permutation: DAG decision corresponds");
    // 参照との照合が両方の場合を実際に含んでいることを確認します（seed 固定）。
    Check(cycleCount > 0 && acyclicCount > 0, "random graph: both cyclic and acyclic cases exercised");
}

int main()
{
    TestHandComputedOrder();
    TestParallelEdges();
    TestCycles();
    TestEmptyAndInvalid();
    TestLargeShapes();
    TestExhaustiveSmall();
    TestRandomAndPermutation();
    if (g_FailureCount != 0)
    {
        std::printf("GraphDependencyTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("GraphDependencyTests: all passed\n");
    return 0;
}
