#pragma once
#include "Raven/Math/MathGeometry.h"
namespace Raven::math
{
// 直線上の最近接点を返します。方向がゼロなら nullopt です。
inline std::optional<Vec3> ClosestPointOnLine(Vec3 p, Vec3 a, Vec3 b) noexcept
{
    const auto q = Project(p - a, b - a);
    if (q.has_value() == false)
    {
        return std::nullopt;
    }
    return a + *q;
}
// 線分上の最近接点を返します。退化線分は始点を返します。
inline Vec3 ClosestPointOnSegment(Vec3 p, Vec3 a, Vec3 b) noexcept
{
    const Vec3 d = b - a;
    const double length = DistanceSquared(a, b);
    if (length == 0)
    {
        return a;
    }
    const Vec3 v = p - a;
    const double t = std::clamp((double(v.x) * d.x + double(v.y) * d.y + double(v.z) * d.z) / length, 0.0, 1.0);
    return a + d * float(t);
}
// 平面上の最近接点を返します。ゼロ法線は nullopt です。
inline std::optional<Vec3> ClosestPointOnPlane(Vec3 p, Vec3 origin, Vec3 normal) noexcept
{
    const auto q = Project(p - origin, normal);
    if (q.has_value() == false)
    {
        return std::nullopt;
    }
    return p - *q;
}
// 三角形上の最近接点を返します。退化時は辺上の最近接点を選びます。
inline Vec3 ClosestPointOnTriangle(Vec3 p, Vec3 a, Vec3 b, Vec3 c) noexcept
{
    const Vec3 n = Vec3::Cross(b - a, c - a);
    const auto q = ClosestPointOnPlane(p, a, n);
    if (q.has_value() && Vec3::Dot(Vec3::Cross(b - a, *q - a), n) >= 0
        && Vec3::Dot(Vec3::Cross(c - b, *q - b), n) >= 0
        && Vec3::Dot(Vec3::Cross(a - c, *q - c), n) >= 0)
    {
        return *q;
    }
    const Vec3 x = ClosestPointOnSegment(p, a, b);
    const Vec3 y = ClosestPointOnSegment(p, b, c);
    const Vec3 z = ClosestPointOnSegment(p, c, a);
    const double dx = DistanceSquared(p, x);
    const double dy = DistanceSquared(p, y);
    const double dz = DistanceSquared(p, z);
    return dx <= dy && dx <= dz ? x : (dy <= dz ? y : z);
}
}
