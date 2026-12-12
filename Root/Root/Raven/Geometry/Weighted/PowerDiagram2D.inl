#pragma once
#include "Raven/Math/Precision/RobustPredicate.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace Raven::geometry
{
template<std::floating_point T>
GeometryResult<VoronoiDiagram2D> BuildPowerDiagram2D(const RegularTriangulation2D<T>& triangulation)
{
    VoronoiDiagram2D diagram;
    const std::uint32_t siteCount = triangulation.GetVertexSlotCount();
    diagram.m_Cells.resize(siteCount);
    for (std::uint32_t v = 0; v < siteCount; ++v)
    {
        diagram.m_Cells[v].m_IsAlive = triangulation.GetVertexState(VertexIndex{v}) == RegularVertexState::Vertex;
        diagram.m_Cells[v].m_IsUnbounded = diagram.m_Cells[v].m_IsAlive;
    }
    const auto point = [&triangulation](std::uint32_t v)
    {
        return detail::ToDoublePoint(triangulation.GetPoint(VertexIndex{v}));
    };
    const auto weight = [&triangulation](std::uint32_t v)
    {
        return static_cast<double>(triangulation.GetWeight(VertexIndex{v}));
    };

    if (triangulation.GetDimension() != DelaunayDimension::Triangulated)
    {
        // 三角形がない: 直線上で隣り合う site（hidden を除く）の radical axis だけです。
        const std::vector<VertexIndex>& chain = triangulation.GetDegenerateVertices();
        for (std::size_t i = 0; i + 1u < chain.size(); ++i)
        {
            const std::uint32_t siteA = chain[i].m_Value;
            const std::uint32_t siteB = chain[i + 1u].m_Value;
            const Raven::math::DVec2 a = point(siteA);
            const Raven::math::DVec2 b = point(siteB);
            VoronoiEdge2D edge;
            edge.m_Kind = VoronoiEdgeKind::Line;
            edge.m_SiteA = std::min(siteA, siteB);
            edge.m_SiteB = std::max(siteA, siteB);
            edge.m_Origin = ComputeRadicalAxisPoint2D(a, weight(siteA), b, weight(siteB));
            edge.m_Direction = Raven::math::DVec2{-(b[1] - a[1]), b[0] - a[0]};
            const std::uint32_t index = static_cast<std::uint32_t>(diagram.m_Edges.size());
            diagram.m_Edges.push_back(edge);
            diagram.m_Cells[siteA].m_Edges.push_back(index);
            diagram.m_Cells[siteB].m_Edges.push_back(index);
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
    const auto toDense = [&point](std::uint32_t v)
    {
        const Raven::math::DVec2 p = point(v);
        return Raven::math::DenseVector<double, 2>{p[0], p[1]};
    };

    // 持ち上げが同一平面上で隣り合う実三角形をまとめます。判定は厳密 PowerTest == 0 だけです。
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
            const std::uint32_t a = connectivity.GetVertex(t, 0).m_Value;
            const std::uint32_t b = connectivity.GetVertex(t, 1).m_Value;
            const std::uint32_t c = connectivity.GetVertex(t, 2).m_Value;
            const std::uint32_t q = connectivity.GetVertex(n, connectivity.FindNeighbor(n, t)).m_Value;
            if (Raven::math::PowerTestSign2D(toDense(a), weight(a), toDense(b), weight(b), toDense(c), weight(c), toDense(q), weight(q)) == 0)
            {
                const std::uint32_t rootT = detail::FindVoronoiRoot(parents, slot);
                const std::uint32_t rootN = detail::FindVoronoiRoot(parents, n.m_Value);
                if (rootT != rootN)
                {
                    parents[std::max(rootT, rootN)] = std::min(rootT, rootN);
                }
            }
        }
    }

    // 代表三角形ごとに頂点（power center）を作ります。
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
            const std::uint32_t a = connectivity.GetVertex(representative, 0).m_Value;
            const std::uint32_t b = connectivity.GetVertex(representative, 1).m_Value;
            const std::uint32_t c = connectivity.GetVertex(representative, 2).m_Value;
            const Raven::math::DVec2 center = ComputePowerCenter2D(point(a), weight(a), point(b), weight(b), point(c), weight(c));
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

    // 双対辺: 実三角形どうしは線分（同じ頂点なら作らない）、凸包の辺は外向きの法線方向の半直線です。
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
                // 凸包の辺 p → q（内側が左）の外側は、2 つの site の境界のうち凸包の外へ向かう側です。方向は (q - p) を時計回りに 90° 回した向きです。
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

    // セル: site の星（反時計回り）に沿って頂点と辺を並べます（BuildVoronoiDiagram2D と同じ順序の規約）。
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
        if (isOnHull == false && cell.m_Vertices.size() > 1u && cell.m_Vertices.front() == cell.m_Vertices.back())
        {
            cell.m_Vertices.pop_back();
        }
    }
    return diagram;
}

