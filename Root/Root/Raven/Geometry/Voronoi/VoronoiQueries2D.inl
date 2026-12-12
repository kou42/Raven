#pragma once
#include "Raven/Geometry/Voronoi/VoronoiPolygon2D.h"
#include <algorithm>
#include <cmath>

namespace Raven::geometry
{
template<std::floating_point T>
GeometryResult<VertexIndex> FindNearestSite2D(const DelaunayTriangulation2D<T>& triangulation, const Raven::math::Vector<T, 2>& query, VertexIndex start)
{
    if (std::isfinite(query[0]) == false || std::isfinite(query[1]) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    if (triangulation.GetVertexCount() == 0u)
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    const double qx = static_cast<double>(query[0]);
    const double qy = static_cast<double>(query[1]);
    const auto distanceSquared = [&](VertexIndex v)
    {
        const auto& point = triangulation.GetPoint(v);
        const double dx = static_cast<double>(point[0]) - qx;
        const double dy = static_cast<double>(point[1]) - qy;
        return dx * dx + dy * dy;
    };
    // (距離の 2 乗, 頂点番号) の辞書式順で「より近い」を判定します。全順序なので貪欲な移動は必ず停止します。
    const auto isCloser = [&](VertexIndex candidate, double candidateDistance, VertexIndex current, double currentDistance)
    {
        if (candidateDistance != currentDistance)
        {
            return candidateDistance < currentDistance;
        }
        return candidate < current;
    };
    if (triangulation.GetDimension() != DelaunayDimension::Triangulated)
    {
        VertexIndex best;
        double bestDistance = 0.0;
        for (std::uint32_t v = 0; v < triangulation.GetVertexSlotCount(); ++v)
        {
            const VertexIndex vertex{v};
            if (triangulation.IsVertexAlive(vertex) == false)
            {
                continue;
            }
            const double distance = distanceSquared(vertex);
            if (best.IsValid() == false || isCloser(vertex, distance, best, bestDistance) == true)
            {
                best = vertex;
                bestDistance = distance;
            }
        }
        return best;
    }
    VertexIndex current = start;
    if (triangulation.IsVertexAlive(current) == false)
    {
        current = VertexIndex::Invalid();
        for (std::uint32_t v = 0; v < triangulation.GetVertexSlotCount() && current.IsValid() == false; ++v)
        {
            if (triangulation.IsVertexAlive(VertexIndex{v}) == true)
            {
                current = VertexIndex{v};
            }
        }
    }
    const TriangleConnectivity2D& connectivity = triangulation.GetConnectivity();
    double currentDistance = distanceSquared(current);
    while (true)
    {
        const auto star = connectivity.CollectVertexStar(current);
        if (star.HasValue() == false)
        {
            return MakeGeometryError(star.GetError());
        }
        VertexIndex best = current;
        double bestDistance = currentDistance;
        for (const TriangleIndex t : *star)
        {
            const int k = connectivity.FindVertex(t, current);
            const VertexIndex neighbor = connectivity.GetVertex(t, (k + 1) % 3);
            if (neighbor == TriangleConnectivity2D::InfiniteVertex)
            {
                continue;
            }
            const double distance = distanceSquared(neighbor);
            if (isCloser(neighbor, distance, best, bestDistance) == true)
            {
                best = neighbor;
                bestDistance = distance;
            }
        }
        if (best == current)
        {
            return current;
        }
        current = best;
        currentDistance = bestDistance;
    }
}

template<std::floating_point T>
GeometryResult<NaturalNeighborCoordinates> ComputeSibsonCoordinates2D(const DelaunayTriangulation2D<T>& triangulation, const Raven::math::Vector<T, 2>& query)
{
    if (std::isfinite(query[0]) == false || std::isfinite(query[1]) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    if (triangulation.GetDimension() != DelaunayDimension::Triangulated)
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    NaturalNeighborCoordinates result;
    DelaunayTriangulation2D<T> inserted = triangulation;
    const auto vertex = inserted.InsertPoint(query);
    if (vertex.HasValue() == false)
    {
        if (vertex.GetError().m_Status == GeometryStatus::DuplicateElement)
        {
            result.m_Weights.push_back(NaturalNeighborWeight{VertexIndex{static_cast<std::uint32_t>(vertex.GetError().m_Element)}, 1.0});
            return result;
        }
        return MakeGeometryError(vertex.GetError());
    }
    const TriangleConnectivity2D& connectivity = inserted.GetConnectivity();
    const auto star = connectivity.CollectVertexStar(*vertex);
    if (star.HasValue() == false)
    {
        return MakeGeometryError(star.GetError());
    }
    const auto toDouble = [](const Raven::math::Vector<T, 2>& point)
    {
        return Raven::math::DVec2{static_cast<double>(point[0]), static_cast<double>(point[1])};
    };
    // 問い合わせ点のセル（星の三角形の外心を反時計回りに並べた凸多角形）と自然近傍（星のリンク）です。
    std::vector<Raven::math::DVec2> cell;
    std::vector<VertexIndex> naturalNeighbors;
    for (const TriangleIndex t : *star)
    {
        if (connectivity.IsGhost(t) == true)
        {
            // 凸包上（または外）: セルが有界になりません。
            return MakeGeometryError(GeometryStatus::InvalidArgument);
        }
        cell.push_back(ComputeCircumcenter2D(toDouble(inserted.GetPoint(connectivity.GetVertex(t, 0))), toDouble(inserted.GetPoint(connectivity.GetVertex(t, 1))), toDouble(inserted.GetPoint(connectivity.GetVertex(t, 2)))));
        const int k = connectivity.FindVertex(t, *vertex);
        naturalNeighbors.push_back(connectivity.GetVertex(t, (k + 1) % 3));
    }
    result.m_CellArea = ComputePolygonArea2D(cell);
    // 奪った面積 = 問い合わせ点のセル ∩ 自然近傍 j の元のセル。元のセルは、元の三角形分割での j の Delaunay 隣接 site との
    // 二等分線の半平面の共通部分なので、問い合わせ点のセルをそれらで順に切り取ります。
    const TriangleConnectivity2D& original = triangulation.GetConnectivity();
    std::vector<std::uint32_t> noLabels;
    for (const VertexIndex neighbor : naturalNeighbors)
    {
        const auto originalStar = original.CollectVertexStar(neighbor);
        if (originalStar.HasValue() == false)
        {
            return MakeGeometryError(originalStar.GetError());
        }
        std::vector<Raven::math::DVec2> stolen = cell;
        const Raven::math::DVec2 site = toDouble(triangulation.GetPoint(neighbor));
        for (const TriangleIndex t : *originalStar)
        {
            const int k = original.FindVertex(t, neighbor);
            const VertexIndex other = original.GetVertex(t, (k + 1) % 3);
            if (other == TriangleConnectivity2D::InfiniteVertex)
            {
                continue;
            }
            ClipPolygonByBisector2D(stolen, noLabels, site, toDouble(triangulation.GetPoint(other)), 0u);
        }
        const double area = std::max(0.0, ComputePolygonArea2D(stolen));
        result.m_StolenAreaSum += area;
        result.m_Weights.push_back(NaturalNeighborWeight{neighbor, area});
    }
    if (result.m_StolenAreaSum <= 0.0)
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    for (NaturalNeighborWeight& weight : result.m_Weights)
    {
        weight.m_Weight /= result.m_StolenAreaSum;
    }
    std::sort(result.m_Weights.begin(), result.m_Weights.end(), [](const NaturalNeighborWeight& lhs, const NaturalNeighborWeight& rhs)
    {
        return lhs.m_Site < rhs.m_Site;
    });
    return result;
}
}
