#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
#include "Raven/Geometry/Voronoi/VoronoiDiagram2D.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG15: Voronoi 図への問い合わせです（最近傍、セル隣接、自然近傍補間の基礎）。
// セルの面積・重心は BoundedVoronoi2D の各セル（m_Area / m_Centroid、VoronoiPolygon2D.h の関数）で求めます。
//
// 規約:
// - 距離の比較は double で計算した距離の 2 乗による近似比較です（既存の厳密述語に距離比較がないため）。
//   距離が等しい（または丸めで区別できない）site が複数ある場合、どれを返すかは開始頂点に依存します
//   （等距離の隣接 site の間では頂点番号の小さい方へ進みます）。
// - Sibson 座標は 1 回ごとに三角形分割を複製して挿入するため、1 回あたり O(n) の時間とメモリがかかります（基礎実装）。
// - 自然近傍補間は Sibson 座標です（R. Sibson, "A brief description of natural neighbour interpolation", 1981）。
//   問い合わせ点を三角形分割の複製に挿入し、その点の Voronoi セルが各自然近傍の元のセルから奪った面積の比を重みにします。
//   面積は構成座標から計算する近似値です。
namespace Raven::geometry
{
// 最も近い site を返します。三角形分割があれば、開始頂点から Delaunay 辺に沿ってより近い隣接へ進みます
// （Delaunay グラフ上の局所最小は全体の最近傍です）。三角形がない場合は全 site を調べます。
// site がなければ EmptyInput、非有限値は NonFiniteInput です。start が生存していなければ任意の生存頂点から始めます。
template<std::floating_point T>
[[nodiscard]] GeometryResult<VertexIndex> FindNearestSite2D(const DelaunayTriangulation2D<T>& triangulation, const Raven::math::Vector<T, 2>& query, VertexIndex start = VertexIndex::Invalid());

// Voronoi 図のセル site の隣接 site（共有する Voronoi 辺の反対側）を昇順で返します。site が範囲外・削除済みなら空です。
[[nodiscard]] std::vector<std::uint32_t> GetVoronoiNeighbors2D(const VoronoiDiagram2D& diagram, std::uint32_t site);

struct NaturalNeighborWeight
{
    VertexIndex m_Site;
    double m_Weight = 0.0;
};

struct NaturalNeighborCoordinates
{
    // 自然近傍とその Sibson 座標（和は 1 に正規化）です。site の頂点番号の昇順です。
    std::vector<NaturalNeighborWeight> m_Weights;
    // 問い合わせ点の Voronoi セルの面積と、奪った面積の合計です（正規化前。理論上は等しく、差は構成誤差の目安です）。
    double m_CellArea = 0.0;
    double m_StolenAreaSum = 0.0;
};

// 問い合わせ点の Sibson 座標です。問い合わせ点が site と一致すればその site の重み 1 です。
// 三角形分割がない場合は EmptyInput、非有限値は NonFiniteInput、点が凸包の内部（境界を除く）にない場合は
// InvalidArgument です（凸包の外・境界上ではセルが有界にならないため）。
template<std::floating_point T>
[[nodiscard]] GeometryResult<NaturalNeighborCoordinates> ComputeSibsonCoordinates2D(const DelaunayTriangulation2D<T>& triangulation, const Raven::math::Vector<T, 2>& query);

// Sibson 座標による補間 Σ λ_j f_j です。values は頂点番号で引く値で、範囲外の site があれば InvalidArgument です。
[[nodiscard]] GeometryResult<double> InterpolateNaturalNeighbor2D(const NaturalNeighborCoordinates& coordinates, std::span<const double> values);
}

#include "Raven/Geometry/Voronoi/VoronoiQueries2D.inl"
