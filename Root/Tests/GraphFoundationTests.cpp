// Graph Theory ロードマップ GT01（Graph View 基盤と AdjacencySnapshot）のテストです。
// ビルド: Raven/Graph/Core/GraphResult.cpp と Raven/Graph/Core/AdjacencySnapshot.cpp を一緒にコンパイルしてリンクします。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
#include "Raven/Graph/Core/AdjacencySnapshot.h"
#include "Raven/Graph/Core/GraphConcept.h"
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <random>
#include <ranges>
#include <span>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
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
bool FailsWith(const GraphResult<TValue>& result, GraphStatus status)
{
    return result.HasValue() == false && result.GetError().m_Status == status && result.GetStatus() == status;
}

template<class TValue>
bool FailsWith(const GraphResult<TValue>& result, GraphStatus status, std::uint64_t element)
{
    return FailsWith(result, status) == true && result.GetError().m_Element == element;
}

// span の内容が期待した列と一致するかを比べます（隣接順も含めて比較します）。
bool NeighborsEqual(std::span<const VertexIndex> actual, std::initializer_list<VertexIndex> expected)
{
    return std::ranges::equal(actual, expected);
}

// ---------------------------------------------------------------------------------------------------------------------
// concept 適合確認用の型
// ---------------------------------------------------------------------------------------------------------------------

// 疎な識別子（任意の 64bit 値）を持つテスト adapter です。AdjacencySnapshot を借用し、ID ↔ 添字の変換表を持ちます。
// 構築境界で ID の重複を拒否します（GT00 Baseline §3「疎 ID はテスト adapter で確認」）。
class SparseIdGraphView
{
public:
    using VertexId = std::uint64_t;

    // ids[i] が頂点 i の識別子です。要素数が頂点数と異なれば InvalidConnectivity、重複があれば後から現れた頂点の添字で
    // DuplicateVertexId を返します。
    static GraphResult<SparseIdGraphView> Create(const AdjacencySnapshot& snapshot, std::span<const VertexId> ids)
    {
        if (ids.size() != snapshot.GetVertexCount())
        {
            return MakeGraphError(GraphStatus::InvalidConnectivity);
        }
        std::unordered_map<VertexId, VertexIndex> indices;
        indices.reserve(ids.size());
        for (VertexIndex index = 0; index < ids.size(); ++index)
        {
            const bool isInserted = indices.emplace(ids[index], index).second;
            if (isInserted == false)
            {
                return MakeGraphError(GraphStatus::DuplicateVertexId, index);
            }
        }
        return SparseIdGraphView(snapshot, std::vector<VertexId>(ids.begin(), ids.end()), std::move(indices));
    }
    // 一時オブジェクトからの借用は禁止します。
    static GraphResult<SparseIdGraphView> Create(AdjacencySnapshot&& snapshot, std::span<const VertexId> ids) = delete;

    std::size_t GetVertexCount() const noexcept
    {
        return m_pSnapshot->GetVertexCount();
    }

    GraphDirection GetDirection() const noexcept
    {
        return m_pSnapshot->GetDirection();
    }

    std::span<const VertexIndex> GetOutNeighbors(VertexIndex index) const
    {
        return m_pSnapshot->GetOutNeighbors(index);
    }

    VertexId GetVertexId(VertexIndex index) const
    {
        return m_Ids[index];
    }

    std::optional<VertexIndex> TryGetVertexIndex(VertexId id) const
    {
        const auto found = m_Indices.find(id);
        if (found == m_Indices.end())
        {
            return std::nullopt;
        }
        return found->second;
    }

private:
    SparseIdGraphView(const AdjacencySnapshot& snapshot, std::vector<VertexId>&& ids, std::unordered_map<VertexId, VertexIndex>&& indices) : m_pSnapshot(&snapshot), m_Ids(std::move(ids)), m_Indices(std::move(indices))
    {
    }

    const AdjacencySnapshot* m_pSnapshot = nullptr;
    std::vector<VertexId> m_Ids;
    std::unordered_map<VertexId, VertexIndex> m_Indices;
};

