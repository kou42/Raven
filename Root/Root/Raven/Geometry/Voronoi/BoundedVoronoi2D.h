#pragma once
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
#include "Raven/Geometry/Voronoi/VoronoiDiagram2D.h"
#include "Raven/Geometry/Voronoi/VoronoiPolygon2D.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG13: 凸領域で切り取った有界 2 次元 Voronoi 図です。
//
// 規約:
// - セル V_i = { x ∈ 領域 | |x - p_i|² <= |x - p_j|²（全 j）} を、領域の凸多角形から垂直二等分線の半平面
//   2 (p_j - p_i)·(x - p_i) <= |p_j - p_i|² で順に切り取って作ります（ロードマップ 6.1）。
// - ComputeBoundedVoronoi2D は Delaunay で隣接する site だけで切り取ります（Voronoi セルは Delaunay 隣接 site の半平面の
//   共通部分なので十分です）。ComputeBoundedVoronoiBruteForce2D は全 site と比較する O(n²) の参照実装です。
// - セルの頂点座標は double の構成値（近似）です。領域外の site や、他の site に完全に覆われたセルは空（m_IsEmpty）です。
// - 領域は反時計回りの凸多角形で、凸性は厳密な Orient2D で検査します（3 点が一直線に並ぶ頂点は許可、面積 0 は不可）。
namespace Raven::geometry
{
struct BoundedVoronoiCell2D
{
    // 辺の出所の印です。m_EdgeSources[i] がこの値以上なら領域の辺（値 - RegionEdgeBase が領域の辺番号）、
    // 未満なら隣接 site の頂点番号です。
    static constexpr std::uint32_t RegionEdgeBase = 0x80000000u;

    bool m_IsEmpty = true;
    // 反時計回りのセル多角形です。
    std::vector<Raven::math::DVec2> m_Polygon;
    // 各辺（頂点 i から i + 1）の出所です。
    std::vector<std::uint32_t> m_EdgeSources;
    double m_Area = 0.0;
    Raven::math::DVec2 m_Centroid{0.0, 0.0};
};

struct BoundedVoronoi2D
{
    // site（頂点番号、参照実装では入力の添字）ごとのセルです。
    std::vector<BoundedVoronoiCell2D> m_Cells;
    double m_RegionArea = 0.0;
};

// 領域の多角形を検証します。3 頂点未満・非有限値・時計回り・非凸・面積 0 は InvalidArgument / NonFiniteInput です。
[[nodiscard]] GeometryResult<void> ValidateVoronoiRegion2D(std::span<const Raven::math::DVec2> region);

// 各 site を、指定した隣接 site との二等分線で切り取ります（Delaunay 版・参照実装・Fortune 版の共通部分）。
// neighbors[i] は site i の候補の隣接 site の添字です。sites と neighbors の大きさが違う場合は InvalidArgument です。
// isSiteAlive が空でなければ、false の site のセルは空にします。
[[nodiscard]] GeometryResult<BoundedVoronoi2D> ComputeBoundedVoronoiFromNeighbors2D(std::span<const Raven::math::DVec2> sites, std::span<const std::vector<std::uint32_t>> neighbors, std::span<const Raven::math::DVec2> region, std::span<const std::uint8_t> isSiteAlive = {});

// Delaunay 三角形分割の site を、Delaunay 隣接 site で切り取ります。セルは頂点番号ごと（削除済みは空）です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<BoundedVoronoi2D> ComputeBoundedVoronoi2D(const DelaunayTriangulation2D<T>& triangulation, std::span<const Raven::math::DVec2> region);

// 参照実装: 全 site と比較して切り取ります（時間・隣接リストのメモリとも O(n²)）。重複 site は互いに切り取らず、同じセルになります。非有限値は NonFiniteInput です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<BoundedVoronoi2D> ComputeBoundedVoronoiBruteForce2D(std::span<const Raven::math::Vector<T, 2>> sites, std::span<const Raven::math::DVec2> region);
}

#include "Raven/Geometry/Voronoi/BoundedVoronoi2D.inl"
