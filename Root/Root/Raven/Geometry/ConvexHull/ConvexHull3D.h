#pragma once
#include "Raven/Geometry/ConvexHull/ConvexHull2D.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Core/PolygonList.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG05: 3 次元凸包（QuickHull）です。
// C. B. Barber, D. P. Dobkin, H. Huhdanpaa, "The Quickhull Algorithm for Convex Hulls", ACM TOMS 22(4), 1996 の
// 増分構築（初期四面体、conflict list、可視面、horizon）に従います。面の併合（facet merging）は行いません。
//
// 規約:
// - 可視判定は厳密な Orient3D だけを使います。点が面の平面上（Orient3D = 0）にある場合はその面から「見えない」とします。
//   凸多面体の外側の点は少なくとも 1 つの面から厳密に見えるため、すべての入力点が最終的な凸包の内側か境界上に入ります。
//   距離が最大の点の選択だけは近似値を使います（効率のためで、正しさには影響しません）。
// - 出力の面は三角形で、外側から見て反時計回り（外向き）です。凸包の内部の点 x に対して Orient3D(a, b, c, x) < 0 です。
//   同一平面上の隣接三角形は併合しません（立方体なら 12 枚）。面の平面上で凸包の角でない入力点は頂点になりません。
// - 座標が完全一致する重複点は、添字最小の点だけを使います。
// - 低次元の入力は HullDimension で分類します: 空、1 点、共線（両端 2 点）、共面（平面内の 2D 凸包。回転の向きは規定しない）。
// - 最悪計算量は O(n²)、点がよく分布した入力ではおおむね O(n log n) です。
namespace Raven::geometry
{
struct ConvexHull3DResult
{
    HullDimension m_Dimension = HullDimension::Empty;
    // Polyhedron: 凸包の頂点（入力の添字、昇順）。Polygon: 平面内の凸多角形を巡回順に。Segment: 両端。Point: 1 点。
    std::vector<std::uint32_t> m_Vertices;
    // Polyhedron のときだけ使います。外向きの三角形で、頂点は入力の添字です。
    PolygonList m_Triangles;
};

// 非有限値は NonFiniteInput（m_Element は点の添字）、点数が Index の上限以上なら CapacityExceeded です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<ConvexHull3DResult> ComputeConvexHull3D(std::span<const Raven::math::Vector<T, 3>> points);
}

#include "Raven/Geometry/ConvexHull/ConvexHull3D.inl"