// 隣接を span ではなく、遅延評価の input range（views::transform）で返す view です。
// AdjacencyView が span などの連続配列を要求しないことを確認します。頂点 v の出隣接は (v + 1) mod V の 1 件だけの有向閉路です。
class CycleRangeView
{
public:
    explicit CycleRangeView(std::size_t vertexCount) : m_VertexCount(vertexCount)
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
        const std::size_t vertexCount = m_VertexCount;
        return std::views::iota(index, index + 1) | std::views::transform([vertexCount](VertexIndex value)
        {
            return static_cast<VertexIndex>((value + 1) % vertexCount);
        });
    }

private:
    std::size_t m_VertexCount = 0;
};

// 不適合: 頂点数の型が std::size_t ではありません。
struct WrongCountType
{
    int GetVertexCount() const
    {
        return 0;
    }
};

// 不適合: GetDirection がありません。
struct MissingDirection
{
    std::size_t GetVertexCount() const
    {
        return 0;
    }

    std::span<const VertexIndex> GetOutNeighbors(VertexIndex) const
    {
        return {};
    }
};

// 不適合: 隣接の要素型が VertexIndex ではありません。
struct WrongNeighborType
{
    std::size_t GetVertexCount() const
    {
        return 0;
    }

    GraphDirection GetDirection() const
    {
        return GraphDirection::Directed;
    }

    std::span<const int> GetOutNeighbors(VertexIndex) const
    {
        return {};
    }
};

// 不適合: 隣接が range ではありません。
struct NeighborNotRange
{
    std::size_t GetVertexCount() const
    {
        return 0;
    }

    GraphDirection GetDirection() const
    {
        return GraphDirection::Directed;
    }

    VertexIndex GetOutNeighbors(VertexIndex) const
    {
        return 0;
    }
};

// 不適合（VertexIdentityView）: VertexId 型がありません。
struct MissingVertexIdType
{
    std::size_t GetVertexCount() const
    {
        return 0;
    }
};

// 不適合（VertexIdentityView）: TryGetVertexIndex が optional を返しません。
struct WrongTryGetType
{
    using VertexId = int;

    std::size_t GetVertexCount() const
    {
        return 0;
    }

    VertexId GetVertexId(VertexIndex) const
    {
        return 0;
    }

    VertexIndex TryGetVertexIndex(VertexId) const
    {
        return 0;
    }
};

static_assert(DenseVertexView<AdjacencySnapshot>);
static_assert(AdjacencyView<AdjacencySnapshot>);
static_assert(VertexIdentityView<AdjacencySnapshot>);
static_assert(AdjacencyView<SparseIdGraphView>);
static_assert(VertexIdentityView<SparseIdGraphView>);
static_assert(AdjacencyView<CycleRangeView>);
static_assert(VertexIdentityView<CycleRangeView> == false);
static_assert(DenseVertexView<WrongCountType> == false);
static_assert(AdjacencyView<MissingDirection> == false);
static_assert(AdjacencyView<WrongNeighborType> == false);
static_assert(AdjacencyView<NeighborNotRange> == false);
static_assert(DenseVertexView<MissingVertexIdType> == true);
static_assert(VertexIdentityView<MissingVertexIdType> == false);
static_assert(VertexIdentityView<WrongTryGetType> == false);

// 借用寿命: snapshot の一時オブジェクトから span を取り出す呼び出しと、adapter の rvalue からの構築は禁止されています。
template<class TSnapshot>
concept CanBorrowNeighbors = requires(TSnapshot&& snapshot) {
    std::forward<TSnapshot>(snapshot).GetOutNeighbors(VertexIndex{0});
};
static_assert(CanBorrowNeighbors<const AdjacencySnapshot&>);
static_assert(CanBorrowNeighbors<AdjacencySnapshot&>);
static_assert(CanBorrowNeighbors<AdjacencySnapshot&&> == false);
static_assert(CanBorrowNeighbors<const AdjacencySnapshot&&> == false);

template<class TSnapshot>
concept CanCreateSparseView = requires(TSnapshot&& snapshot, std::span<const std::uint64_t> ids) {
    SparseIdGraphView::Create(std::forward<TSnapshot>(snapshot), ids);
};
static_assert(CanCreateSparseView<const AdjacencySnapshot&>);
static_assert(CanCreateSparseView<AdjacencySnapshot&&> == false);

// ---------------------------------------------------------------------------------------------------------------------
// テスト本体
// ---------------------------------------------------------------------------------------------------------------------

