#pragma once
#include "Raven/Math/Precision/RobustPredicate.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace Raven::geometry
{
namespace detail
{
template<std::floating_point T>
Raven::math::DVec2 ToDoublePoint(const Raven::math::Vector<T, 2>& point)
{
    return Raven::math::DVec2{static_cast<double>(point[0]), static_cast<double>(point[1])};
}

// 三角形分割の生存頂点を辞書式（x, 次に y）に並べたものです。全 site が同一直線上の場合の隣接（直線に沿って隣り合う site）に使います。
template<std::floating_point T>
std::vector<std::uint32_t> CollectSortedLiveSites(const DelaunayTriangulation2D<T>& triangulation)
{
    std::vector<std::uint32_t> sites;
    for (std::uint32_t v = 0; v < triangulation.GetVertexSlotCount(); ++v)
    {
        if (triangulation.IsVertexAlive(VertexIndex{v}) == true)
        {
            sites.push_back(v);
        }
    }
    std::sort(sites.begin(), sites.end(), [&triangulation](std::uint32_t lhs, std::uint32_t rhs)
    {
        const auto& a = triangulation.GetPoint(VertexIndex{lhs});
        const auto& b = triangulation.GetPoint(VertexIndex{rhs});
        if (a[0] != b[0])
        {
            return a[0] < b[0];
        }
        return a[1] < b[1];
    });
    return sites;
}

// 素集合（共円の三角形をまとめるため）の代表を求めます（経路圧縮あり）。
inline std::uint32_t FindVoronoiRoot(std::vector<std::uint32_t>& parents, std::uint32_t index)
{
    while (parents[index] != index)
    {
        parents[index] = parents[parents[index]];
        index = parents[index];
    }
    return index;
}
}

template<std::floating_point T>
GeometryResult<VoronoiDiagram2D> BuildVoronoiDiagram2D(const DelaunayTriangulation2D<T>& triangulation)
{
    VoronoiDiagram2D diagram;
    const std::uint32_t siteCount = triangulation.GetVertexSlotCount();
    diagram.m_Cells.resize(siteCount);
    for (std::uint32_t v = 0; v < siteCount; ++v)
    {
        diagram.m_Cells[v].m_IsAlive = triangulation.IsVertexAlive(VertexIndex{v});
        diagram.m_Cells[v].m_IsUnbounded = diagram.m_Cells[v].m_IsAlive;
    }
    const auto point = [&triangulation](std::uint32_t v)
    {
        return detail::ToDoublePoint(triangulation.GetPoint(VertexIndex{v}));
    };

    if (triangulation.GetDimension() != DelaunayDimension::Triangulated)
    {
        // 三角形がない: 隣り合う site の垂直二等分線だけです（Point / Empty では辺なし）。
        const std::vector<std::uint32_t> sites = detail::CollectSortedLiveSites(triangulation);
        for (std::size_t i = 0; i + 1u < sites.size(); ++i)
        {
            const Raven::math::DVec2 a = point(sites[i]);
            const Raven::math::DVec2 b = point(sites[i + 1u]);
            VoronoiEdge2D edge;
            edge.m_Kind = VoronoiEdgeKind::Line;
            edge.m_SiteA = std::min(sites[i], sites[i + 1u]);
            edge.m_SiteB = std::max(sites[i], sites[i + 1u]);
            edge.m_Origin = Raven::math::DVec2{a[0] * 0.5 + b[0] * 0.5, a[1] * 0.5 + b[1] * 0.5};
            edge.m_Direction = Raven::math::DVec2{-(b[1] - a[1]), b[0] - a[0]};
            const std::uint32_t index = static_cast<std::uint32_t>(diagram.m_Edges.size());
            diagram.m_Edges.push_back(edge);
            diagram.m_Cells[sites[i]].m_Edges.push_back(index);
            diagram.m_Cells[sites[i + 1u]].m_Edges.push_back(index);
            diagram.m_HasNonFinitePosition = diagram.m_HasNonFinitePosition || std::isfinite(edge.m_Origin[0]) == false || std::isfinite(edge.m_Origin[1]) == false;
        }
        return diagram;
    }

    const TriangleConnectivity2D& connectivity = triangulation.GetConnectivity();
    const auto connectivityValid = ValidateTriangleConnectivity(connectivity);
    if (connectivityValid.HasValue() == false)
    {
        return MakeGeometryError(connectivityValid.GetError());
    }
    const std::uint32_t slotCount = connectivity.GetSlotCount();
    const auto next = [](int i)
    {
        return (i + 1) % 3;
    };
    const auto previous = [](int i)
    {
        return (i + 2) % 3;
    };

    // 共円で隣り合う実三角形をまとめます。判定は厳密 InCircle == 0 だけです。
    std::vector<std::uint32_t> parents(slotCount);
    std::iota(parents.begin(), parents.end(), 0u);
    for (std::uint32_t slot = 0; slot < slotCount; ++slot)
    {
        const TriangleIndex t{slot};
        if (connectivity.IsAlive(t) == false || connectivity.IsGhost(t) == true)
        {
            continue;
        }
        for (int i = 0; i < 3; ++i)
        {
            const TriangleIndex n = connectivity.GetNeighbor(t, i);
            if (n.m_Value < slot || connectivity.IsGhost(n) == true)
            {
                continue;
            }
            const VertexIndex q = connectivity.GetVertex(n, connectivity.FindNeighbor(n, t));
            const auto toDense = [&point](std::uint32_t v)
            {
                const Raven::math::DVec2 p = point(v);
                return Raven::math::DenseVector<double, 2>{p[0], p[1]};
            };
            const int location = Raven::math::InCircleSign(toDense(connectivity.GetVertex(t, 0).m_Value), toDense(connectivity.GetVertex(t, 1).m_Value), toDense(connectivity.GetVertex(t, 2).m_Value), toDense(q.m_Value));
            if (location == 0)
            {
                const std::uint32_t rootT = detail::FindVoronoiRoot(parents, slot);
                const std::uint32_t rootN = detail::FindVoronoiRoot(parents, n.m_Value);
                if (rootT != rootN)
                {
                    // 番号の小さい三角形を代表にし、結果を三角形スロットの順だけで決めます。
                    parents[std::max(rootT, rootN)] = std::min(rootT, rootN);
                }
            }
        }
    }

    // 代表三角形ごとに Voronoi 頂点を作ります（位置は代表三角形の外心）。
    constexpr std::uint32_t NoVertex = VoronoiEdge2D::NoVertex;
    std::vector<std::uint32_t> vertexOfTriangle(slotCount, NoVertex);
    for (std::uint32_t slot = 0; slot < slotCount; ++slot)
    {
        const TriangleIndex t{slot};
        if (connectivity.IsAlive(t) == false || connectivity.IsGhost(t) == true)
        {
            continue;
        }
        const std::uint32_t root = detail::FindVoronoiRoot(parents, slot);
        if (vertexOfTriangle[root] == NoVertex)
        {
            const TriangleIndex representative{root};
            const Raven::math::DVec2 center = ComputeCircumcenter2D(point(connectivity.GetVertex(representative, 0).m_Value), point(connectivity.GetVertex(representative, 1).m_Value), point(connectivity.GetVertex(representative, 2).m_Value));
            vertexOfTriangle[root] = static_cast<std::uint32_t>(diagram.m_Vertices.size());
            diagram.m_Vertices.push_back(center);
            diagram.m_VertexTriangleCounts.push_back(0u);
            diagram.m_HasNonFinitePosition = diagram.m_HasNonFinitePosition || std::isfinite(center[0]) == false || std::isfinite(center[1]) == false;
        }
        vertexOfTriangle[slot] = vertexOfTriangle[root];
        ++diagram.m_VertexTriangleCounts[vertexOfTriangle[slot]];
        if (root != slot)
        {
            ++diagram.m_MergedTriangleCount;
        }
    }

    // 双対辺: 実三角形どうしの辺は線分（同じ Voronoi 頂点なら作らない）、実三角形とゴーストの辺（凸包の辺）は ray です。
    std::vector<std::uint32_t> edgeOfTriangle(static_cast<std::size_t>(slotCount) * 3u, NoVertex);
    for (std::uint32_t slot = 0; slot < slotCount; ++slot)
    {
        const TriangleIndex t{slot};
        if (connectivity.IsAlive(t) == false)
        {
            continue;
        }
        for (int i = 0; i < 3; ++i)
        {
            const TriangleIndex n = connectivity.GetNeighbor(t, i);
            if (n.m_Value < slot)
            {
                continue;
            }
            const bool isGhostT = connectivity.IsGhost(t);
            const bool isGhostN = connectivity.IsGhost(n);
            if (isGhostT == true && isGhostN == true)
            {
                // 無限遠頂点を端点に持つ辺です（Delaunay 辺ではありません）。
                continue;
            }
            const VertexIndex a = connectivity.GetVertex(t, next(i));
            const VertexIndex b = connectivity.GetVertex(t, previous(i));
            VoronoiEdge2D edge;
            edge.m_SiteA = std::min(a.m_Value, b.m_Value);
            edge.m_SiteB = std::max(a.m_Value, b.m_Value);
            if (isGhostT == false && isGhostN == false)
            {
                if (vertexOfTriangle[slot] == vertexOfTriangle[n.m_Value])
                {
                    continue;
                }
                edge.m_Kind = VoronoiEdgeKind::Segment;
                edge.m_VertexA = vertexOfTriangle[slot];
                edge.m_VertexB = vertexOfTriangle[n.m_Value];
            }
            else
            {
                // 凸包の辺 p → q（内側が左）は実三角形側の向きです。外向きの法線は (q - p) を時計回りに 90° 回した (dy, -dx) です。
                const TriangleIndex real = isGhostT == true ? n : t;
                const TriangleIndex ghost = isGhostT == true ? t : n;
                const int edgeInReal = connectivity.FindNeighbor(real, ghost);
                const Raven::math::DVec2 p = point(connectivity.GetVertex(real, next(edgeInReal)).m_Value);
                const Raven::math::DVec2 q = point(connectivity.GetVertex(real, previous(edgeInReal)).m_Value);
                edge.m_Kind = VoronoiEdgeKind::Ray;
                edge.m_VertexA = vertexOfTriangle[real.m_Value];
                edge.m_Direction = Raven::math::DVec2{q[1] - p[1], -(q[0] - p[0])};
            }
            const std::uint32_t index = static_cast<std::uint32_t>(diagram.m_Edges.size());
            diagram.m_Edges.push_back(edge);
            edgeOfTriangle[static_cast<std::size_t>(slot) * 3u + static_cast<std::size_t>(i)] = index;
            const int j = connectivity.FindNeighbor(n, t);
            edgeOfTriangle[static_cast<std::size_t>(n.m_Value) * 3u + static_cast<std::size_t>(j)] = index;
        }
    }

    // セル: site の星（反時計回り）に沿って、外心と双対辺を並べます。凸包上の site は、ゴーストの直後の実三角形から始めます。
    for (std::uint32_t v = 0; v < siteCount; ++v)
    {
        VoronoiCell2D& cell = diagram.m_Cells[v];
        if (cell.m_IsAlive == false)
        {
            continue;
        }
        const auto starResult = connectivity.CollectVertexStar(VertexIndex{v});
        if (starResult.HasValue() == false)
        {
            return MakeGeometryError(starResult.GetError());
        }
        std::vector<TriangleIndex> star = *starResult;
        std::size_t start = 0;
        bool isOnHull = false;
        for (std::size_t k = 0; k < star.size(); ++k)
        {
            const bool isGhost = connectivity.IsGhost(star[k]);
            const bool isPreviousGhost = connectivity.IsGhost(star[(k + star.size() - 1u) % star.size()]);
            if (isGhost == false && isPreviousGhost == true)
            {
                start = k;
                isOnHull = true;
                break;
            }
        }
        std::rotate(star.begin(), star.begin() + static_cast<std::ptrdiff_t>(start), star.end());
        cell.m_IsUnbounded = isOnHull;
        for (const TriangleIndex t : star)
        {
            // t = (v, l_k, l_k+1) の辺 (v, l_k) は v の次の次の位置の対辺です。星の順で、直前の三角形と t の間の辺です。
            const int k = connectivity.FindVertex(t, VertexIndex{v});
            const std::uint32_t edge = edgeOfTriangle[static_cast<std::size_t>(t.m_Value) * 3u + static_cast<std::size_t>(previous(k))];
            if (edge != NoVertex)
            {
                cell.m_Edges.push_back(edge);
            }
            if (connectivity.IsGhost(t) == false)
            {
                const std::uint32_t vertex = vertexOfTriangle[t.m_Value];
                if (cell.m_Vertices.empty() == true || cell.m_Vertices.back() != vertex)
                {
                    cell.m_Vertices.push_back(vertex);
                }
            }
        }
        // 有界セルでは巡回の最初と最後が同じ Voronoi 頂点になり得ます（共円でまとめた場合）。
        if (isOnHull == false && cell.m_Vertices.size() > 1u && cell.m_Vertices.front() == cell.m_Vertices.back())
        {
            cell.m_Vertices.pop_back();
        }
    }
    return diagram;
}
}
