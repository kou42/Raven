#include "Raven/Geometry/Weighted/PowerDiagram2D.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace Raven::geometry
{
Raven::math::DVec2 ComputePowerCenter2D(const Raven::math::DVec2& a, double weightA, const Raven::math::DVec2& b, double weightB, const Raven::math::DVec2& c, double weightC)
{
    // y = x - a として 2 (b - a)·y = |b - a|² - (w_b - w_a)、2 (c - a)·y = |c - a|² - (w_c - w_a) を解きます。
    const double bx = b[0] - a[0];
    const double by = b[1] - a[1];
    const double cx = c[0] - a[0];
    const double cy = c[1] - a[1];
    const double denominator = 2.0 * (bx * cy - by * cx);
    if (denominator == 0.0)
    {
        const double infinity = std::numeric_limits<double>::infinity();
        return Raven::math::DVec2{infinity, infinity};
    }
    const double rightB = bx * bx + by * by - (weightB - weightA);
    const double rightC = cx * cx + cy * cy - (weightC - weightA);
    const double ux = (cy * rightB - by * rightC) / denominator;
    const double uy = (bx * rightC - cx * rightB) / denominator;
    return Raven::math::DVec2{a[0] + ux, a[1] + uy};
}

Raven::math::DVec2 ComputeRadicalAxisPoint2D(const Raven::math::DVec2& a, double weightA, const Raven::math::DVec2& b, double weightB)
{
    // x = a + t (b - a) とすると 2 t |d|² = |d|² - (w_b - w_a) です。
    const double dx = b[0] - a[0];
    const double dy = b[1] - a[1];
    const double lengthSquared = dx * dx + dy * dy;
    if (lengthSquared == 0.0)
    {
        const double infinity = std::numeric_limits<double>::infinity();
        return Raven::math::DVec2{infinity, infinity};
    }
    const double t = 0.5 - (weightB - weightA) / (2.0 * lengthSquared);
    return Raven::math::DVec2{a[0] + dx * t, a[1] + dy * t};
}

void ClipPolygonByPowerBisector2D(std::vector<Raven::math::DVec2>& polygon, std::vector<std::uint32_t>& labels, const Raven::math::DVec2& site, double siteWeight, const Raven::math::DVec2& neighbor, double neighborWeight, std::uint32_t newLabel)
{
    if (polygon.empty() == true)
    {
        return;
    }
    const bool hasLabels = labels.size() == polygon.size();
    const double dx = neighbor[0] - site[0];
    const double dy = neighbor[1] - site[1];
    if (dx == 0.0 && dy == 0.0)
    {
        if (siteWeight < neighborWeight)
        {
            polygon.clear();
            labels.clear();
        }
        return;
    }
    // f(x) = 2 d·(x - site) - |d|² + (w_neighbor - w_site)。f <= 0 が site 側です（重みが等しければ垂直二等分線の場合と同じ式）。
    const double offset = dx * dx + dy * dy - (neighborWeight - siteWeight);
    const auto evaluate = [&](const Raven::math::DVec2& point)
    {
        return 2.0 * (dx * (point[0] - site[0]) + dy * (point[1] - site[1])) - offset;
    };
    std::vector<Raven::math::DVec2> clipped;
    std::vector<std::uint32_t> clippedLabels;
    clipped.reserve(polygon.size() + 1u);
    clippedLabels.reserve(polygon.size() + 1u);
    const std::size_t count = polygon.size();
    for (std::size_t i = 0; i < count; ++i)
    {
        const Raven::math::DVec2& current = polygon[i];
        const Raven::math::DVec2& next = polygon[(i + 1u) % count];
        const double currentValue = evaluate(current);
        const double nextValue = evaluate(next);
        const std::uint32_t label = hasLabels == true ? labels[i] : 0u;
        if (currentValue <= 0.0)
        {
            clipped.push_back(current);
            if (currentValue == 0.0 && nextValue > 0.0)
            {
                // current がちょうど境界上: ここから境界の辺が始まります（長さ 0 の辺を作らないため）。
                clippedLabels.push_back(newLabel);
                continue;
            }
            clippedLabels.push_back(label);
            if (nextValue > 0.0)
            {
                const double t = currentValue / (currentValue - nextValue);
                clipped.push_back(Raven::math::DVec2{current[0] + (next[0] - current[0]) * t, current[1] + (next[1] - current[1]) * t});
                clippedLabels.push_back(newLabel);
            }
        }
        else if (nextValue < 0.0)
        {
            const double t = currentValue / (currentValue - nextValue);
            clipped.push_back(Raven::math::DVec2{current[0] + (next[0] - current[0]) * t, current[1] + (next[1] - current[1]) * t});
            clippedLabels.push_back(label);
        }
    }
    if (clipped.size() < 3u)
    {
        clipped.clear();
        clippedLabels.clear();
    }
    polygon.swap(clipped);
    if (hasLabels == true)
    {
        labels.swap(clippedLabels);
    }
}

GeometryResult<BoundedVoronoi2D> ComputeBoundedPowerDiagramFromNeighbors2D(std::span<const Raven::math::DVec2> sites, std::span<const double> weights, std::span<const std::vector<std::uint32_t>> neighbors, std::span<const Raven::math::DVec2> region, std::span<const std::uint8_t> isSiteAlive)
{
    const auto regionValid = ValidateVoronoiRegion2D(region);
    if (regionValid.HasValue() == false)
    {
        return MakeGeometryError(regionValid.GetError());
    }
    if (weights.size() != sites.size() || neighbors.size() != sites.size() || (isSiteAlive.empty() == false && isSiteAlive.size() != sites.size()))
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
                // 座標が一致する site: 重みが大きい方、等しければ番号の小さい方だけがセルを持ちます。
                if (weights[j] > weights[i] || (weights[j] == weights[i] && j < i))
                {
                    cell.m_Polygon.clear();
                    cell.m_EdgeSources.clear();
                }
                continue;
            }
            ClipPolygonByPowerBisector2D(cell.m_Polygon, cell.m_EdgeSources, sites[i], weights[i], sites[j], weights[j], j);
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

GeometryResult<PowerAreaGradient> ComputePowerCellAreaGradient2D(const BoundedVoronoi2D& diagram, std::span<const Raven::math::DVec2> sites)
{
    if (diagram.m_Cells.size() != sites.size())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    PowerAreaGradient gradient;
    gradient.m_Diagonal.assign(sites.size(), 0.0);
    for (std::uint32_t i = 0; i < sites.size(); ++i)
    {
        const BoundedVoronoiCell2D& cell = diagram.m_Cells[i];
        if (cell.m_IsEmpty == true)
        {
            continue;
        }
        // 同じ隣接 site の辺が複数に分かれることはありませんが（セルは凸）、念のため隣接ごとに長さを合計します。
        std::map<std::uint32_t, double> lengths;
        const std::size_t count = cell.m_Polygon.size();
        for (std::size_t k = 0; k < count; ++k)
        {
            const std::uint32_t source = cell.m_EdgeSources[k];
            if (source >= BoundedVoronoiCell2D::RegionEdgeBase || source >= sites.size())
            {
                continue;
            }
            const Raven::math::DVec2& a = cell.m_Polygon[k];
            const Raven::math::DVec2& b = cell.m_Polygon[(k + 1u) % count];
            lengths[source] += std::hypot(b[0] - a[0], b[1] - a[1]);
        }
        for (const auto& [j, length] : lengths)
        {
            const double distance = std::hypot(sites[j][0] - sites[i][0], sites[j][1] - sites[i][1]);
            if (distance == 0.0)
            {
                continue;
            }
            const double rate = length / (2.0 * distance);
            gradient.m_OffDiagonal.push_back(PowerAreaDerivative{i, j, -rate});
            gradient.m_Diagonal[i] += rate;
        }
    }
    return gradient;
}
}