void TestResultType()
{
    const GraphResult<int> success = 7;
    Check(success.HasValue() == true && *success == 7 && success.GetStatus() == GraphStatus::Success, "result: value");
    const GraphResult<int> failure = MakeGraphError(GraphStatus::CycleDetected, 3);
    Check(FailsWith(failure, GraphStatus::CycleDetected, 3), "result: failure carries status and element");
    Check(static_cast<bool>(failure) == false, "result: failure converts to false");
    const GraphResult<void> voidSuccess;
    Check(voidSuccess.HasValue() == true && voidSuccess.GetStatus() == GraphStatus::Success, "result<void>: default success");
    const GraphResult<void> voidFailure = MakeGraphError(GraphStatus::InvalidDirection);
    Check(FailsWith(voidFailure, GraphStatus::InvalidDirection, GraphError::NoElement), "result<void>: failure");
    Check(GetGraphStatusName(GraphStatus::DuplicateVertexId) == std::string_view("DuplicateVertexId"), "result: status name");
    Check(GetGraphStatusName(GraphStatus::Success) == std::string_view("Success"), "result: success name");
}

void TestEmptyGraph()
{
    const AdjacencySnapshot defaultSnapshot;
    Check(defaultSnapshot.GetVertexCount() == 0 && defaultSnapshot.GetArcCount() == 0, "empty: default constructed");
    Check(defaultSnapshot.TryGetVertexIndex(0).has_value() == false, "empty: no vertex id is valid");

    const GraphResult<AdjacencySnapshot> fromEdges = AdjacencySnapshot::CreateFromEdges(GraphDirection::Undirected, 0, {});
    Check(fromEdges.HasValue() == true && fromEdges->GetVertexCount() == 0 && fromEdges->GetDirection() == GraphDirection::Undirected, "empty: from edges");

    const std::array<std::size_t, 1> offsets{0};
    const GraphResult<AdjacencySnapshot> fromAdjacency = AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Directed, offsets, {});
    Check(fromAdjacency.HasValue() == true && fromAdjacency->GetVertexCount() == 0, "empty: from adjacency");
}

void TestIsolatedVertices()
{
    // 頂点 0, 2, 4 は孤立頂点です。孤立頂点も頂点数と ID mapping に含まれます。
    const std::array<AdjacencyEdge, 1> edges{AdjacencyEdge{1, 3}};
    const GraphResult<AdjacencySnapshot> result = AdjacencySnapshot::CreateFromEdges(GraphDirection::Undirected, 5, edges);
    Check(result.HasValue() == true, "isolated: created");
    if (result.HasValue() == false)
    {
        return;
    }
    const AdjacencySnapshot& snapshot = *result;
    Check(snapshot.GetVertexCount() == 5 && snapshot.GetArcCount() == 2, "isolated: counts");
    Check(snapshot.GetOutNeighbors(0).empty() == true && snapshot.GetOutNeighbors(2).empty() == true && snapshot.GetOutNeighbors(4).empty() == true, "isolated: no neighbors");
    Check(NeighborsEqual(snapshot.GetOutNeighbors(1), {3}) && NeighborsEqual(snapshot.GetOutNeighbors(3), {1}), "isolated: undirected edge has two arcs");
    for (VertexIndex index = 0; index < snapshot.GetVertexCount(); ++index)
    {
        Check(snapshot.TryGetVertexIndex(snapshot.GetVertexId(index)) == index, "isolated: dense id round-trip");
    }
    Check(snapshot.TryGetVertexIndex(5).has_value() == false, "isolated: out-of-range id rejected");
}

void TestDirectedOrderAndParallelEdges()
{
    // 並行辺 0→1 を 2 本保存し、隣接順は入力順です。
    const std::array<AdjacencyEdge, 4> edges{AdjacencyEdge{0, 2}, AdjacencyEdge{0, 1}, AdjacencyEdge{2, 0}, AdjacencyEdge{0, 1}};
    const GraphResult<AdjacencySnapshot> result = AdjacencySnapshot::CreateFromEdges(GraphDirection::Directed, 3, edges);
    Check(result.HasValue() == true, "directed: created");
    if (result.HasValue() == false)
    {
        return;
    }
    Check(result->GetDirection() == GraphDirection::Directed && result->GetArcCount() == 4, "directed: one arc per edge");
    Check(NeighborsEqual(result->GetOutNeighbors(0), {2, 1, 1}), "directed: parallel edges kept in input order");
    Check(result->GetOutNeighbors(1).empty() == true, "directed: no reverse arc");
    Check(NeighborsEqual(result->GetOutNeighbors(2), {0}), "directed: back edge");
}

