// Graph Theory ロードマップ GT02（BreadthFirstSearch / DepthFirstSearch）のテストです。
// ビルド: Raven/Graph/Core/GraphResult.cpp と Raven/Graph/Core/AdjacencySnapshot.cpp を一緒にコンパイルしてリンクします。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
#include "Raven/Graph/Core/AdjacencySnapshot.h"
#include "Raven/Graph/Core/GraphConcept.h"
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include "Raven/Graph/Traversal/BreadthFirstSearch.h"
#include "Raven/Graph/Traversal/DepthFirstSearch.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <limits>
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

// ---------------------------------------------------------------------------------------------------------------------
// 独立参照: 辺リストから直接、Floyd–Warshall（全頂点対の最短 arc 数）で距離を求めます。探索アルゴリズムを使いません。
// ---------------------------------------------------------------------------------------------------------------------
constexpr std::size_t ReferenceInfinity = std::numeric_limits<std::size_t>::max();

std::vector<std::vector<std::size_t>> ReferenceDistances(GraphDirection direction, std::size_t vertexCount, const std::vector<AdjacencyEdge>& edges)
{
    std::vector<std::vector<std::size_t>> distance(vertexCount, std::vector<std::size_t>(vertexCount, ReferenceInfinity));
    for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        distance[vertex][vertex] = 0;
    }
    for (const AdjacencyEdge& edge : edges)
    {
        if (edge.m_Source != edge.m_Target)
        {
            distance[edge.m_Source][edge.m_Target] = 1;
            if (direction == GraphDirection::Undirected)
            {
                distance[edge.m_Target][edge.m_Source] = 1;
            }
        }
    }
    for (std::size_t middle = 0; middle < vertexCount; ++middle)
    {
        for (std::size_t from = 0; from < vertexCount; ++from)
        {
            if (distance[from][middle] == ReferenceInfinity)
            {
                continue;
            }
            for (std::size_t to = 0; to < vertexCount; ++to)
            {
                if (distance[middle][to] == ReferenceInfinity)
                {
                    continue;
                }
                const std::size_t candidate = distance[from][middle] + distance[middle][to];
                if (candidate < distance[from][to])
                {
                    distance[from][to] = candidate;
                }
            }
        }
    }
    return distance;
}

// arc source → target が辺リストに存在するかを返します（無向では逆向きも含めます）。
bool HasArc(GraphDirection direction, const std::vector<AdjacencyEdge>& edges, VertexIndex source, VertexIndex target)
{
    for (const AdjacencyEdge& edge : edges)
    {
        if (edge.m_Source == source && edge.m_Target == target)
        {
            return true;
        }
        if (direction == GraphDirection::Undirected && edge.m_Source == target && edge.m_Target == source)
        {
            return true;
        }
    }
    return false;
}

// 到達順が「到達頂点の重複のない列」で、位置の表と一致するかを確認します。
bool IsOrderConsistent(std::span<const VertexIndex> order, std::size_t vertexCount, const std::vector<bool>& isReached)
{
    std::vector<bool> isSeen(vertexCount, false);
    std::size_t reachedCount = 0;
    for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (isReached[vertex] == true)
        {
            ++reachedCount;
        }
    }
    if (order.size() != reachedCount)
    {
        return false;
    }
    for (const VertexIndex vertex : order)
    {
        if (vertex >= vertexCount || isSeen[vertex] == true || isReached[vertex] == false)
        {
            return false;
        }
        isSeen[vertex] = true;
    }
    return true;
}

