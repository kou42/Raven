#include "Raven/Geometry/Voronoi/VoronoiPolygon2D.h"
#include <cmath>
#include <limits>

namespace Raven::geometry
{
Raven::math::DVec2 ComputeCircumcenter2D(const Raven::math::DVec2& a, const Raven::math::DVec2& b, const Raven::math::DVec2& c)
{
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
    const double lengthB = bx * bx + by * by;
    const double lengthC = cx * cx + cy * cy;
    const double ux = (cy * lengthB - by * lengthC) / denominator;
    const double uy = (bx * lengthC - cx * lengthB) / denominator;
    return Raven::math::DVec2{a[0] + ux, a[1] + uy};
}

double ComputePolygonArea2D(std::span<const Raven::math::DVec2> polygon)
{
    if (polygon.size() < 3u)
    {
        return 0.0;
    }
    const Raven::math::DVec2& origin = polygon[0];
    double twiceArea = 0.0;
    for (std::size_t i = 1; i + 1u < polygon.size(); ++i)
    {
        const double ax = polygon[i][0] - origin[0];
        const double ay = polygon[i][1] - origin[1];
        const double bx = polygon[i + 1u][0] - origin[0];
        const double by = polygon[i + 1u][1] - origin[1];
        twiceArea += ax * by - ay * bx;
    }
    return twiceArea * 0.5;
}

Raven::math::DVec2 ComputePolygonCentroid2D(std::span<const Raven::math::DVec2> polygon)
{
    if (polygon.empty() == true)
    {
        return Raven::math::DVec2{0.0, 0.0};
    }
    const Raven::math::DVec2& origin = polygon[0];
    double twiceArea = 0.0;
    double sumX = 0.0;
    double sumY = 0.0;
    // 最初の頂点を共有する扇形の三角形に分け、各三角形の重心を面積で重み付けします。
    for (std::size_t i = 1; i + 1u < polygon.size(); ++i)
    {
        const double ax = polygon[i][0] - origin[0];
        const double ay = polygon[i][1] - origin[1];
        const double bx = polygon[i + 1u][0] - origin[0];
        const double by = polygon[i + 1u][1] - origin[1];
        const double cross = ax * by - ay * bx;
        twiceArea += cross;
        sumX += cross * (ax + bx);
        sumY += cross * (ay + by);
    }
    if (twiceArea == 0.0)
    {
        double meanX = 0.0;
        double meanY = 0.0;
        for (const Raven::math::DVec2& point : polygon)
        {
            meanX += point[0];
            meanY += point[1];
        }
        const double count = static_cast<double>(polygon.size());
        return Raven::math::DVec2{meanX / count, meanY / count};
    }
    return Raven::math::DVec2{origin[0] + sumX / (3.0 * twiceArea), origin[1] + sumY / (3.0 * twiceArea)};
}

void ClipPolygonByBisector2D(std::vector<Raven::math::DVec2>& polygon, std::vector<std::uint32_t>& labels, const Raven::math::DVec2& site, const Raven::math::DVec2& neighbor, std::uint32_t newLabel)
{
    if (polygon.empty() == true)
    {
        return;
    }
    const bool hasLabels = labels.size() == polygon.size();
    const double dx = neighbor[0] - site[0];
    const double dy = neighbor[1] - site[1];
    const double limit = dx * dx + dy * dy;
    // f(x) = 2 d·(x - site) - |d|²。f <= 0 が site 側です。
    const auto evaluate = [&](const Raven::math::DVec2& point)
    {
        return 2.0 * (dx * (point[0] - site[0]) + dy * (point[1] - site[1])) - limit;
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
                // current がちょうど二等分線上: 交点は current 自身なので、ここから二等分線の辺が始まります（長さ 0 の辺を作らないため）。
                clippedLabels.push_back(newLabel);
                continue;
            }
            // 次の頂点も内側なら元の辺が続き、外側なら元の辺の一部が交点まで続きます。
            clippedLabels.push_back(label);
            if (nextValue > 0.0)
            {
                const double t = currentValue / (currentValue - nextValue);
                clipped.push_back(Raven::math::DVec2{current[0] + (next[0] - current[0]) * t, current[1] + (next[1] - current[1]) * t});
                // 交点から次に内側へ戻る交点までは、二等分線の辺です。
                clippedLabels.push_back(newLabel);
            }
        }
        else if (nextValue < 0.0)
        {
            const double t = currentValue / (currentValue - nextValue);
            clipped.push_back(Raven::math::DVec2{current[0] + (next[0] - current[0]) * t, current[1] + (next[1] - current[1]) * t});
            clippedLabels.push_back(label);
        }
        // 外側から次の頂点がちょうど二等分線上（nextValue == 0）の場合、交点は次の頂点自身で、次の反復で追加されます。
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
}
