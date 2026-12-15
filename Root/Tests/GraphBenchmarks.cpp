// Graph Theory ロードマップ GT05 の計測です（GT00 Baseline §7「V/A・構築/探索時間・割当・workspace を分離計測」）。
//
// ビルド: Graph/Core の GraphResult.cpp・AdjacencySnapshot.cpp と、glTF 森の計測に必要な
// Raven/Gltf/NodeHierarchy.cpp・NodeHierarchyGraphView.cpp・GlbReader.cpp、Raven/Core/JsonParser.cpp・JsonLexicalReader.cpp を
// 一緒にコンパイルしてリンクします。計測値は最適化を有効にした構成（Release / -O2 -DNDEBUG）で読みます。
//
// 計測の分け方:
// - V / A: 頂点数と arc 数（無向辺は 2 arc）。
// - build: 辺リスト → AdjacencySnapshot（glTF は JSON 解析 → NodeHierarchy、および view 構築）。
// - cold: 値を返す overload（結果・workspace を毎回新しく割り当てる）。
// - warm: 結果・workspace を再利用する overload を、同じ graph に対して 2 回目以降に呼んだもの。
// - alloc: 計測区間内の operator new の回数と要求バイト数（この実行ファイルだけで new/delete を置き換えて数えます）。
// - retained: warm 呼出後に結果・workspace が保持している容量（capacity × 要素サイズ）。snapshot は V + 1 + A 個の size_t、
//   view は view オブジェクト自体の大きさです。cold 行は呼出ごとに結果を破棄するため「-」とします。
// 時間は TimingSamples 回の中央値です。時間は実行環境に強く依存するため参考値とし、割当回数・バイト数を主な指標にします。
//
// 判定: 各計測の結果が期待どおりであること（到達数、成分数、トポロジカル順序の全辺制約など）と、warm 呼出の割当が 0 回であることを
// assert ではなく Check で確認するため、NDEBUG（Release）でも同じ検証が有効です。
#include "Raven/Gltf/JsonParser.h"
#include "Raven/Gltf/NodeHierarchy.h"
#include "Raven/Gltf/NodeHierarchyGraphView.h"
#include "Raven/Graph/Connectivity/ConnectedComponents.h"
#include "Raven/Graph/Core/AdjacencySnapshot.h"
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include "Raven/Graph/Dependency/TopologicalSort.h"
#include "Raven/Graph/Traversal/BreadthFirstSearch.h"
#include "Raven/Graph/Traversal/DepthFirstSearch.h"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <numeric>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace Raven::graph;

namespace
{
// 計測区間だけ数えます。単一スレッドで実行するため、同期はしません。
struct AllocationCounters
{
    std::size_t m_Calls = 0;
    std::size_t m_Bytes = 0;
};

bool g_IsCounting = false;
AllocationCounters g_Counters;

void* Allocate(std::size_t size)
{
    if (g_IsCounting)
    {
        ++g_Counters.m_Calls;
        g_Counters.m_Bytes += size;
    }
    void* pMemory = std::malloc(size == 0 ? 1 : size);
    if (pMemory == nullptr)
    {
        throw std::bad_alloc{};
    }
    return pMemory;
}
} // namespace

// この実行ファイルだけで通常アラインメントの new/delete を置き換えます（製品コードには影響しません）。
void* operator new(std::size_t size) { return Allocate(size); }
void* operator new[](std::size_t size) { return Allocate(size); }
void operator delete(void* pMemory) noexcept { std::free(pMemory); }
void operator delete[](void* pMemory) noexcept { std::free(pMemory); }
void operator delete(void* pMemory, std::size_t) noexcept { std::free(pMemory); }
void operator delete[](void* pMemory, std::size_t) noexcept { std::free(pMemory); }