// BFS の結果を独立参照と照合します。
bool VerifyBreadthFirstSearch(GraphDirection direction, std::size_t vertexCount, const std::vector<AdjacencyEdge>& edges, const std::vector<std::vector<std::size_t>>& reference, VertexIndex start, const BreadthFirstSearchResult& result)
{
    if (result.m_Start != start || result.m_Parent.size() != vertexCount || result.m_Distance.size() != vertexCount)
    {
        return false;
    }
    if (result.m_Order.empty() == true || result.m_Order.front() != start)
    {
        return false;
    }
    std::vector<bool> isReached(vertexCount, false);
    for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        const std::size_t expected = reference[start][vertex];
        const std::size_t actual = result.m_Distance[vertex] == BreadthFirstSearchResult::Unreached ? ReferenceInfinity : result.m_Distance[vertex];
        if (expected != actual)
        {
            return false;
        }
        isReached[vertex] = result.IsReached(vertex);
        // 親: 開始頂点・未到達は NoParent。それ以外は距離が 1 小さく、親 → 子の arc が存在します。
        const VertexIndex parent = result.m_Parent[vertex];
        if (vertex == start || isReached[vertex] == false)
        {
            if (parent != BreadthFirstSearchResult::NoParent)
            {
                return false;
            }
            continue;
        }
        if (parent >= vertexCount || result.m_Distance[parent] + 1 != result.m_Distance[vertex] || HasArc(direction, edges, parent, vertex) == false)
        {
            return false;
        }
    }
    if (IsOrderConsistent(result.m_Order, vertexCount, isReached) == false)
    {
        return false;
    }
    // FIFO なので到達順の距離は単調非減少です。
    for (std::size_t position = 1; position < result.m_Order.size(); ++position)
    {
        if (result.m_Distance[result.m_Order[position - 1]] > result.m_Distance[result.m_Order[position]])
        {
            return false;
        }
    }
    return true;
}

// DFS の結果を独立参照（到達集合）と照合します。木の形は再帰 DFS と一致しないため、親の妥当性で確認します。
bool VerifyDepthFirstSearch(GraphDirection direction, std::size_t vertexCount, const std::vector<AdjacencyEdge>& edges, const std::vector<std::vector<std::size_t>>& reference, VertexIndex start, const DepthFirstSearchResult& result)
{
    if (result.m_Start != start || result.m_Parent.size() != vertexCount || result.m_OrderIndex.size() != vertexCount)
    {
        return false;
    }
    if (result.m_Order.empty() == true || result.m_Order.front() != start)
    {
        return false;
    }
    std::vector<bool> isReached(vertexCount, false);
    for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        isReached[vertex] = result.IsReached(vertex);
        if (isReached[vertex] != (reference[start][vertex] != ReferenceInfinity))
        {
            return false;
        }
        if (isReached[vertex] == true && (result.m_OrderIndex[vertex] >= result.m_Order.size() || result.m_Order[result.m_OrderIndex[vertex]] != vertex))
        {
            return false;
        }
        const VertexIndex parent = result.m_Parent[vertex];
        if (vertex == start || isReached[vertex] == false)
        {
            if (parent != DepthFirstSearchResult::NoParent)
            {
                return false;
            }
            continue;
        }
        // 親は到達済みで、子より先に到達順に現れ、親 → 子の arc が存在します。
        if (parent >= vertexCount || result.IsReached(parent) == false || result.m_OrderIndex[parent] >= result.m_OrderIndex[vertex] || HasArc(direction, edges, parent, vertex) == false)
        {
            return false;
        }
    }
    return IsOrderConsistent(result.m_Order, vertexCount, isReached);
}

// 固定 seed の乱数 graph を作ります。並行辺・自己ループも含み得ます。
std::vector<AdjacencyEdge> MakeRandomEdges(std::mt19937& random, std::size_t vertexCount, std::size_t edgeCount)
{
    std::uniform_int_distribution<std::size_t> pick(0, vertexCount - 1);
    std::vector<AdjacencyEdge> edges;
    edges.reserve(edgeCount);
    for (std::size_t index = 0; index < edgeCount; ++index)
    {
        const VertexIndex source = pick(random);
        const VertexIndex target = pick(random);
        edges.push_back(AdjacencyEdge{source, target});
    }
    return edges;
}

