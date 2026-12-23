// Graph Theory ロードマップ GT04（glTF NodeHierarchyGraphView）のテストです。
// ビルド: Graph/Core の GraphResult.cpp・AdjacencySnapshot.cpp に加え、glTF Node 階層の構築に必要な
// Raven/Gltf/NodeHierarchy.cpp・NodeHierarchyGraphView.cpp・GlbReader.cpp・Tests/GltfNodeHierarchySelfTests.cpp、
// Raven/Core/JsonParser.cpp・JsonLexicalReader.cpp を一緒にコンパイルしてリンクします。
// 新規の判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
// 既存の RunGltfNodeHierarchySelfTests は assert で判定するため、NDEBUG が無効な構成でだけ実行します。
#include "Raven/Gltf/GltfDocument.h"
#include "Raven/Gltf/JsonParser.h"
#include "Raven/Gltf/NodeHierarchy.h"
#include "Raven/Gltf/NodeHierarchyGraphView.h"
#include "Raven/Gltf/Tests/GltfNodeHierarchySelfTests.h"
#include "Raven/Graph/Core/GraphConcept.h"
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include "Raven/Graph/Dependency/TopologicalSort.h"
#include "Raven/Graph/Traversal/BreadthFirstSearch.h"
#include "Raven/Math/MathMatrix.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <numeric>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

using Raven::Gltf::InvalidGltfIndex;
using Raven::Gltf::Node;
using Raven::Gltf::NodeHierarchy;
using Raven::Gltf::NodeHierarchyGraphView;
using Raven::math::Mat4;
using namespace Raven::graph;

// 借用の規約: lvalue からは構築でき、rvalue（一時オブジェクト）からは構築できないこと。
static_assert(std::is_constructible_v<NodeHierarchyGraphView, const NodeHierarchy&>);
static_assert(std::is_constructible_v<NodeHierarchyGraphView, NodeHierarchy&>);
static_assert(std::is_constructible_v<NodeHierarchyGraphView, NodeHierarchy&&> == false);
static_assert(std::is_constructible_v<NodeHierarchyGraphView, const NodeHierarchy&&> == false);
// 暗黙変換で NodeHierarchy を view として渡せないこと（explicit 構築子）。
static_assert(std::is_convertible_v<const NodeHierarchy&, NodeHierarchyGraphView> == false);
static_assert(std::is_same_v<NodeHierarchyGraphView::VertexId, VertexIndex>);
static_assert(AdjacencyView<NodeHierarchyGraphView>);
static_assert(VertexIdentityView<NodeHierarchyGraphView>);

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

bool BuildHierarchy(const std::string& json, NodeHierarchy& outHierarchy)
{
    Raven::Gltf::JsonValue root;
    std::string error;
    if (Raven::Gltf::JsonParser::Parse(json, root, &error) == false)
    {
        std::printf("JSON parse error: %s\n", error.c_str());
        return false;
    }
    if (NodeHierarchy::BuildFromJson(root, outHierarchy, &error) == false)
    {
        std::printf("NodeHierarchy error: %s\n", error.c_str());
        return false;
    }
    return true;
}

// float 行列のビット単位の一致です。既存実装と同じ積（parentGlobal * local）を同じ被演算子で計算するため、
// 評価順が変わっても丸めを含めて完全に一致することを要求します。
bool BitwiseEqual(const Mat4& left, const Mat4& right)
{
    return std::memcmp(left.m, right.m, sizeof(left.m)) == 0;
}

