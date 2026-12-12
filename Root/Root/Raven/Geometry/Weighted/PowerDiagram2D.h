#pragma once
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Voronoi/BoundedVoronoi2D.h"
#include "Raven/Geometry/Voronoi/VoronoiDiagram2D.h"
#include "Raven/Geometry/Weighted/RegularTriangulation2D.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG18: 2 次元 power diagram（Laguerre 図、重み付き Voronoi 図）です。
// 重み w_i の site p_i のセルは { x | |x - p_i|² - w_i <= |x - p_j|² - w_j, すべての j } で、regular triangulation（CG17）の双対です
// （F. Aurenhammer, "Power diagrams: properties, algorithms and applications", SIAM J. Comput. 16(1), 1987）。
//
// 規約:
// - 結果の型は Voronoi 図（CG12・CG13）と同じ VoronoiDiagram2D / BoundedVoronoi2D です。Voronoi 頂点の代わりに power center
//   （3 つの site からの power distance が等しい点）を使います。power center は三角形の外側にあることがあります。
// - 座標（power center、セルの頂点、面積）は double の構成値（近似）です。位相（頂点の統合・隣接）は厳密述語だけで決めます。
//   隣り合う 2 つの実三角形の持ち上げが同一平面上（厳密 PowerTest == 0）なら、1 つの頂点にまとめます。
// - hidden site のセルは空です（VoronoiCell2D::m_IsAlive = false、BoundedVoronoiCell2D::m_IsEmpty = true）。
// - 2 つの site の境界（power bisector、radical axis）は、2 点を結ぶ直線に垂直な直線です。重みが等しければ垂直二等分線です。
// - 全 site の重みに同じ定数を足しても図は変わりません（境界の式に重みの差しか現れないため）。
namespace Raven::geometry
{
// 3 つの重み付き site からの power distance が等しい点（power center）です。a を原点に移して 2×2 の連立 1 次方程式を解きます。
// 3 点が同一直線上なら非有限値を返します。
[[nodiscard]] Raven::math::DVec2 ComputePowerCenter2D(const Raven::math::DVec2& a, double weightA, const Raven::math::DVec2& b, double weightB, const Raven::math::DVec2& c, double weightC);

// 2 つの重み付き site の境界（radical axis）上の点のうち、2 点を結ぶ直線上にある点です。2 点が一致する場合は非有限値です。
[[nodiscard]] Raven::math::DVec2 ComputeRadicalAxisPoint2D(const Raven::math::DVec2& a, double weightA, const Raven::math::DVec2& b, double weightB);

// 凸多角形（反時計回り）を、site 側の power 半平面 { x | |x - site|² - w_site <= |x - neighbor|² - w_neighbor } で切り取ります
// （Sutherland–Hodgman）。labels は辺ごとの出所で、新しくできた辺には newLabel を付けます。結果が 3 頂点未満なら空にします。
// 2 点の座標が一致する場合は、site の重みが neighbor 以上なら何もせず、小さければ空にします。
void ClipPolygonByPowerBisector2D(std::vector<Raven::math::DVec2>& polygon, std::vector<std::uint32_t>& labels, const Raven::math::DVec2& site, double siteWeight, const Raven::math::DVec2& neighbor, double neighborWeight, std::uint32_t newLabel);

// regular triangulation の双対の power diagram を作ります。セルは頂点番号ごとで、hidden・Reserved の site は空です。
// 接続が壊れている場合は ValidateTriangleConnectivity の失敗を返します。
template<std::floating_point T>
[[nodiscard]] GeometryResult<VoronoiDiagram2D> BuildPowerDiagram2D(const RegularTriangulation2D<T>& triangulation);

// 指定した隣接だけを使って、凸領域で切り取った power セルを作ります。sites・weights・neighbors の長さは同じでなければなりません
// （InvalidArgument）。領域の条件は ValidateVoronoiRegion2D と同じです。isSiteAlive が空でなければ、0 の site は空セルです。
// 座標が一致する site は、重みが大きい方（等しければ番号の小さい方）だけがセルを持ちます。
[[nodiscard]] GeometryResult<BoundedVoronoi2D> ComputeBoundedPowerDiagramFromNeighbors2D(std::span<const Raven::math::DVec2> sites, std::span<const double> weights, std::span<const std::vector<std::uint32_t>> neighbors, std::span<const Raven::math::DVec2> region, std::span<const std::uint8_t> isSiteAlive = {});

// regular triangulation の隣接で、凸領域で切り取った power セルを作ります（hidden の site は空セル）。
template<std::floating_point T>
[[nodiscard]] GeometryResult<BoundedVoronoi2D> ComputeBoundedPowerDiagram2D(const RegularTriangulation2D<T>& triangulation, std::span<const Raven::math::DVec2> region);

// 参照実装: 全 site の組で切り取ります。時間 O(n²)・作業領域 O(n²) です。非有限値は NonFiniteInput（m_Element は添字）、
// 長さが異なる場合は InvalidArgument です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<BoundedVoronoi2D> ComputeBoundedPowerDiagramBruteForce2D(std::span<const Raven::math::Vector<T, 2>> sites, std::span<const T> weights, std::span<const Raven::math::DVec2> region);

// 目標面積調整の準備: 有界セルの面積の重みに対する偏微分です。
// site i と j の共有辺の長さを l_ij、site 間の距離を d_ij とすると、境界は重み w_j が増えると i 側へ 1 / (2 d_ij) の速さで動くため
//   ∂A_i / ∂w_j = -l_ij / (2 d_ij)（j ≠ i）、 ∂A_i / ∂w_i = Σ_j l_ij / (2 d_ij)
// です（領域の境界の辺は重みに依存しません）。この式はこの実装での導出で、テストで差分近似と照合しています。
struct PowerAreaDerivative
{
    std::uint32_t m_Site = 0;
    std::uint32_t m_Neighbor = 0;
    // ∂A_site / ∂w_neighbor です。
    double m_Derivative = 0.0;
};

struct PowerAreaGradient
{
    // 共有辺を持つ (site, neighbor) の組ごとの非対角成分です（site の昇順、同じ site 内は neighbor の昇順）。
    std::vector<PowerAreaDerivative> m_OffDiagonal;
    // ∂A_i / ∂w_i です（site ごと）。
    std::vector<double> m_Diagonal;
};

// 有界セル（ComputeBoundedPowerDiagram2D などの結果）と site の座標から面積の偏微分を求めます。
// セル数と site 数が異なる場合は InvalidArgument です。
[[nodiscard]] GeometryResult<PowerAreaGradient> ComputePowerCellAreaGradient2D(const BoundedVoronoi2D& diagram, std::span<const Raven::math::DVec2> sites);
}

#include "Raven/Geometry/Weighted/PowerDiagram2D.inl"
