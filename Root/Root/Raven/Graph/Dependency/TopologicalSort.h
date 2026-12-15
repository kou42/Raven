#pragma once
#include "Raven/Graph/Core/GraphConcept.h"
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include <cstddef>
#include <limits>
#include <vector>

// Graph Theory ロードマップ GT03: 有向 graph のトポロジカルソートと閉路検出です（GT00 Baseline §4）。
//
// 方式（Kahn 法）:
// 1. 全頂点の出隣接を 1 回ずつ列挙して入次数を数えます。並行辺は 1 本ずつ数えます（arc ごとに +1）。
// 2. 入次数 0 の頂点を添字の昇順に FIFO キューへ入れます。
// 3. キューの先頭 v を順序に加え、v の出隣接を隣接順に列挙して各終点の入次数を 1 ずつ減らし、0 になった頂点をキューの末尾へ入れます。
// 4. 全頂点が順序に入れば成功です。入らなかった頂点が残れば、閉路があるので CycleDetected を返します。
//
// 契約:
// - 有向 view だけを受け付けます。無向 view には InvalidDirection（m_Element = NoElement）を返します。
// - 成功時、すべての arc u → v について u は v より先に現れます。空 graph は空の順序で成功、孤立頂点は入次数 0 の頂点として並びます。
// - 自己ループ v → v は v の入次数を 0 にできないため閉路です。並行辺は入次数を本数分加算し、本数分減算します。
// - 閉路があるときは CycleDetected（m_Element = NoElement）を返し、途中までの順序は成功データとして返しません。
//   処理できずに残った頂点の集合は閉路そのもの（witness）ではない（閉路から到達できるだけの頂点も含む）ため、返しません。
//   実際の閉路が必要な場合は別の API で復元します（Baseline §3）。
// - 同じ view・同じ隣接順に対して結果は決定的です。
// - 時間 O(V + A)（A は arc 数、view の列挙費用が線形の場合）、追加空間 O(V)（入次数の作業領域）。再帰しません。
//   各頂点の GetOutNeighbors を、入次数の計数と順序付けで高々 2 回呼びます（range は同時に 1 つだけ保持します）。
// - 信頼済み view が範囲外の隣接を返した場合は、配列を引く前に InvalidVertex（m_Element = その隣接を返した頂点）を返します。
//   view が 2 回の列挙で異なる隣接を返し、入次数が 0 未満になる場合は InvalidConnectivity（m_Element = その隣接を返した頂点）を返します
//   （view は呼出中に変更しない前提です。この判定は符号なし整数の巻き戻りを防ぐためのもので、変更の検出を保証しません）。
// - 失敗時は結果を返しません。結果を再利用する overload では、失敗時に結果を空（全配列が空）にします。
namespace Raven::graph
{
struct TopologicalSortResult
{
    // 順序上の位置がないことを表す値です（成功結果には現れません）。
    static constexpr std::size_t NoPosition = std::numeric_limits<std::size_t>::max();

    // トポロジカル順序の頂点列です（要素数 V）。
    std::vector<VertexIndex> m_Order;
    // 頂点ごとの m_Order 上の位置です（要素数 V）。arc u → v について m_Position[u] < m_Position[v] です。
    std::vector<std::size_t> m_Position;
};

// Kahn 法の作業領域です。呼出をまたいで再利用すると配列の確保を省けます。同じ作業領域を同時に複数の呼出で共有してはいけません。
struct TopologicalSortWorkspace
{
    // 頂点ごとの未処理の入次数（並行辺は本数分）です。
    std::vector<std::size_t> m_InDegree;
};

// 有向 graph のトポロジカル順序を求めます。作業領域は呼出ごとに確保します。
template<AdjacencyView TGraph>
[[nodiscard]] GraphResult<TopologicalSortResult> TopologicalSort(const TGraph& graph);

// 呼出側の result と workspace の配列容量を再利用して求めます。result の以前の内容は上書きされます。
template<AdjacencyView TGraph>
[[nodiscard]] GraphResult<void> TopologicalSort(const TGraph& graph, TopologicalSortResult& result, TopologicalSortWorkspace& workspace);
}

#include "Raven/Graph/Dependency/TopologicalSort.inl"
