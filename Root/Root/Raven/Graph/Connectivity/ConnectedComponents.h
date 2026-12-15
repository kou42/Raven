#pragma once
#include "Raven/Graph/Core/GraphConcept.h"
#include "Raven/Graph/Core/GraphResult.h"
#include "Raven/Graph/Core/GraphTypes.h"
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

// Graph Theory ロードマップ GT02: 無向 graph の連結成分です（GT00 Baseline §4）。
//
// 契約:
// - 無向 view だけを受け付けます。有向 view には InvalidDirection（m_Element = NoElement）を返します。
//   有向 graph の弱連結成分・強連結成分は別の概念で、この API では扱いません。
// - 成分番号は、未割当の頂点のうち最小の添字から順に 0, 1, 2, ... と振ります。孤立頂点は 1 頂点の成分です。空 graph は成分 0 個で成功です。
// - 各成分の内部は、その成分の最小添字の頂点からの BFS（FIFO・隣接順）で列挙します。同じ view・同じ隣接順に対して結果は決定的です。
// - 時間 O(V + A)、追加の作業領域はありません（成分別頂点列をそのまま FIFO キューとして使います）。再帰しません。
// - 無向隣接の対称性は再検証しません（構築境界、例えば AdjacencySnapshot が保証します）。信頼済み view が範囲外の隣接を返した場合は、
//   配列を引く前に InvalidVertex（m_Element = その隣接を返した頂点）を返します。
// - 失敗時は結果を返しません。結果を再利用する overload では、失敗時に結果を空（成分 0 個、全配列が空）にします。
namespace Raven::graph
{
struct ConnectedComponentsResult
{
    // 成分が未割当であることを表す値です（成功結果には現れません）。
    static constexpr std::size_t NoComponent = std::numeric_limits<std::size_t>::max();

    std::size_t m_ComponentCount = 0;
    // 頂点ごとの成分番号です（要素数 V）。
    std::vector<std::size_t> m_ComponentOf;
    // 成分ごとにまとめた頂点列です（要素数 V）。成分 c の頂点は [m_ComponentOffsets[c], m_ComponentOffsets[c + 1]) です。
    std::vector<VertexIndex> m_Vertices;
    // 成分数 + 1 個の offset です。成功時は先頭 0、末尾 V です。
    std::vector<std::size_t> m_ComponentOffsets;

    // 成分 component の頂点列です。先頭はその成分の最小添字です。前提条件: component < m_ComponentCount。
    [[nodiscard]] std::span<const VertexIndex> GetComponentVertices(std::size_t component) const noexcept
    {
        return std::span<const VertexIndex>(m_Vertices).subspan(m_ComponentOffsets[component], m_ComponentOffsets[component + 1] - m_ComponentOffsets[component]);
    }
};

// 無向 graph の連結成分を求めます。
template<AdjacencyView TGraph>
[[nodiscard]] GraphResult<ConnectedComponentsResult> ConnectedComponents(const TGraph& graph);

// 呼出側の result の配列容量を再利用して求めます。result の以前の内容は上書きされます。
// 同じ result を複数スレッドの呼出で同時に共有してはいけません。
template<AdjacencyView TGraph>
[[nodiscard]] GraphResult<void> ConnectedComponents(const TGraph& graph, ConnectedComponentsResult& result);
}

#include "Raven/Graph/Connectivity/ConnectedComponents.inl"
