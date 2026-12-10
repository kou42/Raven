#pragma once
#include "Raven/Math/MathGeometry.h"
namespace Raven::math
{
// 境界を含む非退化三角形の内外を判定します。
inline bool PointInTriangle(Vec2 p, Vec2 a, Vec2 b, Vec2 c) noexcept
{
    const auto w = Barycentric(p, a, b, c);
    return w.has_value() && (*w)[0] >= 0 && (*w)[1] >= 0 && (*w)[2] >= 0;
}
// 単純多角形の内外を偶奇規則で判定します。境界を含みます。
inline bool PointInPolygon(Vec2 p, std::span<const Vec2> vertices) noexcept
{
    if (vertices.size() < 3)
    {
        return false;
    }
    bool inside = false;
    for (std::size_t i = 0; i < vertices.size(); ++i)
    {
        const auto a = vertices[i];
        const auto b = vertices[(i + 1) % vertices.size()];
        if (Orient2D(a, b, p) == 0 && p.x >= std::min(a.x, b.x) && p.x <= std::max(a.x, b.x)
            && p.y >= std::min(a.y, b.y) && p.y <= std::max(a.y, b.y))
        {
            return true;
        }
        if ((a.y > p.y) != (b.y > p.y))
        {
            const double x = a.x + (double(p.y) - a.y) * (double(b.x) - a.x) / (double(b.y) - a.y);
            if (p.x < x)
            {
                inside = inside == false;
            }
        }
    }
    return inside;
}
// 2直線の一意な交点を返します。平行・一致は nullopt です。
inline std::optional<Vec2> LineIntersection(Vec2 a, Vec2 b, Vec2 c, Vec2 d) noexcept
{
    const double x = double(b.x) - a.x;
    const double y = double(b.y) - a.y;
    const double u = double(d.x) - c.x;
    const double v = double(d.y) - c.y;
    const double det = x * v - y * u;
    if (det == 0 || std::isfinite(det) == false)
    {
        return std::nullopt;
    }
    const double t = ((double(c.x) - a.x) * v - (double(c.y) - a.y) * u) / det;
    return Vec2{float(a.x + t * x), float(a.y + t * y)};
}
// 線分同士の交差を判定します。端点接触・共線重複を含みます。
inline bool SegmentIntersection(Vec2 a, Vec2 b, Vec2 c, Vec2 d) noexcept
{
    const double x = Orient2D(a, b, c);
    const double y = Orient2D(a, b, d);
    const double u = Orient2D(c, d, a);
    const double v = Orient2D(c, d, b);
    return std::max(std::min(a.x, b.x), std::min(c.x, d.x)) <= std::min(std::max(a.x, b.x), std::max(c.x, d.x))
        && std::max(std::min(a.y, b.y), std::min(c.y, d.y)) <= std::min(std::max(a.y, b.y), std::max(c.y, d.y))
        && ((x <= 0 && y >= 0) || (x >= 0 && y <= 0))
        && ((u <= 0 && v >= 0) || (u >= 0 && v <= 0));
}
// 半直線と平面の一意な交点までのパラメータを返します。
inline std::optional<double> RayPlaneIntersection(Vec3 origin, Vec3 direction, Vec3 point, Vec3 normal) noexcept
{
    const double d = double(direction.x) * normal.x + double(direction.y) * normal.y + double(direction.z) * normal.z;
    if (d == 0 || std::isfinite(d) == false)
    {
        return std::nullopt;
    }
    const double t = ((double(point.x) - origin.x) * normal.x + (double(point.y) - origin.y) * normal.y + (double(point.z) - origin.z) * normal.z) / d;
    if (t < 0 || std::isfinite(t) == false)
    {
        return std::nullopt;
    }
    return t;
}
}