// view の情報だけ（トポロジカル順序と親）を使い、既存の BuildGlobalTransforms とは独立に全 Node の global 行列を計算します。
// 既存実装は親を再帰的に先に評価しますが、ここでは Kahn 法の順序で前から 1 回ずつ評価します（再帰なし）。
bool BuildGlobalsByGraphOrder(const NodeHierarchy& hierarchy, std::vector<Mat4>& outGlobals)
{
    const NodeHierarchyGraphView view(hierarchy);
    GraphResult<TopologicalSortResult> sorted = TopologicalSort(view);
    if (sorted.HasValue() == false)
    {
        return false;
    }

    const std::vector<Node>& nodes = hierarchy.GetNodes();
    std::vector<Mat4> globals(nodes.size(), Mat4::Identity());
    std::vector<bool> isEvaluated(nodes.size(), false);
    for (const VertexIndex vertex : sorted->m_Order)
    {
        const std::optional<VertexIndex> parent = view.TryGetParent(vertex);
        if (parent.has_value() == false)
        {
            globals[vertex] = nodes[vertex].Transform.LocalMatrix;
        }
        else
        {
            // トポロジカル順序なら親は評価済みのはずです。未評価なら順序の契約違反として失敗にします。
            if (isEvaluated[*parent] == false)
            {
                return false;
            }
            globals[vertex] = globals[*parent] * nodes[vertex].Transform.LocalMatrix;
        }
        isEvaluated[vertex] = true;
    }

    outGlobals = std::move(globals);
    return true;
}

// 独立計算の結果と既存 BuildGlobalTransforms の結果を全 Node で比較します。
bool GlobalsMatchExisting(const NodeHierarchy& hierarchy)
{
    std::vector<Mat4> expected;
    std::string error;
    if (hierarchy.BuildGlobalTransforms(expected, &error) == false)
    {
        return false;
    }

    std::vector<Mat4> actual;
    if (BuildGlobalsByGraphOrder(hierarchy, actual) == false)
    {
        return false;
    }

    if (actual.size() != expected.size() || actual.size() != hierarchy.GetNodes().size())
    {
        return false;
    }
    for (std::size_t index = 0; index < actual.size(); ++index)
    {
        if (BitwiseEqual(actual[index], expected[index]) == false)
        {
            return false;
        }
    }
    return true;
}

// view が Node 階層と一致すること（頂点数、子の順序、親、ID round-trip）と、トポロジカル順序で親が子より先にあることを確認します。
bool ViewMatchesHierarchy(const NodeHierarchy& hierarchy)
{
    const NodeHierarchyGraphView view(hierarchy);
    const std::vector<Node>& nodes = hierarchy.GetNodes();
    if (view.GetVertexCount() != nodes.size() || view.GetDirection() != GraphDirection::Directed)
    {
        return false;
    }

    for (std::size_t index = 0; index < nodes.size(); ++index)
    {
        const std::span<const VertexIndex> children = view.GetOutNeighbors(index);
        if (std::ranges::equal(children, nodes[index].Children) == false)
        {
            return false;
        }
        // 子を複製せず、元の Children を直接借用していること。
        if (children.data() != nodes[index].Children.data())
        {
            return false;
        }

        const std::optional<VertexIndex> parent = view.TryGetParent(index);
        if (nodes[index].ParentIndex == InvalidGltfIndex)
        {
            if (parent.has_value() == true)
            {
                return false;
            }
        }
        else if (parent.has_value() == false || *parent != nodes[index].ParentIndex)
        {
            return false;
        }

        const std::optional<VertexIndex> roundTrip = view.TryGetVertexIndex(view.GetVertexId(index));
        if (roundTrip.has_value() == false || *roundTrip != index || view.GetVertexId(index) != index)
        {
            return false;
        }
    }
    if (view.TryGetVertexIndex(nodes.size()).has_value() == true || view.TryGetVertexIndex(InvalidGltfIndex).has_value() == true)
    {
        return false;
    }

    GraphResult<TopologicalSortResult> sorted = TopologicalSort(view);
    if (sorted.HasValue() == false || sorted->m_Order.size() != nodes.size())
    {
        return false;
    }
    // 順序制約は入力の Node 配列（Children）から直接検査します。
    for (std::size_t parentIndex = 0; parentIndex < nodes.size(); ++parentIndex)
    {
        for (const std::size_t childIndex : nodes[parentIndex].Children)
        {
            if (sorted->m_Position[parentIndex] >= sorted->m_Position[childIndex])
            {
                return false;
            }
        }
    }
    return true;
}

