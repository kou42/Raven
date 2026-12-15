#pragma once
#include "Raven/Graph/Core/GraphConcept.h"
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

// Graph Theory ロードマップ GT02: 非再帰の深さ優先探索（DFS）です（GT00 Baseline §4）。
//
// 方式（明示 stack、各頂点の stack 登録は 1 回だけ）:
// 1. 開始頂点を登録して stack に積みます。
// 2. stack から頂点 v を取り出して到達順に加え、v の出隣接を隣接順に 1 回だけ列挙します。
//    未登録の隣接 w を登録し（親 = v）、いったん作業列に集めます。
// 3. 集めた隣接を逆順に stack へ積みます。これにより、v の未登録の隣接は隣接順に取り出されます。
//
// 性質:
// - 各頂点は高々 1 回しか stack に積まれないので、stack の長さは V 以下です（Baseline §4「重複 stack 登録を避ける」）。
//   隣接の range は同時に 1 つしか保持しません（input_range の契約）。再帰しないので、深い鎖でも呼出 stack を消費しません。
// - 時間は O(V + A_r)（A_r は到達頂点の arc 数）に、結果・作業領域の初期化 O(V) を加えたものです。
// - 親は「その頂点を最初に登録した頂点」で、親 → 子の arc が必ず存在し、親は子より先に到達順に現れます。
//   一方、登録済みの頂点は後でより深い位置から見つかっても親を変えないため、木と到達順は再帰 DFS とは一致しません
//   （Baseline §4 で再帰 DFS と同一の木・終了時刻は要求しないと定めています）。終了時刻は提供しません。
// - 同じ view・同じ隣接順に対して結果は決定的です。開始頂点から到達できる頂点だけを探索します（全体探索ではありません）。
// - 開始頂点が [0, V) の範囲外なら InvalidVertex（m_Element = 開始頂点）、信頼済み view が範囲外の隣接を返した場合は
//   配列を引く前に InvalidVertex（m_Element = その隣接を返した頂点）を返します。
// - 失敗時は結果を返しません。結果を再利用する overload では、失敗時に結果を空（全配列が空、m_Start = 0）にします。
namespace Raven::graph
{
struct DepthFirstSearchResult
{
    // 親がないこと（開始頂点・未到達頂点）を表す値です。
    static constexpr VertexIndex NoParent = std::numeric_limits<VertexIndex>::max();
    // 未到達の頂点の到達順位を表す値です。
    static constexpr std::size_t Unreached = std::numeric_limits<std::size_t>::max();

    VertexIndex m_Start = 0;
    // 到達順（stack からの取り出し順）の頂点列です。先頭は開始頂点です。
    std::vector<VertexIndex> m_Order;
    // 頂点ごとの探索木の親です（要素数 V）。開始頂点と未到達頂点は NoParent です。両者は m_OrderIndex で区別します。
    std::vector<VertexIndex> m_Parent;
    // 頂点ごとの m_Order 上の位置です（要素数 V）。開始頂点は 0、未到達は Unreached です。
    std::vector<std::size_t> m_OrderIndex;

    // 前提条件: vertex < m_OrderIndex.size()。
    [[nodiscard]] bool IsReached(VertexIndex vertex) const noexcept
    {
        return m_OrderIndex[vertex] != Unreached;
    }
};

// DFS の作業領域です。呼出をまたいで再利用すると配列の確保を省けます。同じ作業領域を同時に複数の呼出で共有してはいけません。
struct DepthFirstSearchWorkspace
{
    // 探索中の stack です。
    std::vector<VertexIndex> m_Stack;
    // 1 頂点の未登録隣接を逆順に積むための一時列です（要素数は V 以下）。
    std::vector<VertexIndex> m_Pending;
    // 頂点ごとの登録済みフラグです（0 / 1）。std::vector<bool> の参照プロキシを避けるため 1 byte 整数で持ちます。
    std::vector<std::uint8_t> m_IsRegistered;
    // 直前の呼出で stack が最も長くなったときの要素数です（stack が O(V) に収まることの検証用）。
    std::size_t m_PeakStackSize = 0;
};

// 開始頂点 start から深さ優先探索します。作業領域は呼出ごとに確保します。
template<AdjacencyView TGraph>
[[nodiscard]] GraphResult<DepthFirstSearchResult> DepthFirstSearch(const TGraph& graph, VertexIndex start);

// 呼出側の result と workspace の配列容量を再利用して探索します。result の以前の内容は上書きされます。
template<AdjacencyView TGraph>
[[nodiscard]] GraphResult<void> DepthFirstSearch(const TGraph& graph, VertexIndex start, DepthFirstSearchResult& result, DepthFirstSearchWorkspace& workspace);
}

#include "Raven/Graph/Traversal/DepthFirstSearch.inl"
