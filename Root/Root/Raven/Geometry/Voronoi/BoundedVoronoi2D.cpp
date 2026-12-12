#include "Raven/Geometry/Voronoi/BoundedVoronoi2D.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include <cmath>

namespace Raven::geometry
{
GeometryResult<void> ValidateVoronoiRegion2D(std::span<const Raven::math::DVec2> region)
{
    if (region.size() < 3u)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    for (std::size_t i = 0; i < region.size(); ++i)
    {
        if (std::isfinite(region[i][0]) == false || std::isfinite(region[i][1]) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, i);
        }
    }
    // 各頂点で右折しない（厳密 Orient2D >= 0）こと、少なくとも 1 つは厳密に左折することを確認します。
    // 加えて、隣り合う辺の方向の回転が 1 周を超えない（自己交差する星形などを除く）ことを、x 方向の折り返し回数で確認します。
    bool hasStrictTurn = false;
    const std::size_t count = region.size();
    for (std::size_t i = 0; i < count; ++i)
    {
        const Raven::math::DVec2& a = region[i];
        const Raven::math::DVec2& b = region[(i + 1u) % count];
        const Raven::math::DVec2& c = region[(i + 2u) % count];
        if (a[0] == b[0] && a[1] == b[1])
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, i);
        }
        const int orientation = Raven::math::Orient2DSign(Raven::math::DenseVector<double, 2>{a[0], a[1]}, Raven::math::DenseVector<double, 2>{b[0], b[1]}, Raven::math::DenseVector<double, 2>{c[0], c[1]});
        if (orientation < 0)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, (i + 1u) % count);
        }
        hasStrictTurn = hasStrictTurn || orientation > 0;
    }
    if (hasStrictTurn == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    // 局所的に左折するだけでは、2 周以上巻く多角形を除けません。辺ベクトルの y 成分の符号変化（x 方向の極値）が高々 2 回であることを確認します。
    int signChanges = 0;
    int previousSign = 0;
    for (std::size_t step = 0; step <= count; ++step)
    {
        const std::size_t i = step % count;
        const double dy = region[(i + 1u) % count][1] - region[i][1];
        const int sign = dy > 0.0 ? 1 : (dy < 0.0 ? -1 : 0);
        if (sign == 0)
        {
            continue;
        }
        if (previousSign != 0 && sign != previousSign)
        {
            ++signChanges;
        }
        previousSign = sign;
    }
    if (signChanges > 2)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    return {};
}

GeometryResult<BoundedVoronoi2D> ComputeBoundedVoronoiFromNeighbors2D(std::span<const Raven::math::DVec2> sites, std::span<const std::vector<std::uint32_t>> neighbors, std::span<const Raven::math::DVec2> region, std::span<const std::uint8_t> isSiteAlive)
{
    const auto regionValid = ValidateVoronoiRegion2D(region);
    if (regionValid.HasValue() == false)
    {
        return MakeGeometryError(regionValid.GetError());
    }
    if (neighbors.size() != sites.size() || (isSiteAlive.empty() == false && isSiteAlive.size() != sites.size()))
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    BoundedVoronoi2D result;
    result.m_RegionArea = ComputePolygonArea2D(region);
    result.m_Cells.resize(sites.size());
    std::vector<std::uint32_t> regionLabels(region.size());
    for (std::uint32_t i = 0; i < region.size(); ++i)
    {
        regionLabels[i] = BoundedVoronoiCell2D::RegionEdgeBase + i;
    }
    for (std::size_t i = 0; i < sites.size(); ++i)
    {
        if (isSiteAlive.empty() == false && isSiteAlive[i] == 0u)
        {
            continue;
        }
        BoundedVoronoiCell2D& cell = result.m_Cells[i];
        cell.m_Polygon.assign(region.begin(), region.end());
        cell.m_EdgeSources = regionLabels;
        for (const std::uint32_t j : neighbors[i])
        {
            if (j >= sites.size() || j == i || cell.m_Polygon.empty() == true)
            {
                continue;
            }
            if (sites[j][0] == sites[i][0] && sites[j][1] == sites[i][1])
            {
                // 重複 site は二等分線が定まらないため切り取りません。
                continue;
            }
            ClipPolygonByBisector2D(cell.m_Polygon, cell.m_EdgeSources, sites[i], sites[j], j);
        }
        cell.m_Area = ComputePolygonArea2D(cell.m_Polygon);
        cell.m_IsEmpty = cell.m_Polygon.empty() == true || cell.m_Area <= 0.0;
        if (cell.m_IsEmpty == true)
        {
            cell.m_Polygon.clear();
            cell.m_EdgeSources.clear();
            cell.m_Area = 0.0;
            continue;
        }
        cell.m_Centroid = ComputePolygonCentroid2D(cell.m_Polygon);
    }
    return result;
}
}