// Node 配列の内容のスナップショットです。view の使用前後で元データが変わらないことの確認に使います。
struct NodeSnapshot
{
    std::string m_Name;
    std::size_t m_ParentIndex = InvalidGltfIndex;
    std::vector<std::size_t> m_Children;
    const std::size_t* m_pChildrenData = nullptr;
    std::size_t m_MeshIndex = InvalidGltfIndex;
    std::size_t m_SkinIndex = InvalidGltfIndex;
    Mat4 m_LocalMatrix;
};

std::vector<NodeSnapshot> TakeSnapshot(const NodeHierarchy& hierarchy)
{
    std::vector<NodeSnapshot> snapshot;
    for (const Node& node : hierarchy.GetNodes())
    {
        NodeSnapshot entry;
        entry.m_Name = node.Name;
        entry.m_ParentIndex = node.ParentIndex;
        entry.m_Children = node.Children;
        entry.m_pChildrenData = node.Children.data();
        entry.m_MeshIndex = node.MeshIndex;
        entry.m_SkinIndex = node.SkinIndex;
        entry.m_LocalMatrix = node.Transform.LocalMatrix;
        snapshot.push_back(std::move(entry));
    }
    return snapshot;
}

bool SnapshotUnchanged(const NodeHierarchy& hierarchy, const std::vector<NodeSnapshot>& snapshot)
{
    const std::vector<Node>& nodes = hierarchy.GetNodes();
    if (nodes.size() != snapshot.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < nodes.size(); ++index)
    {
        const Node& node = nodes[index];
        const NodeSnapshot& entry = snapshot[index];
        if (node.Name != entry.m_Name || node.ParentIndex != entry.m_ParentIndex || node.Children != entry.m_Children
            || node.Children.data() != entry.m_pChildrenData || node.MeshIndex != entry.m_MeshIndex || node.SkinIndex != entry.m_SkinIndex
            || BitwiseEqual(node.Transform.LocalMatrix, entry.m_LocalMatrix) == false)
        {
            return false;
        }
    }
    return true;
}

// 空の階層（nodes なし）: 頂点 0、順序は空で成功、global 行列も空。
void TestIntegrationForest()
{
    NodeHierarchy hierarchy;
    const std::string json = R"json({"asset":{"version":"2.0"},"nodes":[{"children":[1,2]},{"children":[3]},{"children":[4]},{},{},{"children":[6]},{}]})json";
    if (BuildHierarchy(json, hierarchy) == false)
    {
        Check(false, "EI101 build");
        return;
    }
    const NodeHierarchyGraphView view(hierarchy);
    const auto first = Raven::graph::BreadthFirstSearch(view, 0);
    const auto second = Raven::graph::BreadthFirstSearch(view, 5);
    const auto order = Raven::graph::TopologicalSort(view);
    Check(view.GetVertexCount() == 7 && first.HasValue() && second.HasValue() &&
        first->m_Order == std::vector<Raven::graph::VertexIndex>{0, 1, 2, 3, 4} &&
        second->m_Order == std::vector<Raven::graph::VertexIndex>{5, 6}, "EI101 forest components");
    Check(order.HasValue() && order->m_Order == std::vector<Raven::graph::VertexIndex>{0, 5, 1, 2, 6, 3, 4},
        "EI101 parent-before-child");
    Check(GlobalsMatchExisting(hierarchy), "EI101 global transforms");
}
void TestIntegrationInvalidHierarchies()
{
    const std::vector<std::string> invalid = {
        R"([{"children":[1,1]},{}])",
        R"([{"children":[2]},{}])",
        R"([{"children":[2]},{"children":[2]},{}])",
        R"([{"children":[0]}])",
        R"([{"children":[1]},{"children":[2]},{"children":[0]}])"
    };
    for (const auto& nodes : invalid)
    {
        Raven::Gltf::JsonValue root;
        std::string error;
        NodeHierarchy hierarchy;
        const std::string json = R"({"asset":{"version":"2.0"},"nodes":)" + nodes + "}";
        Check(Raven::Gltf::JsonParser::Parse(json, root, &error) &&
            NodeHierarchy::BuildFromJson(root, hierarchy, &error) == false, "EI102 invalid forest rejected");
    }
}

