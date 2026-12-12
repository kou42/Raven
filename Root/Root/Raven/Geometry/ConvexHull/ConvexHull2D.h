#pragma once
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG04: 2 次元凸包（Andrew Monotone Chain）です。
// A. M. Andrew, "Another efficient algorithm for convex hulls in two dimensions", Information Processing Letters 9(5), 1979。
//
// 規約:
// - 回転判定は厳密な Orient2D（RobustPredicate.h）だけを使い、許容値は使いません。座標の構成（新しい点の計算）はしません。
// - 結果は入力の添字で返します。座標の完全一致する重複点は、添字が最小の点だけを使います。
// - 多角形の頂点は反時計回りで、辞書式（x, 次に y）最小の点から始まります。
// - 既定では凸包の角（厳密に左折する頂点）だけを返します。m_IncludeCollinearBoundaryPoints を true にすると、
//   辺上にある入力点も順に含めます。
// - 結果は入力の並び順に依存しません（同じ点集合なら同じ添字集合。重複点の代表だけは「添字最小」で決まります）。
// - 計算量は O(n log n)（辞書式ソート）です。
namespace Raven::geometry
{
// 凸包の次元です。3 次元凸包（ConvexHull3D.h）でも同じ型を使います。
enum class HullDimension : std::uint8_t
{
    // 入力が空です。
    Empty,
    // すべての点が一致しています（m_Vertices は 1 点）。
    Point,
    // すべての点が同一直線上にあります（m_Vertices は両端の 2 点、共線点を含める設定では直線上の順に全点）。
    Segment,
    // 2D では一般の凸多角形。3D ではすべての点が同一平面上にある場合です。
    Polygon,
    // 3D で体積を持つ凸多面体です。
    Polyhedron,
};

struct ConvexHull2DOptions
{
    bool m_IncludeCollinearBoundaryPoints = false;
};

struct ConvexHull2DResult
{
    HullDimension m_Dimension = HullDimension::Empty;
    // 凸包の頂点（入力の添字）です。順序は HullDimension の説明と、このファイル冒頭の規約に従います。
    std::vector<std::uint32_t> m_Vertices;
};

// 非有限値は NonFiniteInput（m_Element は点の添字）、点数が Index の上限以上なら CapacityExceeded です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<ConvexHull2DResult> ComputeConvexHull2D(std::span<const Raven::math::Vector<T, 2>> points, const ConvexHull2DOptions& options = {});
}

#include "Raven/Geometry/ConvexHull/ConvexHull2D.inl"
