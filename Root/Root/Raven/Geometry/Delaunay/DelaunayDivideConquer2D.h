#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Delaunay/TriangleConnectivity2D.h"
#include "Raven/Geometry/Topology/QuadEdgeMesh.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG10: 分割統治法による 2 次元 Delaunay 三角形分割です（比較・研究用の実装）。
// L. Guibas, J. Stolfi, "Primitives for the Manipulation of General Subdivisions and the Computation of Voronoi Diagrams",
// ACM Transactions on Graphics 4(2), 1985 の擬似コードに従い、Stage 0 の QuadEdgeMesh の上に実装します。
//
// 規約:
// - 点を辞書式（x, 次に y）に整列し、縦の分割線で左右に分けて再帰的に三角形分割し、下側共通接線から上へ向かって
//   左右を併合します。最悪計算量は O(n log n) です。Dwyer の縦横交互分割は実装していません。
// - 述語は厳密な Orient2D / InCircle だけを使います。併合で辺を削除する条件・候補を選ぶ条件は InCircle > 0（厳密）です。
//   共円配置では Delaunay 三角形分割の 1 つを返し、DelaunayTriangulation2D（CG08）と辺の集合が一致するとは限りません。
// - 完全に一致する重複点は統合します（Completeness::Partial）。頂点番号は重複を除いた点の初出順で、
//   BuildDelaunayTriangulation2D と同じ番号付けです（結果を比較しやすくするため）。
// - 全点が同一直線上の場合は三角形がなく、隣り合う点を結ぶ辺の列だけになります。
namespace Raven::geometry
{
struct DelaunayDivideConquerStatistics
{
    std::uint64_t m_Orient2DTests = 0;
    std::uint64_t m_Orient2DFallbacks = 0;
    std::uint64_t m_InCircleTests = 0;
    std::uint64_t m_InCircleFallbacks = 0;
    // 併合で削除した辺の数です。
    std::uint64_t m_DeletedEdges = 0;
};

struct DelaunayDivideConquerResult
{
    // 主辺のデータは頂点番号です（面データは設定しません）。
    QuadEdgeMesh m_Mesh;
    // 辞書式最小の点から出る凸包上の辺で、凸包を反時計回りにたどる向き（内側が左）です（Guibas–Stolfi の le）。
    // 点が 1 つ以下なら無効値です。
    QuadEdgeRef m_HullEdge;
    // 三角形（反時計回りの頂点番号）です。並びは辺の番号から決まり、入力の並びに依存します。
    std::vector<TriangleVertices> m_Triangles;
    std::vector<VertexIndex> m_InputToVertex;
    std::vector<std::uint32_t> m_VertexToInput;
    std::uint32_t m_DuplicateCount = 0;
    Completeness m_Completeness = Completeness::Complete;
    DelaunayDivideConquerStatistics m_Statistics;
};

// 非有限値は NonFiniteInput（m_Element は点の添字）、辺数が QuadEdgeMesh の上限を超える点数なら CapacityExceeded です。
// 空の入力は空の結果です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<DelaunayDivideConquerResult> ComputeDelaunayDivideConquer2D(std::span<const Raven::math::Vector<T, 2>> points);
}

#include "Raven/Geometry/Delaunay/DelaunayDivideConquer2D.inl"
