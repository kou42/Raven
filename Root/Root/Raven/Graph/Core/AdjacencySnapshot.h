#pragma once
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

// Graph Theory ロードマップ GT01: 検証済みの最小所有 graph です（GT00 Baseline §3）。
//
// 用途は参照実装・テストと、外部入力を検証済みの形へ変換する境界です。製品向けの mutable graph や CSR、重み付き graph ではありません。
// 内部表現は頂点ごとの出隣接を連続配列に並べた形（offset 配列 + arc 終点配列）で、構築後は変更できません。
//
// 構築時の検証（失敗時は GraphResult の失敗を返し、値は作りません）:
// - offset 配列の形（先頭 0、単調非減少、末尾 = arc 数）
// - arc 終点・入力辺の端点が [0, V) にあること
// - 無向 graph の隣接多重度の対称性（u→v の arc 数 = v→u の arc 数）と、自己ループ arc が偶数であること
// - 頂点数・arc 数の上限超過（CapacityExceeded）
// 標準コンテナの割当失敗（std::bad_alloc / std::length_error）はそのまま伝播します。
//
// 頂点の識別子は密な添字そのもの（VertexId = VertexIndex）です。疎な識別子が必要な場合は、この snapshot を借用する adapter が
// 変換表を持ちます。
namespace Raven::graph
{
// 辺リストから snapshot を作るときの入力 1 件です。有向では m_Source → m_Target の 1 arc、
// 無向では両端点から 1 arc ずつ（自己ループでは同じ頂点に 2 arc）を作ります。
struct AdjacencyEdge
{
    VertexIndex m_Source = 0;
    VertexIndex m_Target = 0;
};

class AdjacencySnapshot
{
public:
    using VertexId = VertexIndex;

    // 空の graph（頂点 0、arc 0）です。向きは指定したものになります。
    explicit AdjacencySnapshot(GraphDirection direction = GraphDirection::Directed);

    // 頂点ごとの出隣接（offset 配列 + arc 終点配列）から作ります。
    // offsets は頂点数 + 1 個で、頂点 v の出隣接は targets[offsets[v], offsets[v + 1]) です。隣接順は入力順を保存します。
    // 失敗時の GraphError::m_Element:
    // - offsets が空、先頭が 0 でない、末尾が targets の要素数と異なる: InvalidConnectivity / NoElement
    // - offsets が減少する: InvalidConnectivity / 減少した位置の頂点添字（offsets[v + 1] < offsets[v] となる v）
    // - 終点が範囲外: InvalidVertex / targets 上の arc 位置
    // - 無向で多重度が非対称: InvalidConnectivity / 対応する arc が不足している頂点対の小さい方の頂点添字
    // - 無向で自己ループ arc が奇数: InvalidConnectivity / その頂点添字
    [[nodiscard]] static GraphResult<AdjacencySnapshot> CreateFromAdjacency(GraphDirection direction, std::span<const std::size_t> offsets, std::span<const VertexIndex> targets);

    // 辺リストから作ります。各頂点の隣接順は edges の入力順です。
    // 失敗時の GraphError::m_Element:
    // - 端点が範囲外: InvalidVertex / edges 上の位置
    // - 無向で arc 数（辺数 × 2）が std::size_t を超える、または頂点数 + 1 が表せない: CapacityExceeded / NoElement
    [[nodiscard]] static GraphResult<AdjacencySnapshot> CreateFromEdges(GraphDirection direction, std::size_t vertexCount, std::span<const AdjacencyEdge> edges);

    [[nodiscard]] std::size_t GetVertexCount() const noexcept;
    [[nodiscard]] std::size_t GetArcCount() const noexcept;
    [[nodiscard]] GraphDirection GetDirection() const noexcept;

    // 頂点 index の出隣接です。前提条件: index < GetVertexCount()。返す span は snapshot が生存し続ける間有効です。
    // 一時オブジェクトから借用して寿命切れの span を作らないよう、rvalue に対する呼び出しは delete しています。
    [[nodiscard]] std::span<const VertexIndex> GetOutNeighbors(VertexIndex index) const&;
    std::span<const VertexIndex> GetOutNeighbors(VertexIndex index) const&& = delete;

    // VertexIdentityView: 識別子は密な添字そのものです。前提条件: index < GetVertexCount()。
    [[nodiscard]] VertexId GetVertexId(VertexIndex index) const noexcept;
    // 範囲外の識別子は std::nullopt を返します。
    [[nodiscard]] std::optional<VertexIndex> TryGetVertexIndex(VertexId id) const noexcept;

private:
    AdjacencySnapshot(GraphDirection direction, std::vector<std::size_t>&& offsets, std::vector<VertexIndex>&& targets);

    GraphDirection m_Direction = GraphDirection::Directed;
    // 頂点数 + 1 個。空 graph では {0} です。
    std::vector<std::size_t> m_Offsets;
    std::vector<VertexIndex> m_Targets;
};
}