namespace
{
using Clock = std::chrono::steady_clock;

constexpr std::size_t TimingSamples = 5;

int g_FailureCount = 0;

void Check(bool condition, const char* caseName, const char* what)
{
    if (condition == false)
    {
        std::printf("FAILED: %s: %s\n", caseName, what);
        ++g_FailureCount;
    }
}

struct Measurement
{
    double m_Milliseconds = 0.0;
    AllocationCounters m_Allocations;
};

// 関数を 1 回実行し、時間と割当を測ります。
template<class TFunction>
Measurement MeasureOnce(TFunction&& function)
{
    g_Counters = {};
    g_IsCounting = true;
    const auto start = Clock::now();
    function();
    const auto stop = Clock::now();
    g_IsCounting = false;
    Measurement measurement;
    measurement.m_Milliseconds = std::chrono::duration<double, std::milli>(stop - start).count();
    measurement.m_Allocations = g_Counters;
    return measurement;
}

// TimingSamples 回実行し、時間は中央値、割当は最後の 1 回の値を返します（同じ入力なので各回の割当は同じはずです）。
template<class TFunction>
Measurement MeasureMedian(TFunction&& function)
{
    std::vector<double> times;
    times.reserve(TimingSamples);
    Measurement last;
    for (std::size_t sample = 0; sample < TimingSamples; ++sample)
    {
        last = MeasureOnce(function);
        times.push_back(last.m_Milliseconds);
    }
    std::sort(times.begin(), times.end());
    last.m_Milliseconds = times[times.size() / 2];
    return last;
}

template<class T>
std::size_t RetainedBytes(const std::vector<T>& values)
{
    return values.capacity() * sizeof(T);
}

void PrintHeader(const char* caseName, std::size_t vertexCount, std::size_t arcCount)
{
    std::printf("\n[%s] V=%zu A=%zu\n", caseName, vertexCount, arcCount);
    std::printf("  %-28s %12s %10s %14s %14s\n", "phase", "ms(median)", "allocs", "alloc bytes", "retained bytes");
}

// retained を出さない行（cold 呼出は結果を毎回破棄するため、保持容量は warm 行に出します）に使う値です。
constexpr std::size_t NotRetained = static_cast<std::size_t>(-1);

void PrintRow(const char* phase, const Measurement& measurement, std::size_t retainedBytes)
{
    std::printf("  %-28s %12.3f %10zu %14zu ", phase, measurement.m_Milliseconds, measurement.m_Allocations.m_Calls,
        measurement.m_Allocations.m_Bytes);
    if (retainedBytes == NotRetained)
    {
        std::printf("%14s\n", "-");
    }
    else
    {
        std::printf("%14zu\n", retainedBytes);
    }
}

// 実装定義の分布（std::uniform_int_distribution）を避け、mt19937_64 の出力を直接使って、コンパイラ間で同じ graph を作ります。
std::uint64_t NextBelow(std::mt19937_64& random, std::uint64_t bound)
{
    return random() % bound;
}

struct GraphCase
{
    const char* m_pName = "";
    GraphDirection m_Direction = GraphDirection::Directed;
    std::size_t m_VertexCount = 0;
    std::vector<AdjacencyEdge> m_Edges;
    // 期待値（判定用）。
    std::size_t m_ExpectedReachedFromZero = 0;
    std::size_t m_ExpectedComponentCount = 0;
    bool m_IsAcyclic = false;
};

GraphCase MakeChain(GraphDirection direction, std::size_t vertexCount)
{
    GraphCase graphCase;
    graphCase.m_pName = direction == GraphDirection::Directed ? "chain directed" : "chain undirected";
    graphCase.m_Direction = direction;
    graphCase.m_VertexCount = vertexCount;
    graphCase.m_Edges.reserve(vertexCount - 1);
    for (std::size_t vertex = 0; vertex + 1 < vertexCount; ++vertex)
    {
        graphCase.m_Edges.push_back({vertex, vertex + 1});
    }
    graphCase.m_ExpectedReachedFromZero = vertexCount;
    graphCase.m_ExpectedComponentCount = 1;
    graphCase.m_IsAcyclic = direction == GraphDirection::Directed;
    return graphCase;
}

GraphCase MakeStar(std::size_t vertexCount)
{
    GraphCase graphCase;
    graphCase.m_pName = "star undirected";
    graphCase.m_Direction = GraphDirection::Undirected;
    graphCase.m_VertexCount = vertexCount;
    graphCase.m_Edges.reserve(vertexCount - 1);
    for (std::size_t leaf = 1; leaf < vertexCount; ++leaf)
    {
        graphCase.m_Edges.push_back({0, leaf});
    }
    graphCase.m_ExpectedReachedFromZero = vertexCount;
    graphCase.m_ExpectedComponentCount = 1;
    return graphCase;
}

// 疎な乱数 graph: 辺 (u, v) は u < v に正規化するため、有向では DAG です。到達数・成分数は独立の union-find / BFS で求めます。
GraphCase MakeRandomSparse(GraphDirection direction, std::size_t vertexCount, std::size_t edgeCount, std::uint64_t seed)
{
    GraphCase graphCase;
    graphCase.m_pName = direction == GraphDirection::Directed ? "random sparse DAG" : "random sparse undirected";
    graphCase.m_Direction = direction;
    graphCase.m_VertexCount = vertexCount;
    graphCase.m_Edges.reserve(edgeCount);
    std::mt19937_64 random(seed);
    while (graphCase.m_Edges.size() < edgeCount)
    {
        std::size_t source = static_cast<std::size_t>(NextBelow(random, vertexCount));
        std::size_t target = static_cast<std::size_t>(NextBelow(random, vertexCount));
        if (source == target)
        {
            continue;
        }
        if (source > target)
        {
            std::swap(source, target);
        }
        graphCase.m_Edges.push_back({source, target});
    }
    graphCase.m_IsAcyclic = direction == GraphDirection::Directed;

    // 独立参照: 成分数は union-find、頂点 0 からの到達数は辺リストを直接たどる反復で求めます。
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
    std::size_t componentCount = vertexCount;
    for (const AdjacencyEdge& edge : graphCase.m_Edges)
    {
        const std::size_t a = find(edge.m_Source);
        const std::size_t b = find(edge.m_Target);
        if (a != b)
        {
            parent[a] = b;
            --componentCount;
        }
    }
    graphCase.m_ExpectedComponentCount = componentCount;
    if (direction == GraphDirection::Undirected)
    {
        const std::size_t rootOfZero = find(0);
        std::size_t reached = 0;
        for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
        {
            reached += find(vertex) == rootOfZero ? 1 : 0;
        }
        graphCase.m_ExpectedReachedFromZero = reached;
    }
    else
    {
        // 辺は u < v なので、u の昇順に処理すれば 1 回の走査で到達集合が確定します。
        std::vector<AdjacencyEdge> sorted = graphCase.m_Edges;
        std::sort(sorted.begin(), sorted.end(), [](const AdjacencyEdge& a, const AdjacencyEdge& b) { return a.m_Source < b.m_Source; });
        std::vector<std::uint8_t> reached(vertexCount, 0);
        reached[0] = 1;
        for (const AdjacencyEdge& edge : sorted)
        {
            if (reached[edge.m_Source] != 0)
            {
                reached[edge.m_Target] = 1;
            }
        }
        graphCase.m_ExpectedReachedFromZero = static_cast<std::size_t>(std::count(reached.begin(), reached.end(), std::uint8_t{1}));
    }
    return graphCase;
}

// 密な graph: 全頂点対 (u < v) に辺を 1 本置きます（有向では完全 DAG）。
GraphCase MakeDense(GraphDirection direction, std::size_t vertexCount)
{
    GraphCase graphCase;
    graphCase.m_pName = direction == GraphDirection::Directed ? "dense complete DAG" : "dense complete undirected";
    graphCase.m_Direction = direction;
    graphCase.m_VertexCount = vertexCount;
    graphCase.m_Edges.reserve(vertexCount * (vertexCount - 1) / 2);
    for (std::size_t source = 0; source < vertexCount; ++source)
    {
        for (std::size_t target = source + 1; target < vertexCount; ++target)
        {
            graphCase.m_Edges.push_back({source, target});
        }
    }
    graphCase.m_ExpectedReachedFromZero = vertexCount;
    graphCase.m_ExpectedComponentCount = 1;
    graphCase.m_IsAcyclic = direction == GraphDirection::Directed;
    return graphCase;
}

// トポロジカル順序の全辺制約を入力辺リストから独立に検査します。
bool SatisfiesAllEdges(const TopologicalSortResult& result, const std::vector<AdjacencyEdge>& edges)
{
    for (const AdjacencyEdge& edge : edges)
    {
        if (result.m_Position[edge.m_Source] >= result.m_Position[edge.m_Target])
        {
            return false;
        }
    }
    return true;
}

// 任意の AdjacencyView に対して、各アルゴリズムの cold / warm を測ります。
template<class TGraph>
void MeasureAlgorithms(const char* caseName, const TGraph& graph, std::size_t expectedReached, std::size_t expectedComponents,
    bool measureTopologicalSort, const std::vector<AdjacencyEdge>* pEdgesForCheck)
{
    const VertexIndex start = 0;
    {
        Measurement cold = MeasureMedian([&] {
            auto result = BreadthFirstSearch(graph, start);
            Check(result.HasValue() && result->m_Order.size() == expectedReached, caseName, "BFS cold reached count");
        });
        BreadthFirstSearchResult reused;
        (void)BreadthFirstSearch(graph, start, reused);
        Measurement warm = MeasureMedian([&] {
            Check(BreadthFirstSearch(graph, start, reused).HasValue() && reused.m_Order.size() == expectedReached, caseName,
                "BFS warm reached count");
        });
        Check(warm.m_Allocations.m_Calls == 0, caseName, "BFS warm allocates nothing");
        const std::size_t retained = RetainedBytes(reused.m_Order) + RetainedBytes(reused.m_Parent) + RetainedBytes(reused.m_Distance);
        PrintRow("BFS cold", cold, NotRetained);
        PrintRow("BFS warm (result reuse)", warm, retained);
    }
    {
        Measurement cold = MeasureMedian([&] {
            auto result = DepthFirstSearch(graph, start);
            Check(result.HasValue() && result->m_Order.size() == expectedReached, caseName, "DFS cold reached count");
        });
        DepthFirstSearchResult reused;
        DepthFirstSearchWorkspace workspace;
        (void)DepthFirstSearch(graph, start, reused, workspace);
        Measurement warm = MeasureMedian([&] {
            Check(DepthFirstSearch(graph, start, reused, workspace).HasValue() && reused.m_Order.size() == expectedReached, caseName,
                "DFS warm reached count");
        });
        Check(warm.m_Allocations.m_Calls == 0, caseName, "DFS warm allocates nothing");
        Check(workspace.m_PeakStackSize <= graph.GetVertexCount(), caseName, "DFS peak stack <= V");
        const std::size_t resultBytes = RetainedBytes(reused.m_Order) + RetainedBytes(reused.m_Parent) + RetainedBytes(reused.m_OrderIndex);
        const std::size_t workspaceBytes =
            RetainedBytes(workspace.m_Stack) + RetainedBytes(workspace.m_Pending) + RetainedBytes(workspace.m_IsRegistered);
        PrintRow("DFS cold", cold, NotRetained);
        PrintRow("DFS warm (result+workspace)", warm, resultBytes + workspaceBytes);
        std::printf("  %-28s result=%zu workspace=%zu peakStack=%zu\n", "DFS retained split (bytes)", resultBytes, workspaceBytes,
            workspace.m_PeakStackSize);
    }
    if (graph.GetDirection() == GraphDirection::Undirected)
    {
        Measurement cold = MeasureMedian([&] {
            auto result = ConnectedComponents(graph);
            Check(result.HasValue() && result->m_ComponentCount == expectedComponents, caseName, "CC cold component count");
        });
        ConnectedComponentsResult reused;
        (void)ConnectedComponents(graph, reused);
        Measurement warm = MeasureMedian([&] {
            Check(ConnectedComponents(graph, reused).HasValue() && reused.m_ComponentCount == expectedComponents, caseName,
                "CC warm component count");
        });
        Check(warm.m_Allocations.m_Calls == 0, caseName, "CC warm allocates nothing");
        const std::size_t retained =
            RetainedBytes(reused.m_ComponentOf) + RetainedBytes(reused.m_Vertices) + RetainedBytes(reused.m_ComponentOffsets);
        PrintRow("CC cold", cold, NotRetained);
        PrintRow("CC warm (result reuse)", warm, retained);
    }
    if (measureTopologicalSort)
    {
        Measurement cold = MeasureMedian([&] {
            auto result = TopologicalSort(graph);
            Check(result.HasValue() && result->m_Order.size() == graph.GetVertexCount(), caseName, "Topo cold order size");
        });
        TopologicalSortResult reused;
        TopologicalSortWorkspace workspace;
        (void)TopologicalSort(graph, reused, workspace);
        Measurement warm = MeasureMedian([&] {
            Check(TopologicalSort(graph, reused, workspace).HasValue() && reused.m_Order.size() == graph.GetVertexCount(), caseName,
                "Topo warm order size");
        });
        Check(warm.m_Allocations.m_Calls == 0, caseName, "Topo warm allocates nothing");
        if (pEdgesForCheck != nullptr)
        {
            Check(SatisfiesAllEdges(reused, *pEdgesForCheck), caseName, "Topo order satisfies all edges");
        }
        const std::size_t resultBytes = RetainedBytes(reused.m_Order) + RetainedBytes(reused.m_Position);
        const std::size_t workspaceBytes = RetainedBytes(workspace.m_InDegree);
        PrintRow("Topo cold", cold, NotRetained);
        PrintRow("Topo warm (result+workspace)", warm, resultBytes + workspaceBytes);
        std::printf("  %-28s result=%zu workspace=%zu\n", "Topo retained split (bytes)", resultBytes, workspaceBytes);
    }
}

void RunSnapshotCase(const GraphCase& graphCase)
{
    // build は毎回新しい snapshot を作るので、中央値の計測でも各回の割当は同じです。
    Measurement build = MeasureMedian([&] {
        auto snapshot = AdjacencySnapshot::CreateFromEdges(graphCase.m_Direction, graphCase.m_VertexCount, graphCase.m_Edges);
        Check(snapshot.HasValue(), graphCase.m_pName, "snapshot build succeeds");
    });
    auto snapshot = AdjacencySnapshot::CreateFromEdges(graphCase.m_Direction, graphCase.m_VertexCount, graphCase.m_Edges);
    if (snapshot.HasValue() == false)
    {
        Check(false, graphCase.m_pName, "snapshot build succeeds");
        return;
    }
    const AdjacencySnapshot& graph = *snapshot;
    const std::size_t expectedArcs =
        graphCase.m_Direction == GraphDirection::Directed ? graphCase.m_Edges.size() : graphCase.m_Edges.size() * 2;
    Check(graph.GetArcCount() == expectedArcs, graphCase.m_pName, "arc count");
    PrintHeader(graphCase.m_pName, graph.GetVertexCount(), graph.GetArcCount());
    // snapshot の保持容量は offset（V + 1）と arc 終点（A）です。内部の容量は公開されていないため、要素数から求めます。
    PrintRow("build snapshot (edges)", build, (graph.GetVertexCount() + 1 + graph.GetArcCount()) * sizeof(std::size_t));
    MeasureAlgorithms(graphCase.m_pName, graph, graphCase.m_ExpectedReachedFromZero, graphCase.m_ExpectedComponentCount,
        graphCase.m_IsAcyclic, &graphCase.m_Edges);
}

// glTF 森: 4 分木（頂点 k の親は (k - 1) / 4）の頂点番号を固定 seed で並べ替え、親の番号が子より大きい場合を混ぜます。
// 既存 BuildGlobalTransforms は親を再帰で評価するため、深さが log4(V) に収まる形にしています。
std::string MakeGltfForestJson(std::size_t nodeCount, std::uint64_t seed, std::vector<AdjacencyEdge>& outEdges)
{
    std::vector<std::size_t> nodeOf(nodeCount);
    std::iota(nodeOf.begin(), nodeOf.end(), std::size_t{0});
    std::mt19937_64 random(seed);
    for (std::size_t index = nodeCount; index > 1; --index)
    {
        std::swap(nodeOf[index - 1], nodeOf[static_cast<std::size_t>(NextBelow(random, index))]);
    }
    std::vector<std::vector<std::size_t>> children(nodeCount);
    outEdges.clear();
    for (std::size_t heapIndex = 1; heapIndex < nodeCount; ++heapIndex)
    {
        const std::size_t parent = nodeOf[(heapIndex - 1) / 4];
        const std::size_t child = nodeOf[heapIndex];
        children[parent].push_back(child);
        outEdges.push_back({parent, child});
    }
    std::string json = R"json({ "asset": { "version": "2.0" }, "nodes": [)json";
    for (std::size_t node = 0; node < nodeCount; ++node)
    {
        json += node == 0 ? "{" : ",{";
        json += R"("translation": [1.0, 0.5, -0.25])";
        if (children[node].empty() == false)
        {
            json += R"(, "children": [)";
            for (std::size_t position = 0; position < children[node].size(); ++position)
            {
                json += (position == 0 ? "" : ",") + std::to_string(children[node][position]);
            }
            json += "]";
        }
        json += "}";
    }
    json += R"(], "scenes": [ { "nodes": [)" + std::to_string(nodeOf[0]) + "] } ] }";
    return json;
}

void RunGltfForestCase(std::size_t nodeCount)
{
    const char* caseName = "glTF forest (NodeHierarchyGraphView)";
    std::vector<AdjacencyEdge> edges;
    const std::string json = MakeGltfForestJson(nodeCount, 0x6754'3035ULL, edges);

    Raven::Gltf::JsonValue root;
    Measurement parse = MeasureMedian([&] {
        root = {};
        std::string error;
        Check(Raven::Gltf::JsonParser::Parse(json, root, &error), caseName, "JSON parse");
    });
    Raven::Gltf::NodeHierarchy hierarchy;
    Measurement buildHierarchy = MeasureMedian([&] {
        hierarchy = {};
        std::string error;
        Check(Raven::Gltf::NodeHierarchy::BuildFromJson(root, hierarchy, &error), caseName, "NodeHierarchy build");
    });
    std::size_t vertexCount = 0;
    Measurement buildView = MeasureMedian([&] {
        const Raven::Gltf::NodeHierarchyGraphView view(hierarchy);
        vertexCount = view.GetVertexCount();
    });
    const Raven::Gltf::NodeHierarchyGraphView view(hierarchy);
    std::size_t arcCount = 0;
    for (VertexIndex vertex = 0; vertex < view.GetVertexCount(); ++vertex)
    {
        arcCount += view.GetOutNeighbors(vertex).size();
    }
    Check(vertexCount == nodeCount && arcCount == nodeCount - 1, caseName, "view V / A");
    Check(buildView.m_Allocations.m_Calls == 0, caseName, "view construction allocates nothing");
    PrintHeader(caseName, vertexCount, arcCount);
    PrintRow("parse JSON (reference)", parse, NotRetained);
    PrintRow("build NodeHierarchy (ref.)", buildHierarchy, NotRetained);
    PrintRow("build view", buildView, sizeof(view));
    // BFS / DFS は頂点 0（並べ替え後のある Node）から子方向に到達する部分木だけを探索します。到達数は辺リストから独立に求めます。
    std::vector<std::vector<std::size_t>> adjacency(nodeCount);
    for (const AdjacencyEdge& edge : edges)
    {
        adjacency[edge.m_Source].push_back(edge.m_Target);
    }
    std::vector<std::size_t> pending{0};
    std::size_t reached = 0;
    while (pending.empty() == false)
    {
        const std::size_t vertex = pending.back();
        pending.pop_back();
        ++reached;
        pending.insert(pending.end(), adjacency[vertex].begin(), adjacency[vertex].end());
    }
    MeasureAlgorithms(caseName, view, reached, 0, true, &edges);
}

void PrintEnvironment()
{
#if defined(_MSC_VER) && !defined(__clang__)
    std::printf("compiler: MSVC %d\n", _MSC_VER);
#elif defined(__clang__)
    std::printf("compiler: clang %d.%d.%d\n", __clang_major__, __clang_minor__, __clang_patchlevel__);
#elif defined(__GNUC__)
    std::printf("compiler: g++ %d.%d.%d\n", __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__);
#endif
#ifdef NDEBUG
    std::printf("configuration: NDEBUG (optimized build expected)\n");
#else
    std::printf("configuration: assert enabled (timings are not representative)\n");
#endif
    std::printf("timing: median of %zu samples, steady_clock; allocations counted by replaced operator new\n", TimingSamples);
}
} // namespace

int main()
{
    PrintEnvironment();
    RunSnapshotCase(MakeChain(GraphDirection::Directed, 1'000'000));
    RunSnapshotCase(MakeChain(GraphDirection::Undirected, 1'000'000));
    RunSnapshotCase(MakeStar(100'000));
    RunSnapshotCase(MakeRandomSparse(GraphDirection::Directed, 200'000, 1'000'000, 0x4754'3035'0001ULL));
    RunSnapshotCase(MakeRandomSparse(GraphDirection::Undirected, 200'000, 1'000'000, 0x4754'3035'0002ULL));
    RunSnapshotCase(MakeDense(GraphDirection::Directed, 1'000));
    RunSnapshotCase(MakeDense(GraphDirection::Undirected, 1'000));
    RunGltfForestCase(100'000);

    if (g_FailureCount != 0)
    {
        std::printf("\nGraphBenchmarks: %d check(s) failed\n", g_FailureCount);
        return 1;
    }
    std::printf("\nGraphBenchmarks: all checks passed\n");
    return 0;
}
