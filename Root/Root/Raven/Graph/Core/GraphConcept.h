#pragma once
#include "Raven/Graph/Core/GraphTypes.h"
#include <concepts>
#include <cstddef>
#include <optional>
#include <ranges>

// Graph Theory ロードマップ GT01: Graph アルゴリズムが要求する読み取り view の concept です（GT00 Baseline §2）。
//
// 静的多態性（concept）で要求を表し、仮想関数や所有型の統一はしません。Concept は構文だけを検査します。
// ID の round-trip、隣接の範囲、無向隣接の対称性などの意味的な整合性は、adapter の検証（例: AdjacencySnapshot の構築）と
// テストで保証します。
//
// 借用と寿命:
// - view は元データを所有せず、同期呼出の間だけ借用します。呼出中の元データの破棄・構造変更・並行書込は禁止です。
//   view は世代（構造変更）の検出を保証しません。これは呼出側の前提条件です。
// - rvalue（一時オブジェクト）からの借用は禁止します。adapter は rvalue を受け取る構築子を delete してください。
// - GetOutNeighbors が返す range は、その range を消費し終えるまで有効であればよく、複数の range を同時に保持できることは要求しません。
// - 結果として返る VertexIndex は、元データの構造変更後の意味を保証しません。
namespace Raven::graph
{
// 頂点が [0, V) の密な添字で列挙できる view です。孤立頂点も含め、全頂点を重複なく数えます。
template<typename TGraph>
concept DenseVertexView = requires(const TGraph& graph) {
    { graph.GetVertexCount() } -> std::same_as<std::size_t>;
};

// 密な添字と adapter 固有の VertexId を相互に変換できる view です（任意の機能で、探索の必須条件ではありません）。
// すべての i について TryGetVertexIndex(GetVertexId(i)) == i を満たすこと（ID round-trip）を adapter が保証します。
// 無効な ID は std::nullopt で拒否し、特定の最大値を無効値として全 ID 型に強制しません。
// ID の比較に意味があるのは、同じ view の同じ構造世代の中だけです。
template<typename TGraph>
concept VertexIdentityView = DenseVertexView<TGraph> &&
    requires(const TGraph& graph, VertexIndex index, typename TGraph::VertexId id) {
        requires std::equality_comparable<typename TGraph::VertexId>;
        { graph.GetVertexId(index) } -> std::same_as<typename TGraph::VertexId>;
        { graph.TryGetVertexIndex(id) } -> std::same_as<std::optional<VertexIndex>>;
    };

// 各頂点の出隣接（arc の終点の密な添字）を列挙できる view です。
// 無向 graph では、無向辺 1 本につき両端点から 1 arc ずつ、自己ループは同じ頂点に 2 arc を列挙します。並行辺は個別に列挙します。
// 隣接順は view が定め、同じ view に対するアルゴリズムの結果の順序はこの隣接順で決まります。
template<typename TGraph>
concept AdjacencyView = DenseVertexView<TGraph> &&
    requires(const TGraph& graph, VertexIndex index) {
        { graph.GetDirection() } -> std::same_as<GraphDirection>;
        { graph.GetOutNeighbors(index) } -> std::ranges::input_range;
        requires std::same_as<std::ranges::range_value_t<decltype(graph.GetOutNeighbors(index))>, VertexIndex>;
    };
}