void TestIntegrationForestScale()
{
    for (const std::size_t count : {1u, 1024u, 16384u})
    {
        for (const bool isBalanced : {false, true})
        {
            std::string json = R"({"asset":{"version":"2.0"},"nodes":[)";
            for (std::size_t index = 0; index < count; ++index)
            {
                if (index != 0)
                {
                    json += ",";
                }
                const std::size_t i = count - 1 - index;
                const std::size_t left = isBalanced ? 2 * i + 1 : i + 1;
                json += "{";
                if (left < count)
                {
                    json += R"("children":[)" + std::to_string(count - 1 - left);
                    if (isBalanced && left + 1 < count)
                    {
                        json += "," + std::to_string(count - 2 - left);
                    }
                    json += "]";
                }
                json += "}";
            }
            json += "]}";
            NodeHierarchy hierarchy;
            if (BuildHierarchy(json, hierarchy) == false)
            {
                Check(false, "EI103 hierarchy build");
                continue;
            }
            const NodeHierarchyGraphView view(hierarchy);
            const auto start = std::chrono::steady_clock::now();
            const auto first = Raven::graph::BreadthFirstSearch(view, static_cast<Raven::graph::VertexIndex>(count - 1));
            const auto second = Raven::graph::BreadthFirstSearch(view, static_cast<Raven::graph::VertexIndex>(count - 1));
            const auto elapsed = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
            Check(first.HasValue() && second.HasValue() && first->m_Order.size() == count &&
                first->m_Order == second->m_Order, "EI103 repeatable traversal");
            if (first.HasValue())
            {
                auto sorted = first->m_Order;
                std::sort(sorted.begin(), sorted.end());
                Check(std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end(), "EI103 one visit per vertex");
            }
            std::printf("EI103 count=%zu balanced=%d traversal_pair_us=%.3f\n", count, isBalanced, elapsed);
        }
    }
}
void TestEmptyHierarchy()
{
    NodeHierarchy hierarchy;
    Check(BuildHierarchy(R"json({ "asset": { "version": "2.0" } })json", hierarchy), "empty: build");
    const NodeHierarchyGraphView view(hierarchy);
    Check(view.GetVertexCount() == 0, "empty: vertex count");
    Check(view.TryGetVertexIndex(0).has_value() == false, "empty: id 0 rejected");
    GraphResult<TopologicalSortResult> sorted = TopologicalSort(view);
    Check(sorted.HasValue() == true && sorted->m_Order.empty() == true, "empty: topological order");
    Check(ViewMatchesHierarchy(hierarchy), "empty: view matches");
    Check(GlobalsMatchExisting(hierarchy), "empty: globals match");
}

