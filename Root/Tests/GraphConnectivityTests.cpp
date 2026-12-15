// Graph Theory ロードマップ GT02（無向 ConnectedComponents）のテストです。
// ビルド: Raven/Graph/Core/GraphResult.cpp と Raven/Graph/Core/AdjacencySnapshot.cpp を一緒にコンパイルしてリンクします。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
#include "Raven/Graph/Connectivity/ConnectedComponents.h"
#include "Raven/Graph/Core/AdjacencySnapshot.h"
#include "Raven/Graph/Core/GraphConcept.h"
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <random>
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

// 独立参照: 辺リストから union-find（経路圧縮）で各頂点の代表を求めます。探索アルゴリズムを使いません。
std::vector<std::size_t> ReferenceRoots(std::size_t vertexCount, const std::vector<AdjacencyEdge>& edges)
{
    std::vector<std::size_t> parent(vertexCount);
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    const auto find = [&parent](std::size_t vertex)
    {
        while (parent[vertex] != vertex)
        {
            parent[vertex] = parent[parent[vertex]];
            vertex = parent[vertex];
        }
        return vertex;
    };
    for (const AdjacencyEdge& edge : edges)
    {
        const std::size_t sourceRoot = find(edge.m_Source);
        const std::size_t targetRoot = find(edge.m_Target);
        if (sourceRoot != targetRoot)
        {
            parent[std::max(sourceRoot, targetRoot)] = std::min(sourceRoot, targetRoot);
        }
    }
    std::vector<std::size_t> roots(vertexCount);
    for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        roots[vertex] = find(vertex);
    }
    return roots;
}

// 結果が参照と同じ partition で、番号付けと成分別頂点列の契約を満たすかを確認します。
bool VerifyComponents(std::size_t vertexCount, const std::vector<AdjacencyEdge>& edges, const ConnectedComponentsResult& result)
{
    const std::vector<std::size_t> roots = ReferenceRoots(vertexCount, edges);
    if (result.m_ComponentOf.size() != vertexCount || result.m_Vertices.size() != vertexCount || result.m_ComponentOffsets.size() != result.m_ComponentCount + 1)
    {
        return false;
    }
    if (result.m_ComponentOffsets.front() != 0 || result.m_ComponentOffsets.back() != vertexCount)
    {
        return false;
    }
    // 同じ成分 ⇔ 参照で同じ代表。
    std::vector<std::size_t> componentOfRoot(vertexCount, ConnectedComponentsResult::NoComponent);
    std::size_t referenceCount = 0;
    for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        const std::size_t component = result.m_ComponentOf[vertex];
        if (component >= result.m_ComponentCount)
        {
            return false;
        }
        if (componentOfRoot[roots[vertex]] == ConnectedComponentsResult::NoComponent)
        {
            // 番号は最小添字の頂点から順に 0, 1, 2, ... です。参照の代表は最小添字なので、初出の代表の順に番号が増えます。
            if (component != referenceCount)
            {
                return false;
            }
            componentOfRoot[roots[vertex]] = component;
            ++referenceCount;
        }
        else if (componentOfRoot[roots[vertex]] != component)
        {
            return false;
        }
    }
    if (referenceCount != result.m_ComponentCount)
    {
        return false;
    }
    // 成分別頂点列: 各成分の頂点がちょうど含まれ、先頭は最小添字です。
    for (std::size_t component = 0; component < result.m_ComponentCount; ++component)
    {
        const std::span<const VertexIndex> vertices = result.GetComponentVertices(component);
        if (vertices.empty() == true || vertices.front() != *std::ranges::min_element(vertices))
        {
            return false;
        }
        for (const VertexIndex vertex : vertices)
        {
            if (vertex >= vertexCount || result.m_ComponentOf[vertex] != component)
            {
                return false;
            }
        }
    }
    return true;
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

// 頂点 1 の出隣接に範囲外の添字を返す、壊れた信頼済み無向 view です。
class OutOfRangeUndirectedView
{
public:
    std::size_t GetVertexCount() const noexcept
    {
        return 3;
    }

    GraphDirection GetDirection() const noexcept
    {
        return GraphDirection::Undirected;
    }

    std::span<const VertexIndex> GetOutNeighbors(VertexIndex index) const
    {
        if (index == 0)
        {
            return std::span<const VertexIndex>(m_Arcs.data(), 1);
        }
        if (index == 1)
        {
            return std::span<const VertexIndex>(m_Arcs.data() + 1, 2);
        }
        return {};
    }

private:
    std::vector<VertexIndex> m_Arcs{1, 0, 5};
};

static_assert(AdjacencyView<OutOfRangeUndirectedView>);
}

