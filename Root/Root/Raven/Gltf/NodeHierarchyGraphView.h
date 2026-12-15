// Raven/Gltf/NodeHierarchyGraphView.h
#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <type_traits>

#include "Raven/Graph/Core/GraphConcept.h"
#include "Raven/Graph/Core/GraphTypes.h"

namespace Raven
{
namespace Gltf
{

class NodeHierarchy;

// ============================================================================
// NodeHierarchyGraphView
// ============================================================================
// Graph Theory ロードマップ GT04: glTF Node階層を Graph アルゴリズムへ渡すための読み取り専用 view です（GT00 Baseline §5）。
//
// graph の形:
// - 頂点は NodeHierarchy::GetNodes() の全 Node です。scene から到達できない Node や孤立 Node も含みます。
// - arc は親 -> 子の有向辺で、Node::Children の並び順をそのまま隣接順とします。
// - VertexId と VertexIndex はどちらも glTF の node 番号（std::size_t）そのものです。番号の付け替えはしません。
//
// 前提（NodeHierarchy::BuildFromJson が構築時に保証する性質で、この view は再検証しません）:
// - child index は nodes 範囲内、自己ループ・重複 child・複数 parent・cycle はありません。
//   つまり view は森（forest）であり、arc 数は「Parent を持つ Node の数」に一致します。
//
// 借用と寿命（GraphConcept.h の規約）:
// - view は NodeHierarchy を所有せず、const 参照で借用します。view を使う間、元の NodeHierarchy を破棄・変更・移動してはいけません。
// - 一時オブジェクトから構築すると直後に dangling になるため、rvalue を受け取る構築子は delete しています。
// - view は元データを書き換えません（読み取り専用）。
class NodeHierarchyGraphView
{
public:
    using VertexId = graph::VertexIndex;

    explicit NodeHierarchyGraphView(const NodeHierarchy& hierarchy) noexcept;
    NodeHierarchyGraphView(const NodeHierarchy&& hierarchy) = delete;

    [[nodiscard]] std::size_t GetVertexCount() const noexcept;
    // glTF の children は親 -> 子の向きを持つため、常に Directed です。
    [[nodiscard]] graph::GraphDirection GetDirection() const noexcept;

    // Node index の子（Node::Children）を、glTF の children 配列順で返します。前提条件: index < GetVertexCount()。
    // 返す span は借用元の NodeHierarchy が変更・破棄されるまで有効です。
    [[nodiscard]] std::span<const graph::VertexIndex> GetOutNeighbors(graph::VertexIndex index) const noexcept;

    // Node index の親（Node::ParentIndex）です。root（Parent なし）は std::nullopt を返します。前提条件: index < GetVertexCount()。
    [[nodiscard]] std::optional<graph::VertexIndex> TryGetParent(graph::VertexIndex index) const noexcept;

    // VertexIdentityView: 識別子は glTF node 番号そのものです。前提条件: index < GetVertexCount()。
    [[nodiscard]] VertexId GetVertexId(graph::VertexIndex index) const noexcept;
    // nodes 範囲外の node 番号（InvalidGltfIndex を含む）は std::nullopt を返します。
    [[nodiscard]] std::optional<graph::VertexIndex> TryGetVertexIndex(VertexId id) const noexcept;

private:
    // 非所有参照です。寿命は呼出側が保証します（上記「借用と寿命」）。
    const NodeHierarchy* m_pHierarchy = nullptr;
};

// Node::Children（std::vector<std::size_t>）を変換せずに span として返すため、型が一致していることを固定します。
static_assert(std::is_same_v<graph::VertexIndex, std::size_t>);
static_assert(graph::AdjacencyView<NodeHierarchyGraphView>);
static_assert(graph::VertexIdentityView<NodeHierarchyGraphView>);

} // namespace Gltf
} // namespace Raven
