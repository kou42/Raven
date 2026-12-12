#pragma once
#include <cmath>

namespace Raven::geometry
{
template<std::floating_point T>
GeometryResult<BoundedVoronoi2D> ComputeBoundedVoronoi2D(const DelaunayTriangulation2D<T>& triangulation, std::span<const Raven::math::DVec2> region)
{
    const std::uint32_t siteCount = triangulation.GetVertexSlotCount();
    std::vector<Raven::math::DVec2> sites(siteCount);
    std::vector<std::uint8_t> isAlive(siteCount, 0u);
    for (std::uint32_t v = 0; v < siteCount; ++v)
    {
        const auto& point = triangulation.GetPoint(VertexIndex{v});
        sites[v] = Raven::math::DVec2{static_cast<double>(point[0]), static_cast<double>(point[1])};
        isAlive[v] = triangulation.IsVertexAlive(VertexIndex{v}) == true ? 1u : 0u;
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
                // 星の三角形 (v, l_k, l_k+1) の l_k が Delaunay 隣接 site です（無限遠頂点は除きます）。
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
        // 三角形がない（全 site が同一直線上）: 直線に沿って隣り合う site だけが Voronoi 隣接です。
        const std::vector<std::uint32_t> sorted = detail::CollectSortedLiveSites(triangulation);
        for (std::size_t i = 0; i + 1u < sorted.size(); ++i)
        {
            neighbors[sorted[i]].push_back(sorted[i + 1u]);
            neighbors[sorted[i + 1u]].push_back(sorted[i]);
        }
    }
    return ComputeBoundedVoronoiFromNeighbors2D(sites, neighbors, region, isAlive);
}

template<std::floating_point T>
GeometryResult<BoundedVoronoi2D> ComputeBoundedVoronoiBruteForce2D(std::span<const Raven::math::Vector<T, 2>> sites, std::span<const Raven::math::DVec2> region)
{
    std::vector<Raven::math::DVec2> points(sites.size());
    for (std::size_t i = 0; i < sites.size(); ++i)
    {
        if (std::isfinite(sites[i][0]) == false || std::isfinite(sites[i][1]) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, i);
        }
        points[i] = Raven::math::DVec2{static_cast<double>(sites[i][0]), static_cast<double>(sites[i][1])};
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
    return ComputeBoundedVoronoiFromNeighbors2D(points, neighbors, region);
}
}