void TestHandComputed()
{
    // 0-3, 3-5 / 1 孤立 / 2-4, 4-4（自己ループ）, 2-4（並行辺） / 6 孤立。
    const std::vector<AdjacencyEdge> edges{{3, 5}, {0, 3}, {2, 4}, {4, 4}, {4, 2}};
    const AdjacencySnapshot graph = MakeGraph(GraphDirection::Undirected, 7, edges);
    const GraphResult<ConnectedComponentsResult> result = ConnectedComponents(graph);
    Check(result.HasValue() == true, "hand: success");
    if (result.HasValue() == false)
    {
        return;
    }
    Check(result->m_ComponentCount == 4, "hand: component count");
    Check(result->m_ComponentOf == std::vector<std::size_t>{0, 1, 2, 0, 2, 0, 3}, "hand: numbering from smallest index");
    Check(result->m_ComponentOffsets == std::vector<std::size_t>{0, 3, 4, 6, 7}, "hand: offsets");
    // 成分 0 は頂点 0 からの BFS（隣接順）: 0 → 3 → 5。
    Check(std::ranges::equal(result->GetComponentVertices(0), std::vector<VertexIndex>{0, 3, 5}), "hand: component 0 vertices in BFS order");
    Check(std::ranges::equal(result->GetComponentVertices(1), std::vector<VertexIndex>{1}), "hand: isolated vertex is its own component");
    Check(std::ranges::equal(result->GetComponentVertices(2), std::vector<VertexIndex>{2, 4}), "hand: parallel edge and self-loop");
    Check(VerifyComponents(7, edges, *result) == true, "hand: matches reference");
}

void TestEmptyAndInvalid()
{
    const AdjacencySnapshot empty(GraphDirection::Undirected);
    const GraphResult<ConnectedComponentsResult> emptyResult = ConnectedComponents(empty);
    Check(emptyResult.HasValue() == true && emptyResult->m_ComponentCount == 0 && emptyResult->m_ComponentOffsets == std::vector<std::size_t>{0}, "empty: zero components is success");

    const AdjacencySnapshot isolated = MakeGraph(GraphDirection::Undirected, 5, {});
    const GraphResult<ConnectedComponentsResult> isolatedResult = ConnectedComponents(isolated);
    Check(isolatedResult.HasValue() == true && isolatedResult->m_ComponentCount == 5 && isolatedResult->m_ComponentOf == std::vector<std::size_t>{0, 1, 2, 3, 4}, "isolated: each vertex is a component");

    const AdjacencySnapshot directed = MakeGraph(GraphDirection::Directed, 3, {{0, 1}});
    Check(FailsWith(ConnectedComponents(directed), GraphStatus::InvalidDirection, GraphError::NoElement), "invalid: directed view rejected");
    const AdjacencySnapshot directedEmpty(GraphDirection::Directed);
    Check(FailsWith(ConnectedComponents(directedEmpty), GraphStatus::InvalidDirection, GraphError::NoElement), "invalid: directed empty view rejected");

    const OutOfRangeUndirectedView broken;
    Check(FailsWith(ConnectedComponents(broken), GraphStatus::InvalidVertex, 1), "invalid: out-of-range neighbor");

    // 結果を再利用する overload は、失敗時に結果を空にします。
    ConnectedComponentsResult reused;
    Check(ConnectedComponents(isolated, reused).HasValue() == true && reused.m_ComponentCount == 5, "reuse: first call");
    Check(FailsWith(ConnectedComponents(directed, reused), GraphStatus::InvalidDirection, GraphError::NoElement), "reuse: failure");
    Check(reused.m_ComponentCount == 0 && reused.m_ComponentOf.empty() == true && reused.m_Vertices.empty() == true && reused.m_ComponentOffsets.empty() == true, "reuse: failure clears result");
    Check(ConnectedComponents(isolated, reused).HasValue() == true && VerifyComponents(5, {}, reused) == true, "reuse: success after failure");
}