// 複数 root、孤立 Node、親より小さい index の子（後方 index）、scene に含まれない Node、TRS と matrix の混在を含む階層です。
//   0 (scene root, translation) -> 3 (matrix) -> 5 (translation)
//                              -> 1 (rotation)
//   2 (孤立, scale, scene 外)
//   6 (scene 外 root, translation) -> 4 (後方 index, rotation + scale) -> 7 (translation)
void TestMixedForest()
{
    const std::string json = R"json(
{
  "asset": { "version": "2.0" },
  "nodes": [
    { "name": "SceneRoot", "translation": [1.0, 0.0, 0.0], "children": [3, 1] },
    { "name": "Rotated", "rotation": [0.0, 0.0, 0.70710678118, 0.70710678118] },
    { "name": "Isolated", "scale": [2.0, 2.0, 2.0] },
    {
      "name": "MatrixNode",
      "matrix": [
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 2.0, 0.0, 1.0
      ],
      "children": [5]
    },
    { "name": "BackwardChild", "rotation": [0.0, 0.70710678118, 0.0, 0.70710678118], "scale": [1.0, 3.0, 1.0], "children": [7] },
    { "name": "Leaf", "translation": [0.0, 0.0, 3.0] },
    { "name": "OutsideRoot", "translation": [0.0, -5.0, 0.0], "children": [4] },
    { "name": "OutsideLeaf", "translation": [1.0, 1.0, 1.0] }
  ],
  "scenes": [ { "nodes": [0] } ],
  "scene": 0
}
)json";

    NodeHierarchy hierarchy;
    if (BuildHierarchy(json, hierarchy) == false)
    {
        Check(false, "mixed: build");
        return;
    }
    const std::vector<NodeSnapshot> before = TakeSnapshot(hierarchy);
    const NodeHierarchyGraphView view(hierarchy);

    Check(view.GetVertexCount() == 8, "mixed: all nodes are vertices (including isolated and outside scene)");
    Check(std::ranges::equal(view.GetOutNeighbors(0), std::vector<VertexIndex>{ 3, 1 }), "mixed: children order of node 0");
    Check(view.GetOutNeighbors(2).empty() == true, "mixed: isolated node has no children");
    Check(std::ranges::equal(view.GetOutNeighbors(6), std::vector<VertexIndex>{ 4 }), "mixed: backward child of node 6");
    Check(view.TryGetParent(0).has_value() == false && view.TryGetParent(2).has_value() == false && view.TryGetParent(6).has_value() == false,
        "mixed: roots have no parent");
    Check(view.TryGetParent(4) == std::optional<VertexIndex>(6) && view.TryGetParent(7) == std::optional<VertexIndex>(4)
            && view.TryGetParent(5) == std::optional<VertexIndex>(3),
        "mixed: parents");
    Check(ViewMatchesHierarchy(hierarchy), "mixed: view matches hierarchy");

    // Kahn 法の手計算: 初期 root は昇順で 0, 2, 6。以後 FIFO・children 順で 3, 1（0 の子）、4（6 の子）、5（3 の子）、7（4 の子）。
    GraphResult<TopologicalSortResult> sorted = TopologicalSort(view);
    Check(sorted.HasValue() == true && sorted->m_Order == std::vector<VertexIndex>{ 0, 2, 6, 3, 1, 4, 5, 7 }, "mixed: hand-computed Kahn order");

    // scene root からの BFS: scene 外の Node（2, 4, 6, 7）は頂点だが到達しない。到達した Node の BFS 親は glTF の親と一致する。
    GraphResult<BreadthFirstSearchResult> reached = BreadthFirstSearch(view, 0);
    if (reached.HasValue() == false)
    {
        Check(false, "mixed: bfs from scene root");
    }
    else
    {
        Check(reached->m_Order == std::vector<VertexIndex>{ 0, 3, 1, 5 }, "mixed: bfs order from scene root");
        Check(reached->IsReached(2) == false && reached->IsReached(4) == false && reached->IsReached(6) == false && reached->IsReached(7) == false,
            "mixed: nodes outside scene are not reached");
        Check(reached->m_Parent[3] == 0 && reached->m_Parent[1] == 0 && reached->m_Parent[5] == 3, "mixed: bfs parents equal glTF parents");
    }

    Check(GlobalsMatchExisting(hierarchy), "mixed: globals by graph order equal BuildGlobalTransforms");

    // 手計算との照合（許容誤差つき）: Leaf の global 平行移動は (1,0,0) + (0,2,0) + (0,0,3) = (1,2,3)。
    // OutsideLeaf: (0,-5,0) + R_y(90°) * S(1,3,1) * (1,1,1) = (0,-5,0) + R_y(90°) * (1,3,1) = (0,-5,0) + (1,3,-1) = (1,-2,-1)。
    std::vector<Mat4> globals;
    if (BuildGlobalsByGraphOrder(hierarchy, globals) == true && globals.size() == 8)
    {
        const auto near = [](float left, float right) {
            return std::fabs(left - right) <= 1.0e-4f;
        };
        Check(near(globals[5][0][3], 1.0f) && near(globals[5][1][3], 2.0f) && near(globals[5][2][3], 3.0f), "mixed: leaf translation by hand");
        Check(near(globals[7][0][3], 1.0f) && near(globals[7][1][3], -2.0f) && near(globals[7][2][3], -1.0f), "mixed: outside leaf translation by hand");
    }
    else
    {
        Check(false, "mixed: globals by graph order");
    }

    Check(SnapshotUnchanged(hierarchy, before), "mixed: source nodes unchanged after view use");
}