// ---------------------------------------------------------------------------------------------------------------------
// テスト用 view
// ---------------------------------------------------------------------------------------------------------------------

// 頂点 1 の出隣接に範囲外の添字を返す、壊れた信頼済み view です（頂点 0 → 1 → V）。
class OutOfRangeView
{
public:
    std::size_t GetVertexCount() const noexcept
    {
        return 3;
    }

    GraphDirection GetDirection() const noexcept
    {
        return m_Direction;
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

    GraphDirection m_Direction = GraphDirection::Directed;

private:
    std::vector<VertexIndex> m_Arcs{1, 3};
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

static_assert(AdjacencyView<OutOfRangeView>);
static_assert(AdjacencyView<ChainRangeView>);
}

// 隣接順に依存する到達順・親・距離を手計算の値と比べます。
void TestHandComputedOrder()
{
    // 有向: 0 → {2, 1}, 1 → {3}, 2 → {3, 4}, 3 → {5}, 4 → {}, 5 → {}, 6 は孤立。
    const std::vector<AdjacencyEdge> edges{{0, 2}, {0, 1}, {1, 3}, {2, 3}, {2, 4}, {3, 5}};
    const AdjacencySnapshot graph = MakeGraph(GraphDirection::Directed, 7, edges);

    const GraphResult<BreadthFirstSearchResult> bfs = BreadthFirstSearch(graph, 0);
    Check(bfs.HasValue() == true, "bfs hand: success");
    if (bfs.HasValue() == true)
    {
        Check(bfs->m_Order == std::vector<VertexIndex>{0, 2, 1, 3, 4, 5}, "bfs hand: order follows adjacency order");
        Check(bfs->m_Distance[5] == 3 && bfs->m_Distance[3] == 2 && bfs->m_Distance[0] == 0, "bfs hand: distance");
        Check(bfs->m_Parent[3] == 2, "bfs hand: first discoverer is parent");
        Check(bfs->m_Parent[0] == BreadthFirstSearchResult::NoParent && bfs->IsReached(0) == true, "bfs hand: start has no parent but is reached");
        Check(bfs->m_Parent[6] == BreadthFirstSearchResult::NoParent && bfs->IsReached(6) == false, "bfs hand: isolated is unreached");
        Check(bfs->m_Distance[6] == BreadthFirstSearchResult::Unreached, "bfs hand: unreached distance");
    }

    const GraphResult<DepthFirstSearchResult> dfs = DepthFirstSearch(graph, 0);
    Check(dfs.HasValue() == true, "dfs hand: success");
    if (dfs.HasValue() == true)
    {
        // 0 を取り出して 2, 1 を登録（逆順に積むので 2 が先）。2 → 3, 4 を登録。3 → 5。その後 4、最後に 1。
        Check(dfs->m_Order == std::vector<VertexIndex>{0, 2, 3, 5, 4, 1}, "dfs hand: order");
        Check(dfs->m_Parent[1] == 0 && dfs->m_Parent[3] == 2 && dfs->m_Parent[5] == 3 && dfs->m_Parent[4] == 2, "dfs hand: parent");
        Check(dfs->m_Parent[0] == DepthFirstSearchResult::NoParent && dfs->IsReached(0) == true, "dfs hand: start");
        Check(dfs->IsReached(6) == false && dfs->m_OrderIndex[6] == DepthFirstSearchResult::Unreached, "dfs hand: isolated is unreached");
        Check(dfs->m_OrderIndex[5] == 3, "dfs hand: order index");
    }

    // 登録済みの頂点は再登録しないため、木は再帰 DFS と異なり得ます（0 → {1, 2}, 1 → {2}: 2 の親は 0 のまま）。
    const std::vector<AdjacencyEdge> triangle{{0, 1}, {0, 2}, {1, 2}};
    const AdjacencySnapshot triangleGraph = MakeGraph(GraphDirection::Directed, 3, triangle);
    const GraphResult<DepthFirstSearchResult> triangleDfs = DepthFirstSearch(triangleGraph, 0);
    Check(triangleDfs.HasValue() == true && triangleDfs->m_Order == std::vector<VertexIndex>{0, 1, 2} && triangleDfs->m_Parent[2] == 0, "dfs hand: registered vertex keeps first parent");
}

void TestInvalidInput()
{
    const AdjacencySnapshot empty(GraphDirection::Directed);
    Check(FailsWith(BreadthFirstSearch(empty, 0), GraphStatus::InvalidVertex, 0), "bfs invalid: empty graph has no start");
    Check(FailsWith(DepthFirstSearch(empty, 0), GraphStatus::InvalidVertex, 0), "dfs invalid: empty graph has no start");

    const AdjacencySnapshot graph = MakeGraph(GraphDirection::Undirected, 3, {{0, 1}});
    Check(FailsWith(BreadthFirstSearch(graph, 3), GraphStatus::InvalidVertex, 3), "bfs invalid: start out of range");
    Check(FailsWith(DepthFirstSearch(graph, 7), GraphStatus::InvalidVertex, 7), "dfs invalid: start out of range");

    // 範囲外の隣接は、それを返した頂点の添字で拒否します（ASan で範囲外アクセスがないことも確認します）。
    const OutOfRangeView broken;
    Check(FailsWith(BreadthFirstSearch(broken, 0), GraphStatus::InvalidVertex, 1), "bfs invalid: out-of-range neighbor");
    Check(FailsWith(DepthFirstSearch(broken, 0), GraphStatus::InvalidVertex, 1), "dfs invalid: out-of-range neighbor");
    // 範囲外の隣接に到達しない探索は成功します（view 全体は検証しません）。
    Check(BreadthFirstSearch(broken, 2).HasValue() == true, "bfs invalid: unreached broken arc is not inspected");

    // 結果を再利用する overload は、失敗時に結果を空にします。
    BreadthFirstSearchResult bfsResult;
    Check(BreadthFirstSearch(graph, 0, bfsResult).HasValue() == true && bfsResult.m_Order.size() == 2, "bfs reuse: first call");
    Check(FailsWith(BreadthFirstSearch(broken, 0, bfsResult), GraphStatus::InvalidVertex, 1), "bfs reuse: failure");
    Check(bfsResult.m_Order.empty() == true && bfsResult.m_Parent.empty() == true && bfsResult.m_Distance.empty() == true, "bfs reuse: failure clears result");

    DepthFirstSearchResult dfsResult;
    DepthFirstSearchWorkspace workspace;
    Check(DepthFirstSearch(graph, 0, dfsResult, workspace).HasValue() == true && dfsResult.m_Order.size() == 2, "dfs reuse: first call");
    Check(FailsWith(DepthFirstSearch(graph, 9, dfsResult, workspace), GraphStatus::InvalidVertex, 9), "dfs reuse: failure");
    Check(dfsResult.m_Order.empty() == true && dfsResult.m_Parent.empty() == true && dfsResult.m_OrderIndex.empty() == true, "dfs reuse: failure clears result");
}

// 1 頂点、自己ループ、並行辺は到達集合と距離に影響しません。
void TestSelfLoopAndParallelEdges()
{
    const AdjacencySnapshot single = MakeGraph(GraphDirection::Directed, 1, {});
    const GraphResult<BreadthFirstSearchResult> singleBfs = BreadthFirstSearch(single, 0);
    Check(singleBfs.HasValue() == true && singleBfs->m_Order == std::vector<VertexIndex>{0}, "single: bfs");
    const GraphResult<DepthFirstSearchResult> singleDfs = DepthFirstSearch(single, 0);
    Check(singleDfs.HasValue() == true && singleDfs->m_Order == std::vector<VertexIndex>{0}, "single: dfs");

    for (const GraphDirection direction : {GraphDirection::Directed, GraphDirection::Undirected})
    {
        const std::vector<AdjacencyEdge> edges{{0, 0}, {0, 1}, {0, 1}, {1, 1}, {1, 2}, {1, 2}, {2, 0}};
        const AdjacencySnapshot graph = MakeGraph(direction, 4, edges);
        const auto reference = ReferenceDistances(direction, 4, edges);
        for (VertexIndex start = 0; start < 4; ++start)
        {
            const GraphResult<BreadthFirstSearchResult> bfs = BreadthFirstSearch(graph, start);
            Check(bfs.HasValue() == true && VerifyBreadthFirstSearch(direction, 4, edges, reference, start, *bfs) == true, "loops: bfs matches reference");
            DepthFirstSearchResult dfs;
            DepthFirstSearchWorkspace workspace;
            Check(DepthFirstSearch(graph, start, dfs, workspace).HasValue() == true && VerifyDepthFirstSearch(direction, 4, edges, reference, start, dfs) == true, "loops: dfs matches reference");
            Check(workspace.m_PeakStackSize <= 4, "loops: dfs stack bounded by V");
        }
    }
}

// 深い鎖でも再帰しない（呼出 stack を消費しない）ことと、DFS の stack が O(1) にとどまることを確認します。
void TestDeepChain()
{
    constexpr std::size_t vertexCount = 1000000;
    for (const GraphDirection direction : {GraphDirection::Directed, GraphDirection::Undirected})
    {
        std::vector<AdjacencyEdge> edges;
        edges.reserve(vertexCount - 1);
        for (VertexIndex vertex = 0; vertex + 1 < vertexCount; ++vertex)
        {
            edges.push_back(AdjacencyEdge{vertex, vertex + 1});
        }
        const AdjacencySnapshot graph = MakeGraph(direction, vertexCount, edges);

        const GraphResult<BreadthFirstSearchResult> bfs = BreadthFirstSearch(graph, 0);
        Check(bfs.HasValue() == true && bfs->m_Order.size() == vertexCount && bfs->m_Distance[vertexCount - 1] == vertexCount - 1, "chain: bfs reaches the end");
        Check(bfs.HasValue() == true && bfs->m_Parent[vertexCount - 1] == vertexCount - 2, "chain: bfs parent");

        DepthFirstSearchResult dfs;
        DepthFirstSearchWorkspace workspace;
        Check(DepthFirstSearch(graph, 0, dfs, workspace).HasValue() == true, "chain: dfs success");
        bool isChainOrder = dfs.m_Order.size() == vertexCount;
        for (std::size_t position = 0; isChainOrder == true && position < vertexCount; ++position)
        {
            isChainOrder = dfs.m_Order[position] == position;
        }
        Check(isChainOrder == true, "chain: dfs order is the chain");
        Check(workspace.m_PeakStackSize == 1, "chain: dfs stack stays 1");

        if (direction == GraphDirection::Undirected)
        {
            // 鎖の中央から始めると、両側へ到達します。
            const GraphResult<BreadthFirstSearchResult> middle = BreadthFirstSearch(graph, vertexCount / 2);
            Check(middle.HasValue() == true && middle->m_Distance[0] == vertexCount / 2 && middle->m_Distance[vertexCount - 1] == vertexCount - 1 - vertexCount / 2, "chain: undirected bfs from middle");
        }
    }

    // span 以外の input range を返す view でも同じく探索できます。
    const ChainRangeView rangeView(100000);
    const GraphResult<BreadthFirstSearchResult> rangeBfs = BreadthFirstSearch(rangeView, 0);
    Check(rangeBfs.HasValue() == true && rangeBfs->m_Distance[99999] == 99999, "chain: input range view bfs");
    const GraphResult<DepthFirstSearchResult> rangeDfs = DepthFirstSearch(rangeView, 0);
    Check(rangeDfs.HasValue() == true && rangeDfs->m_Order.size() == 100000 && rangeDfs->m_Order.back() == 99999, "chain: input range view dfs");
}

// 星と、各辺を 3 重にした完全 graph で DFS の stack が V 以下であることを確認します（重複登録があると arc 数まで伸びます）。
void TestStackBound()
{
    constexpr std::size_t leafCount = 10000;
    std::vector<AdjacencyEdge> star;
    for (VertexIndex leaf = 1; leaf <= leafCount; ++leaf)
    {
        star.push_back(AdjacencyEdge{0, leaf});
    }
    const AdjacencySnapshot starGraph = MakeGraph(GraphDirection::Undirected, leafCount + 1, star);
    DepthFirstSearchResult dfs;
    DepthFirstSearchWorkspace workspace;
    Check(DepthFirstSearch(starGraph, 0, dfs, workspace).HasValue() == true && dfs.m_Order.size() == leafCount + 1, "star: dfs from center");
    Check(workspace.m_PeakStackSize == leafCount, "star: dfs stack holds the leaves once");
    Check(DepthFirstSearch(starGraph, 5, dfs, workspace).HasValue() == true && dfs.m_Order.size() == leafCount + 1 && dfs.m_Order[1] == 0, "star: dfs from leaf");
    const GraphResult<BreadthFirstSearchResult> bfs = BreadthFirstSearch(starGraph, 5);
    Check(bfs.HasValue() == true && bfs->m_Distance[0] == 1 && bfs->m_Distance[6] == 2, "star: bfs from leaf");

    constexpr std::size_t denseCount = 60;
    std::vector<AdjacencyEdge> dense;
    for (VertexIndex source = 0; source < denseCount; ++source)
    {
        for (VertexIndex target = 0; target < denseCount; ++target)
        {
            for (int copy = 0; copy < 3; ++copy)
            {
                dense.push_back(AdjacencyEdge{source, target});
            }
        }
    }
    for (const GraphDirection direction : {GraphDirection::Directed, GraphDirection::Undirected})
    {
        const AdjacencySnapshot denseGraph = MakeGraph(direction, denseCount, dense);
        Check(DepthFirstSearch(denseGraph, 0, dfs, workspace).HasValue() == true && dfs.m_Order.size() == denseCount, "dense: dfs reaches all");
        Check(workspace.m_PeakStackSize <= denseCount, "dense: dfs stack bounded by V");
        const GraphResult<BreadthFirstSearchResult> denseBfs = BreadthFirstSearch(denseGraph, 0);
        Check(denseBfs.HasValue() == true && denseBfs->m_Order.size() == denseCount && denseBfs->m_Distance[denseCount - 1] == 1, "dense: bfs distance 1");
    }
}

// 固定 seed の乱数 graph（非連結・孤立・並行辺・自己ループを含み得ます）で、全開始頂点について独立参照と照合します。
void TestRandomAgainstReference()
{
    std::mt19937 random(20261215u);
    BreadthFirstSearchResult bfs;
    DepthFirstSearchResult dfs;
    DepthFirstSearchWorkspace workspace;
    int bfsMismatch = 0;
    int dfsMismatch = 0;
    int stackOverflow = 0;
    for (int trial = 0; trial < 200; ++trial)
    {
        const std::size_t vertexCount = 1 + random() % 24;
        const std::size_t edgeCount = random() % (3 * vertexCount + 1);
        const GraphDirection direction = (trial % 2 == 0) ? GraphDirection::Directed : GraphDirection::Undirected;
        const std::vector<AdjacencyEdge> edges = MakeRandomEdges(random, vertexCount, edgeCount);
        const AdjacencySnapshot graph = MakeGraph(direction, vertexCount, edges);
        const auto reference = ReferenceDistances(direction, vertexCount, edges);
        for (VertexIndex start = 0; start < vertexCount; ++start)
        {
            // 結果と作業領域を使い回し、前回の内容が残らないことも同時に確認します。
            if (BreadthFirstSearch(graph, start, bfs).HasValue() == false || VerifyBreadthFirstSearch(direction, vertexCount, edges, reference, start, bfs) == false)
            {
                ++bfsMismatch;
            }
            if (DepthFirstSearch(graph, start, dfs, workspace).HasValue() == false || VerifyDepthFirstSearch(direction, vertexCount, edges, reference, start, dfs) == false)
            {
                ++dfsMismatch;
            }
            if (workspace.m_PeakStackSize > vertexCount)
            {
                ++stackOverflow;
            }
            // 同じ入力に対して決定的です。
            const GraphResult<DepthFirstSearchResult> again = DepthFirstSearch(graph, start);
            if (again.HasValue() == false || again->m_Order != dfs.m_Order || again->m_Parent != dfs.m_Parent)
            {
                ++dfsMismatch;
            }
        }
    }
    Check(bfsMismatch == 0, "random: bfs matches reference");
    Check(dfsMismatch == 0, "random: dfs matches reference and is deterministic");
    Check(stackOverflow == 0, "random: dfs stack bounded by V");
}

// 頂点番号の付け替えと辺の入力順の入れ替えに対して、到達集合と距離が対応することを確認します（順序の一致は要求しません）。
void TestPermutationInvariance()
{
    std::mt19937 random(7u);
    int mismatch = 0;
    for (int trial = 0; trial < 100; ++trial)
    {
        const std::size_t vertexCount = 2 + random() % 30;
        const std::size_t edgeCount = random() % (2 * vertexCount + 1);
        const GraphDirection direction = (trial % 2 == 0) ? GraphDirection::Directed : GraphDirection::Undirected;
        const std::vector<AdjacencyEdge> edges = MakeRandomEdges(random, vertexCount, edgeCount);

        std::vector<VertexIndex> permutation(vertexCount);
        std::iota(permutation.begin(), permutation.end(), VertexIndex{0});
        std::shuffle(permutation.begin(), permutation.end(), random);
        std::vector<AdjacencyEdge> permutedEdges;
        for (const AdjacencyEdge& edge : edges)
        {
            permutedEdges.push_back(AdjacencyEdge{permutation[edge.m_Source], permutation[edge.m_Target]});
        }
        std::shuffle(permutedEdges.begin(), permutedEdges.end(), random);

        const AdjacencySnapshot graph = MakeGraph(direction, vertexCount, edges);
        const AdjacencySnapshot permutedGraph = MakeGraph(direction, vertexCount, permutedEdges);
        const VertexIndex start = random() % vertexCount;
        const GraphResult<BreadthFirstSearchResult> bfs = BreadthFirstSearch(graph, start);
        const GraphResult<BreadthFirstSearchResult> permutedBfs = BreadthFirstSearch(permutedGraph, permutation[start]);
        const GraphResult<DepthFirstSearchResult> dfs = DepthFirstSearch(graph, start);
        const GraphResult<DepthFirstSearchResult> permutedDfs = DepthFirstSearch(permutedGraph, permutation[start]);
        if (bfs.HasValue() == false || permutedBfs.HasValue() == false || dfs.HasValue() == false || permutedDfs.HasValue() == false)
        {
            ++mismatch;
            continue;
        }
        for (VertexIndex vertex = 0; vertex < vertexCount; ++vertex)
        {
            const VertexIndex mapped = permutation[vertex];
            if (bfs->m_Distance[vertex] != permutedBfs->m_Distance[mapped] || dfs->IsReached(vertex) != permutedDfs->IsReached(mapped))
            {
                ++mismatch;
            }
        }
    }
    Check(mismatch == 0, "permutation: reached set and distance correspond");
}

int main()
{
    TestHandComputedOrder();
    TestInvalidInput();
    TestSelfLoopAndParallelEdges();
    TestDeepChain();
    TestStackBound();
    TestRandomAgainstReference();
    TestPermutationInvariance();
    if (g_FailureCount != 0)
    {
        std::printf("GraphTraversalTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("GraphTraversalTests: all passed\n");
    return 0;
}
