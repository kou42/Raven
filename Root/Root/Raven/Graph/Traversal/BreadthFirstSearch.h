#pragma once
#include "Raven/Graph/Core/GraphConcept.h"
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include <cstddef>
#include <limits>
#include <vector>

// Graph Theory ロードマップ GT02: 幅優先探索（BFS）です（GT00 Baseline §4）。
//
// 契約:
// - 開始頂点から到達できる頂点だけを探索します（全体探索ではありません）。有向・無向のどちらの view も受け付けます。
// - FIFO で、各頂点の出隣接は view の隣接順に調べます。同じ view・同じ隣接順に対して結果は決定的です。
// - 各到達頂点の出隣接はちょうど 1 回だけ列挙し、range を同時に複数保持しません（input_range の契約）。
//   時間は O(V + A_r)（A_r は到達頂点の arc 数）に、結果配列の初期化 O(V) を加えたものです。追加の作業領域はありません
//   （到達順の配列をそのまま FIFO キューとして使います）。再帰しません。
// - 開始頂点が [0, V) の範囲外なら InvalidVertex（m_Element = 開始頂点）を返します。
// - 信頼済み view が範囲外の隣接を返した場合は、その添字で配列を引く前に InvalidVertex（m_Element = その隣接を返した頂点）を返します。
//   無向隣接の対称性などの全体検証はしません（構築境界、例えば AdjacencySnapshot が保証します）。
// - 失敗時は結果を返しません。結果を再利用する overload では、失敗時に結果を空（全配列が空、m_Start = 0）にします。
namespace Raven::graph
{
struct BreadthFirstSearchResult
{
    // 親がないこと（開始頂点・未到達頂点）を表す値です。
    static constexpr VertexIndex NoParent = std::numeric_limits<VertexIndex>::max();
    // 未到達の頂点の距離を表す値です。
    static constexpr std::size_t Unreached = std::numeric_limits<std::size_t>::max();

    VertexIndex m_Start = 0;
    // 到達順（FIFO の取り出し順）の頂点列です。先頭は開始頂点です。
    std::vector<VertexIndex> m_Order;
    // 頂点ごとの BFS 木の親です（要素数 V）。開始頂点と未到達頂点は NoParent です。両者は m_Distance で区別します。
    std::vector<VertexIndex> m_Parent;
    // 頂点ごとの開始頂点からの最短 arc 数です（要素数 V）。開始頂点は 0、未到達は Unreached です。
    std::vector<std::size_t> m_Distance;

    // 前提条件: vertex < m_Distance.size()。
    [[nodiscard]] bool IsReached(VertexIndex vertex) const noexcept
    {
        return m_Distance[vertex] != Unreached;
    }
};

// 開始頂点 start から幅優先探索します。
template<AdjacencyView TGraph>
[[nodiscard]] GraphResult<BreadthFirstSearchResult> BreadthFirstSearch(const TGraph& graph, VertexIndex start);

// 呼出側の result の配列容量を再利用して探索します。result の以前の内容は上書きされます。
// 同じ result を複数スレッドの呼出で同時に共有してはいけません。
template<AdjacencyView TGraph>
[[nodiscard]] GraphResult<void> BreadthFirstSearch(const TGraph& graph, VertexIndex start, BreadthFirstSearchResult& result);
}

#include "Raven/Graph/Traversal/BreadthFirstSearch.inl"