// 深い鎖（後方 index）: root は最大番号の Node、各 Node の子は 1 つ小さい番号。既存実装の再帰とグラフ順序の結果を比較します。
void TestDeepBackwardChain()
{
    constexpr std::size_t nodeCount = 2000;
    std::string json = R"json({ "asset": { "version": "2.0" }, "nodes": [)json";
    for (std::size_t index = 0; index < nodeCount; ++index)
    {
        if (index != 0)
        {
            json += ",";
        }
        json += R"({ "translation": [0.5, 0.25, -0.125], "rotation": [0.0, 0.0, 0.0499791692, 0.998750260])";
        if (index != 0)
        {
            json += R"(, "children": [)" + std::to_string(index - 1) + "]";
        }
        json += " }";
    }
    json += "] }";

    NodeHierarchy hierarchy;
    if (BuildHierarchy(json, hierarchy) == false)
    {
        Check(false, "chain: build");
        return;
    }
    const std::vector<NodeSnapshot> before = TakeSnapshot(hierarchy);
    Check(ViewMatchesHierarchy(hierarchy), "chain: view matches hierarchy");

    const NodeHierarchyGraphView view(hierarchy);
    GraphResult<TopologicalSortResult> sorted = TopologicalSort(view);
    bool isDescending = sorted.HasValue() == true && sorted->m_Order.size() == nodeCount;
    for (std::size_t position = 0; isDescending == true && position < nodeCount; ++position)
    {
        isDescending = sorted->m_Order[position] == nodeCount - 1 - position;
    }
    Check(isDescending, "chain: order is root first (descending index)");
    Check(GlobalsMatchExisting(hierarchy), "chain: globals match");
    Check(SnapshotUnchanged(hierarchy, before), "chain: source nodes unchanged");
}

std::string FormatFloat(float value)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.9g", static_cast<double>(value));
    return buffer;
}