// 深い鎖（再帰しないこと）、星、密 graph。
void TestLargeShapes()
{
    constexpr std::size_t chainCount = 1000000;
    std::vector<AdjacencyEdge> chain;
    chain.reserve(chainCount - 1);
    // 後ろから辺を並べ、最小添字以外から列挙が始まる隣接順でも成分 0 にまとまることを確認します。
    for (VertexIndex vertex = chainCount - 1; vertex > 0; --vertex)
    {
        chain.push_back(AdjacencyEdge{vertex, vertex - 1});
    }
    const AdjacencySnapshot chainGraph = MakeGraph(GraphDirection::Undirected, chainCount, chain);
    const GraphResult<ConnectedComponentsResult> chainResult = ConnectedComponents(chainGraph);
    Check(chainResult.HasValue() == true && chainResult->m_ComponentCount == 1 && chainResult->m_Vertices.size() == chainCount, "chain: single component");
    Check(chainResult.HasValue() == true && chainResult->m_Vertices.front() == 0 && chainResult->m_Vertices.back() == chainCount - 1, "chain: BFS order along the chain");

    // 2 本の鎖を交互の添字で作ると、成分は偶数頂点と奇数頂点に分かれます。
    std::vector<AdjacencyEdge> twoChains;
    for (VertexIndex vertex = 0; vertex + 2 < 2000; ++vertex)
    {
        twoChains.push_back(AdjacencyEdge{vertex, vertex + 2});
    }
    const AdjacencySnapshot twoChainGraph = MakeGraph(GraphDirection::Undirected, 2000, twoChains);
    const GraphResult<ConnectedComponentsResult> twoChainResult = ConnectedComponents(twoChainGraph);
    Check(twoChainResult.HasValue() == true && twoChainResult->m_ComponentCount == 2 && VerifyComponents(2000, twoChains, *twoChainResult) == true, "two chains: even and odd");

    std::vector<AdjacencyEdge> star;
    for (VertexIndex leaf = 0; leaf < 5000; ++leaf)
    {
        star.push_back(AdjacencyEdge{leaf, 5000});
    }
    const AdjacencySnapshot starGraph = MakeGraph(GraphDirection::Undirected, 5002, star);
    const GraphResult<ConnectedComponentsResult> starResult = ConnectedComponents(starGraph);
    Check(starResult.HasValue() == true && starResult->m_ComponentCount == 2 && starResult->m_ComponentOf[5001] == 1 && VerifyComponents(5002, star, *starResult) == true, "star: center last, isolated extra vertex");

    std::vector<AdjacencyEdge> dense;
    for (VertexIndex source = 0; source < 40; ++source)
    {
        for (VertexIndex target = source; target < 40; ++target)
        {
            dense.push_back(AdjacencyEdge{source, target});
            dense.push_back(AdjacencyEdge{target, source});
        }
    }
    const AdjacencySnapshot denseGraph = MakeGraph(GraphDirection::Undirected, 41, dense);
    const GraphResult<ConnectedComponentsResult> denseResult = ConnectedComponents(denseGraph);
    Check(denseResult.HasValue() == true && denseResult->m_ComponentCount == 2 && VerifyComponents(41, dense, *denseResult) == true, "dense: complete graph with parallel edges and loops");
}

// 固定 seed の乱数 graph を参照と照合し、頂点番号の付け替えと辺の入力順の入れ替えで partition が対応することを確認します。
void TestRandomAndPermutation()
{
    std::mt19937 random(20261215u);
    ConnectedComponentsResult reused;
    int mismatch = 0;
    int permutationMismatch = 0;
    for (int trial = 0; trial < 300; ++trial)
    {
        const std::size_t vertexCount = 1 + random() % 60;
        const std::size_t edgeCount = random() % (vertexCount + 1);
        const std::vector<AdjacencyEdge> edges = MakeRandomEdges(random, vertexCount, edgeCount);
        const AdjacencySnapshot graph = MakeGraph(GraphDirection::Undirected, vertexCount, edges);
        if (ConnectedComponents(graph, reused).HasValue() == false || VerifyComponents(vertexCount, edges, reused) == false)
        {
            ++mismatch;
            continue;
        }
        const GraphResult<ConnectedComponentsResult> fresh = ConnectedComponents(graph);
        if (fresh.HasValue() == false || fresh->m_ComponentOf != reused.m_ComponentOf || fresh->m_Vertices != reused.m_Vertices)
        {
            ++mismatch;
        }

        std::vector<VertexIndex> permutation(vertexCount);
        std::iota(permutation.begin(), permutation.end(), VertexIndex{0});
        std::shuffle(permutation.begin(), permutation.end(), random);
        std::vector<AdjacencyEdge> permutedEdges;
        for (const AdjacencyEdge& edge : edges)
        {
            permutedEdges.push_back(AdjacencyEdge{permutation[edge.m_Source], permutation[edge.m_Target]});
        }
        std::shuffle(permutedEdges.begin(), permutedEdges.end(), random);
        const AdjacencySnapshot permutedGraph = MakeGraph(GraphDirection::Undirected, vertexCount, permutedEdges);
        const GraphResult<ConnectedComponentsResult> permuted = ConnectedComponents(permutedGraph);
        if (permuted.HasValue() == false || permuted->m_ComponentCount != reused.m_ComponentCount)
        {
            ++permutationMismatch;
            continue;
        }
        // 同値性: u と v が同じ成分 ⇔ 付け替え後も同じ成分（番号自体の一致は要求しません）。
        for (VertexIndex first = 0; first < vertexCount; ++first)
        {
            for (VertexIndex second = first + 1; second < vertexCount; ++second)
            {
                const bool isSame = reused.m_ComponentOf[first] == reused.m_ComponentOf[second];
                const bool isPermutedSame = permuted->m_ComponentOf[permutation[first]] == permuted->m_ComponentOf[permutation[second]];
                if (isSame != isPermutedSame)
                {
                    ++permutationMismatch;
                }
            }
        }
    }
    Check(mismatch == 0, "random: matches union-find reference and is deterministic");
    Check(permutationMismatch == 0, "permutation: partition corresponds");
}

int main()
{
    TestHandComputed();
    TestEmptyAndInvalid();
    TestLargeShapes();
    TestRandomAndPermutation();
    if (g_FailureCount != 0)
    {
        std::printf("GraphConnectivityTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("GraphConnectivityTests: all passed\n");
    return 0;
}