template<std::floating_point T>
GeometryResult<BoundedVoronoi2D> ComputeBoundedPowerDiagram2D(const RegularTriangulation2D<T>& triangulation, std::span<const Raven::math::DVec2> region)
{
    const std::uint32_t siteCount = triangulation.GetVertexSlotCount();
    std::vector<Raven::math::DVec2> sites(siteCount);
    std::vector<double> weights(siteCount);
    std::vector<std::uint8_t> isAlive(siteCount, 0u);
    for (std::uint32_t v = 0; v < siteCount; ++v)
    {
        sites[v] = detail::ToDoublePoint(triangulation.GetPoint(VertexIndex{v}));
        weights[v] = static_cast<double>(triangulation.GetWeight(VertexIndex{v}));
        isAlive[v] = triangulation.GetVertexState(VertexIndex{v}) == RegularVertexState::Vertex ? 1u : 0u;
    }
    std::vector<std::vector<std::uint32_t>> neighbors(siteCount);
    if (triangulation.GetDimension() == DelaunayDimension::Triangulated)
    {
        const TriangleConnectivity2D& connectivity = triangulation.GetConnectivity();
        for (std::uint32_t v = 0; v < siteCount; ++v)
        {
            if (isAlive[v] == 0u)
            {
                continue;
            }
            const auto star = connectivity.CollectVertexStar(VertexIndex{v});
            if (star.HasValue() == false)
            {
                return MakeGeometryError(star.GetError());
            }
            for (const TriangleIndex t : *star)
            {
                const int k = connectivity.FindVertex(t, VertexIndex{v});
                const VertexIndex neighbor = connectivity.GetVertex(t, (k + 1) % 3);
                if (neighbor != TriangleConnectivity2D::InfiniteVertex)
                {
                    neighbors[v].push_back(neighbor.m_Value);
                }
            }
        }
    }
    else
    {
        const std::vector<VertexIndex>& chain = triangulation.GetDegenerateVertices();
        for (std::size_t i = 0; i + 1u < chain.size(); ++i)
        {
            neighbors[chain[i].m_Value].push_back(chain[i + 1u].m_Value);
            neighbors[chain[i + 1u].m_Value].push_back(chain[i].m_Value);
        }
    }
    return ComputeBoundedPowerDiagramFromNeighbors2D(sites, weights, neighbors, region, isAlive);
}

template<std::floating_point T>
GeometryResult<BoundedVoronoi2D> ComputeBoundedPowerDiagramBruteForce2D(std::span<const Raven::math::Vector<T, 2>> sites, std::span<const T> weights, std::span<const Raven::math::DVec2> region)
{
    if (sites.size() != weights.size())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    std::vector<Raven::math::DVec2> points(sites.size());
    std::vector<double> values(sites.size());
    for (std::size_t i = 0; i < sites.size(); ++i)
    {
        if (std::isfinite(sites[i][0]) == false || std::isfinite(sites[i][1]) == false || std::isfinite(weights[i]) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, i);
        }
        points[i] = detail::ToDoublePoint(sites[i]);
        values[i] = static_cast<double>(weights[i]);
    }
    std::vector<std::vector<std::uint32_t>> neighbors(sites.size());
    for (std::size_t i = 0; i < sites.size(); ++i)
    {
        neighbors[i].reserve(sites.size());
        for (std::uint32_t j = 0; j < sites.size(); ++j)
        {
            if (j != i)
            {
                neighbors[i].push_back(j);
            }
        }
    }
    return ComputeBoundedPowerDiagramFromNeighbors2D(points, values, neighbors, region);
}
}