void TestUndirectedParallelAndSelfLoop()
{
    // 無向の並行辺 0-1 を 2 本、自己ループ 1-1 を 1 本です。自己ループは同じ頂点に 2 arc（次数 2）を作ります。
    const std::array<AdjacencyEdge, 3> edges{AdjacencyEdge{0, 1}, AdjacencyEdge{1, 1}, AdjacencyEdge{1, 0}};
    const GraphResult<AdjacencySnapshot> result = AdjacencySnapshot::CreateFromEdges(GraphDirection::Undirected, 2, edges);
    Check(result.HasValue() == true, "undirected: created");
    if (result.HasValue() == false)
    {
        return;
    }
    Check(result->GetArcCount() == 6, "undirected: two arcs per edge including self loop");
    Check(NeighborsEqual(result->GetOutNeighbors(0), {1, 1}), "undirected: parallel edges kept");
    Check(NeighborsEqual(result->GetOutNeighbors(1), {0, 1, 1, 0}), "undirected: self loop contributes two arcs");

    // 有向の自己ループは 1 arc です。
    const std::array<AdjacencyEdge, 1> loop{AdjacencyEdge{0, 0}};
    const GraphResult<AdjacencySnapshot> directed = AdjacencySnapshot::CreateFromEdges(GraphDirection::Directed, 1, loop);
    Check(directed.HasValue() == true && directed->GetArcCount() == 1 && NeighborsEqual(directed->GetOutNeighbors(0), {0}), "directed: self loop is one arc");
}

void TestCreateFromAdjacency()
{
    // 無向: 0-1, 0-1（並行）, 1-2, 2-2（自己ループ = 2 arc）。隣接順は入力どおり保存します。
    const std::array<std::size_t, 4> offsets{0, 2, 5, 8};
    const std::array<VertexIndex, 8> targets{1, 1, 2, 0, 0, 2, 1, 2};
    const GraphResult<AdjacencySnapshot> result = AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Undirected, offsets, targets);
    Check(result.HasValue() == true, "adjacency: valid undirected accepted");
    if (result.HasValue() == true)
    {
        Check(NeighborsEqual(result->GetOutNeighbors(1), {2, 0, 0}), "adjacency: order preserved");
        Check(NeighborsEqual(result->GetOutNeighbors(2), {2, 1, 2}), "adjacency: self loop arcs preserved");
    }

    // 有向では対称性を要求しません。
    const std::array<std::size_t, 3> directedOffsets{0, 1, 1};
    const std::array<VertexIndex, 1> directedTargets{1};
    Check(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Directed, directedOffsets, directedTargets).HasValue() == true, "adjacency: directed needs no symmetry");
}

