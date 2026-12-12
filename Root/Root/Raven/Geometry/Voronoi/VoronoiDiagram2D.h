#pragma once
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
#include "Raven/Geometry/Voronoi/VoronoiPolygon2D.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <limits>
#include <vector>

// Computational Geometry ロードマップ CG12: Delaunay 三角形分割の双対としての 2 次元 Voronoi 図です。
//
// 規約:
// - Voronoi 頂点は Delaunay 三角形の外心です。座標は double で計算する構成値（近似）で、入力が厳密でも丸め誤差を含みます。
//   座標の絶対値がおおむね 1e150 を超える入力では、外心の計算が桁あふれして非有限値になり得ます（m_HasNonFinitePosition）。
// - 位相（どの三角形を同じ Voronoi 頂点にまとめるか、どの site が隣接するか）は厳密述語だけで決めます。
//   隣り合う 2 つの実三角形の 4 点が共円（厳密 InCircle == 0）なら、2 つの外心は数学的に同じ点なので 1 つの Voronoi 頂点に
//   まとめ、その間の Delaunay 辺の双対（長さ 0 の辺）は作りません。座標の許容値による統合は行いません。
// - 凸包の辺 p → q（内側が左）の双対は、外側の三角形の外心から右向きの法線 (q - p) を 90° 時計回りに回した方向への無限 ray です。
// - 全 site が同一直線上の場合（三角形なし）は、隣り合う site の垂直二等分線（両端とも無限の直線）だけになります。
// - 無限セルを含むこの図と、凸領域で切り取った有限セル（BoundedVoronoi2D.h）は別の型です（ロードマップ 6.1）。
namespace Raven::geometry
{
enum class VoronoiEdgeKind : std::uint8_t
{
    // 2 つの Voronoi 頂点を結ぶ線分です。
    Segment,
    // m_VertexA から m_Direction 方向へ伸びる半直線です（m_VertexB は無効値）。
    Ray,
    // m_Origin を通り m_Direction 方向に伸びる直線です（両端とも無限。全 site が同一直線上の場合のみ）。
    Line,
};

struct VoronoiEdge2D
{
    static constexpr std::uint32_t NoVertex = std::numeric_limits<std::uint32_t>::max();

    VoronoiEdgeKind m_Kind = VoronoiEdgeKind::Segment;
    // 双対の Delaunay 辺の両端の site（頂点番号）です。m_SiteA < m_SiteB です。
    std::uint32_t m_SiteA = 0;
    std::uint32_t m_SiteB = 0;
    std::uint32_t m_VertexA = NoVertex;
    std::uint32_t m_VertexB = NoVertex;
    // Ray / Line の方向です（長さは正規化しません）。Ray では site A, B から等距離のまま遠ざかる向きです。
    Raven::math::DVec2 m_Direction{0.0, 0.0};
    // Line が通る点（2 site の中点）です。
    Raven::math::DVec2 m_Origin{0.0, 0.0};
};

struct VoronoiCell2D
{
    // site が生存していれば true です（削除済みの頂点番号のセルは空です）。
    bool m_IsAlive = false;
    // 無限に広がるセル（site が凸包上にある、または三角形がない）なら true です。
    bool m_IsUnbounded = false;
    // セルの境界の Voronoi 頂点を反時計回りに並べたものです。無限セルでは、入ってくる ray の始点から出ていく ray の始点までです。
    std::vector<std::uint32_t> m_Vertices;
    // セルの境界の辺（m_Edges の添字）を反時計回りに並べたものです。無限セルでは入ってくる ray が先頭、出ていく ray が末尾です。
    std::vector<std::uint32_t> m_Edges;
};

struct VoronoiDiagram2D
{
    std::vector<Raven::math::DVec2> m_Vertices;
    // 各 Voronoi 頂点にまとめた Delaunay 三角形の数です（共円でなければ 1）。
    std::vector<std::uint32_t> m_VertexTriangleCounts;
    std::vector<VoronoiEdge2D> m_Edges;
    // 三角形分割の頂点番号ごとのセルです（GetVertexSlotCount() 個）。
    std::vector<VoronoiCell2D> m_Cells;
    // 共円のため別の三角形と同じ Voronoi 頂点にまとめた三角形の数です。
    std::uint32_t m_MergedTriangleCount = 0;
    bool m_HasNonFinitePosition = false;
};

// Delaunay 三角形分割から Voronoi 図を作ります。接続が壊れている場合は ValidateTriangleConnectivity と同じ失敗です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<VoronoiDiagram2D> BuildVoronoiDiagram2D(const DelaunayTriangulation2D<T>& triangulation);
}

#include "Raven/Geometry/Voronoi/VoronoiDiagram2D.inl"