// 固定 seed の乱数森: Node 番号をランダムに並べ替えた上で親を割り当てるため、親の番号が子より大きい場合と小さい場合が混在します。
// TRS / matrix をランダムに選び、scene は root の一部だけを列挙します（scene 外の木を残す）。
void TestRandomForests()
{
    std::mt19937 random(20261215u);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    std::uniform_int_distribution<int> coin(0, 3);
    int matched = 0;
    constexpr int forestCount = 200;

    for (int trial = 0; trial < forestCount; ++trial)
    {
        const std::size_t nodeCount = static_cast<std::size_t>(trial % 40);
        std::vector<std::size_t> permutation(nodeCount);
        std::iota(permutation.begin(), permutation.end(), std::size_t{ 0 });
        std::shuffle(permutation.begin(), permutation.end(), random);

        // permutation 上で先に現れる Node だけを親にできる（森になり cycle は作られない）。
        std::vector<std::vector<std::size_t>> children(nodeCount);
        std::vector<bool> hasParent(nodeCount, false);
        for (std::size_t position = 1; position < nodeCount; ++position)
        {
            if (coin(random) == 0)
            {
                continue;
            }
            std::uniform_int_distribution<std::size_t> pick(0, position - 1);
            const std::size_t parent = permutation[pick(random)];
            const std::size_t child = permutation[position];
            children[parent].push_back(child);
            hasParent[child] = true;
        }

        std::string json = R"json({ "asset": { "version": "2.0" }, "nodes": [)json";
        for (std::size_t index = 0; index < nodeCount; ++index)
        {
            if (index != 0)
            {
                json += ",";
            }
            json += "{";
            if (coin(random) == 0)
            {
                json += R"("matrix": [)";
                for (int element = 0; element < 16; ++element)
                {
                    // 最下行（glTF column-major の 3, 7, 11, 15 番目）は同次座標の (0, 0, 0, 1) にします。
                    float value = unit(random);
                    if (element == 3 || element == 7 || element == 11)
                    {
                        value = 0.0f;
                    }
                    if (element == 15)
                    {
                        value = 1.0f;
                    }
                    json += (element == 0 ? "" : ",") + FormatFloat(value);
                }
                json += "]";
            }
            else
            {
                json += R"("translation": [)" + FormatFloat(unit(random)) + "," + FormatFloat(unit(random)) + "," + FormatFloat(unit(random)) + "]";
                json += R"(, "rotation": [)" + FormatFloat(unit(random)) + "," + FormatFloat(unit(random)) + "," + FormatFloat(unit(random)) + ","
                    + FormatFloat(unit(random) + 2.0f) + "]";
                json += R"(, "scale": [)" + FormatFloat(unit(random) + 1.5f) + "," + FormatFloat(unit(random) + 1.5f) + "," + FormatFloat(unit(random) + 1.5f)
                    + "]";
            }
            if (children[index].empty() == false)
            {
                json += R"(, "children": [)";
                for (std::size_t position = 0; position < children[index].size(); ++position)
                {
                    json += (position == 0 ? "" : ",") + std::to_string(children[index][position]);
                }
                json += "]";
            }
            json += "}";
        }
        json += R"(], "scenes": [ { "nodes": [)";
        bool isFirstRoot = true;
        for (std::size_t index = 0; index < nodeCount; ++index)
        {
            if (hasParent[index] == false && index % 2 == 0)
            {
                json += (isFirstRoot == true ? "" : ",") + std::to_string(index);
                isFirstRoot = false;
            }
        }
        json += "] } ] }";

        NodeHierarchy hierarchy;
        if (BuildHierarchy(json, hierarchy) == false)
        {
            Check(false, "random: build");
            continue;
        }
        const std::vector<NodeSnapshot> before = TakeSnapshot(hierarchy);
        if (ViewMatchesHierarchy(hierarchy) == true && GlobalsMatchExisting(hierarchy) == true && SnapshotUnchanged(hierarchy, before) == true)
        {
            ++matched;
        }
    }
    Check(matched == forestCount, "random: all forests match (view, globals, source unchanged)");
}
}

int main()
{
    TestIntegrationForest();
    TestIntegrationInvalidHierarchies();
    TestIntegrationForestScale();
    TestEmptyHierarchy();
    TestMixedForest();
    TestDeepBackwardChain();
    TestRandomForests();

#ifndef NDEBUG
    // 既存の glTF Node 階層回帰（TRS / matrix、座標変換、cycle 拒否、matrix と TRS の排他）。assert で判定するため Debug 構成でのみ有効です。
    Raven::tests::RunGltfNodeHierarchySelfTests();
    std::printf("RunGltfNodeHierarchySelfTests: executed (assert enabled)\n");
#else
    std::printf("RunGltfNodeHierarchySelfTests: skipped (NDEBUG; assert-based)\n");
#endif

    if (g_FailureCount != 0)
    {
        std::printf("GraphGltfIntegrationTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("GraphGltfIntegrationTests: all checks passed\n");
    return 0;
}