void TestInvalidInput()
{
    // 辺リストの範囲外端点は、その辺の位置で InvalidVertex です。
    const std::array<AdjacencyEdge, 2> outOfRange{AdjacencyEdge{0, 1}, AdjacencyEdge{1, 2}};
    Check(FailsWith(AdjacencySnapshot::CreateFromEdges(GraphDirection::Directed, 2, outOfRange), GraphStatus::InvalidVertex, 1), "invalid: edge endpoint out of range");

    // offset 配列の形。
    const std::array<VertexIndex, 1> oneTarget{0};
    Check(FailsWith(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Directed, {}, {}), GraphStatus::InvalidConnectivity, GraphError::NoElement), "invalid: empty offsets");
    const std::array<std::size_t, 2> nonZeroFirst{1, 1};
    Check(FailsWith(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Directed, nonZeroFirst, oneTarget), GraphStatus::InvalidConnectivity, GraphError::NoElement), "invalid: first offset not zero");
    const std::array<std::size_t, 2> wrongLast{0, 2};
    Check(FailsWith(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Directed, wrongLast, oneTarget), GraphStatus::InvalidConnectivity, GraphError::NoElement), "invalid: last offset mismatch");
    const std::array<std::size_t, 4> decreasing{0, 2, 1, 2};
    const std::array<VertexIndex, 2> twoTargets{0, 0};
    Check(FailsWith(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Directed, decreasing, twoTargets), GraphStatus::InvalidConnectivity, 1), "invalid: decreasing offsets");

    // 範囲外の arc 終点は、その arc 位置で InvalidVertex です。
    const std::array<std::size_t, 3> offsets{0, 1, 2};
    const std::array<VertexIndex, 2> badTarget{1, 2};
    Check(FailsWith(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Directed, offsets, badTarget), GraphStatus::InvalidVertex, 1), "invalid: arc target out of range");

    // 無向の非対称: 0→1 があるのに 1→0 がありません。
    const std::array<std::size_t, 3> asymmetricOffsets{0, 1, 1};
    const std::array<VertexIndex, 1> asymmetricTargets{1};
    Check(FailsWith(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Undirected, asymmetricOffsets, asymmetricTargets), GraphStatus::InvalidConnectivity, 0), "invalid: undirected asymmetric arc");

    // 無向の多重度の非対称: 0→1 が 2 本、1→0 が 1 本です（arc の総数は偶数でも拒否します）。
    const std::array<std::size_t, 4> multiplicityOffsets{0, 2, 3, 4};
    const std::array<VertexIndex, 4> multiplicityTargets{1, 1, 0, 2};
    Check(FailsWith(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Undirected, multiplicityOffsets, multiplicityTargets), GraphStatus::InvalidConnectivity), "invalid: undirected multiplicity mismatch");

    // 無向の自己ループ arc が奇数です。
    const std::array<std::size_t, 3> oddLoopOffsets{0, 0, 1};
    const std::array<VertexIndex, 1> oddLoopTargets{1};
    Check(FailsWith(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Undirected, oddLoopOffsets, oddLoopTargets), GraphStatus::InvalidConnectivity, 1), "invalid: undirected odd self loop arcs");
}

void TestCapacity()
{
    // 頂点数 + 1 が std::size_t で表せない場合は、割当を試みる前に CapacityExceeded を返します。
    const std::size_t maxSize = std::numeric_limits<std::size_t>::max();
    Check(FailsWith(AdjacencySnapshot::CreateFromEdges(GraphDirection::Directed, maxSize, {}), GraphStatus::CapacityExceeded, GraphError::NoElement), "capacity: vertex count + 1 overflows");

    // 無向の arc 数（辺数 × 2）の上限超過は、その要素数の入力 span を未定義動作なしに作れないため、ここでは実行しません。
}

void TestUndirectedSymmetryProperty()
{
    // 固定 seed の無向ランダム graph（並行辺・自己ループを含む）について、CreateFromEdges の隣接を CreateFromAdjacency に
    // 渡すと受理され、arc を 1 本取り除くと必ず拒否されることを確かめます。
    std::mt19937 generator(20261214u);
    for (int trial = 0; trial < 50; ++trial)
    {
        const std::size_t vertexCount = 1 + generator() % 8;
        const std::size_t edgeCount = generator() % 16;
        std::vector<AdjacencyEdge> edges;
        for (std::size_t edge = 0; edge < edgeCount; ++edge)
        {
            edges.push_back(AdjacencyEdge{generator() % vertexCount, generator() % vertexCount});
        }
        const GraphResult<AdjacencySnapshot> built = AdjacencySnapshot::CreateFromEdges(GraphDirection::Undirected, vertexCount, edges);
        Check(built.HasValue() == true && built->GetArcCount() == edgeCount * 2, "property: undirected edges built");
        if (built.HasValue() == false)
        {
            continue;
        }
        std::vector<std::size_t> offsets(1, 0);
        std::vector<VertexIndex> targets;
        for (VertexIndex vertex = 0; vertex < vertexCount; ++vertex)
        {
            for (const VertexIndex neighbor : built->GetOutNeighbors(vertex))
            {
                targets.push_back(neighbor);
            }
            offsets.push_back(targets.size());
        }
        Check(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Undirected, offsets, targets).HasValue() == true, "property: symmetric adjacency accepted");
        if (targets.empty() == true)
        {
            continue;
        }

        // arc を 1 本取り除き、以降の offset を 1 ずつ詰めます。
        const std::size_t removed = generator() % targets.size();
        targets.erase(targets.begin() + static_cast<std::ptrdiff_t>(removed));
        for (std::size_t& offset : offsets)
        {
            if (offset > removed)
            {
                --offset;
            }
        }
        Check(FailsWith(AdjacencySnapshot::CreateFromAdjacency(GraphDirection::Undirected, offsets, targets), GraphStatus::InvalidConnectivity), "property: one missing arc rejected");
    }
}

void TestSparseIdAdapter()
{
    const std::array<AdjacencyEdge, 2> edges{AdjacencyEdge{0, 1}, AdjacencyEdge{1, 2}};
    const GraphResult<AdjacencySnapshot> snapshot = AdjacencySnapshot::CreateFromEdges(GraphDirection::Directed, 4, edges);
    Check(snapshot.HasValue() == true, "sparse: snapshot created");
    if (snapshot.HasValue() == false)
    {
        return;
    }

    // 非連続かつ大きな値を含む ID です。頂点 3 は孤立頂点です。
    const std::array<std::uint64_t, 4> ids{1000, 7, std::numeric_limits<std::uint64_t>::max(), 42};
    const GraphResult<SparseIdGraphView> view = SparseIdGraphView::Create(*snapshot, ids);
    Check(view.HasValue() == true, "sparse: view created");
    if (view.HasValue() == true)
    {
        for (VertexIndex index = 0; index < view->GetVertexCount(); ++index)
        {
            Check(view->TryGetVertexIndex(view->GetVertexId(index)) == index, "sparse: id round-trip");
        }
        Check(view->TryGetVertexIndex(0).has_value() == false && view->TryGetVertexIndex(8).has_value() == false, "sparse: unknown id rejected");
        Check(NeighborsEqual(view->GetOutNeighbors(view->TryGetVertexIndex(7).value()), {2}), "sparse: neighbors through id mapping");
        Check(view->GetOutNeighbors(3).empty() == true, "sparse: isolated vertex");
    }

    const std::array<std::uint64_t, 4> duplicated{5, 6, 5, 7};
    Check(FailsWith(SparseIdGraphView::Create(*snapshot, duplicated), GraphStatus::DuplicateVertexId, 2), "sparse: duplicate id rejected");
    const std::array<std::uint64_t, 3> tooFew{1, 2, 3};
    Check(FailsWith(SparseIdGraphView::Create(*snapshot, tooFew), GraphStatus::InvalidConnectivity), "sparse: id count mismatch rejected");
}

void TestInputRangeView()
{
    const CycleRangeView view(4);
    std::vector<VertexIndex> collected;
    for (VertexIndex index = 0; index < view.GetVertexCount(); ++index)
    {
        for (const VertexIndex neighbor : view.GetOutNeighbors(index))
        {
            collected.push_back(neighbor);
        }
    }
    Check(collected == std::vector<VertexIndex>{1, 2, 3, 0}, "range view: lazy neighbors enumerated");
}

void TestBorrowedSpanLifetime()
{
    // snapshot を移動しても、移動先が持つ配列から取った span は移動先の生存中は有効です（vector の移動は要素を再配置しません）。
    const std::array<AdjacencyEdge, 2> edges{AdjacencyEdge{0, 1}, AdjacencyEdge{0, 2}};
    GraphResult<AdjacencySnapshot> result = AdjacencySnapshot::CreateFromEdges(GraphDirection::Directed, 3, edges);
    Check(result.HasValue() == true, "lifetime: created");
    if (result.HasValue() == false)
    {
        return;
    }
    const AdjacencySnapshot moved = std::move(*result);
    const std::span<const VertexIndex> neighbors = moved.GetOutNeighbors(0);
    Check(NeighborsEqual(neighbors, {1, 2}), "lifetime: span from owning snapshot");
}
}

int main()
{
    TestResultType();
    TestEmptyGraph();
    TestIsolatedVertices();
    TestDirectedOrderAndParallelEdges();
    TestUndirectedParallelAndSelfLoop();
    TestCreateFromAdjacency();
    TestInvalidInput();
    TestCapacity();
    TestUndirectedSymmetryProperty();
    TestSparseIdAdapter();
    TestInputRangeView();
    TestBorrowedSpanLifetime();
    if (g_FailureCount != 0)
    {
        std::printf("GraphFoundationTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("GraphFoundationTests: all passed\n");
    return 0;
}
