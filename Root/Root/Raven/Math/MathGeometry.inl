#pragma once
namespace Raven::math
{
[[nodiscard]] inline double DistanceSquared(Vec2 a, Vec2 b) noexcept
{
    const double x = double(a.x) - b.x;
    const double y = double(a.y) - b.y;
    return x * x + y * y;
}

[[nodiscard]] inline double DistanceSquared(Vec3 a, Vec3 b) noexcept
{
    const double x = double(a.x) - b.x;
    const double y = double(a.y) - b.y;
    const double z = double(a.z) - b.z;
    return x * x + y * y + z * z;
}

[[nodiscard]] inline double Distance(Vec2 a, Vec2 b) noexcept
{
    return std::sqrt(DistanceSquared(a, b));
}

[[nodiscard]] inline double Distance(Vec3 a, Vec3 b) noexcept
{
    return std::sqrt(DistanceSquared(a, b));
}

[[nodiscard]] inline double SignedArea(Vec2 a, Vec2 b, Vec2 c) noexcept
{
    return Orient2D(a, b, c) / 2;
}

[[nodiscard]] inline double TriangleArea(Vec2 a, Vec2 b, Vec2 c) noexcept
{
    return std::fabs(SignedArea(a, b, c));
}

[[nodiscard]] inline double SignedArea(std::span<const Vec2> points) noexcept
{
    double sum = 0;
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        const auto a = points[i];
        const auto b = points[(i + 1) % points.size()];
        sum += double(a.x) * b.y - double(a.y) * b.x;
    }
    return sum / 2;
}

[[nodiscard]] inline double PolygonArea(std::span<const Vec2> points) noexcept
{
    return std::fabs(SignedArea(points));
}

[[nodiscard]] inline double SignedVolume(Vec3 a, Vec3 b, Vec3 c, Vec3 d) noexcept
{
    return Orient3D(a, b, c, d) / 6;
}

[[nodiscard]] inline double TetrahedronVolume(Vec3 a, Vec3 b, Vec3 c, Vec3 d) noexcept
{
    return std::fabs(SignedVolume(a, b, c, d));
}

[[nodiscard]] inline Vec2 Centroid(Vec2 a, Vec2 b, Vec2 c) noexcept
{
    return {float((double(a.x) + b.x + c.x) / 3), float((double(a.y) + b.y + c.y) / 3)};
}

[[nodiscard]] inline std::optional<Vec2> Circumcenter(Vec2 a, Vec2 b, Vec2 c) noexcept
{
    const double x = double(b.x) - a.x;
    const double y = double(b.y) - a.y;
    const double u = double(c.x) - a.x;
    const double v = double(c.y) - a.y;
    const double d = 2 * (x * v - y * u);
    if (d == 0 || std::isfinite(d) == false)
    {
        return std::nullopt;
    }
    const double q = x * x + y * y;
    const double w = u * u + v * v;
    return Vec2{float(a.x + (v * q - y * w) / d), float(a.y + (x * w - u * q) / d)};
}

[[nodiscard]] inline std::optional<Vec2> Incenter(Vec2 a, Vec2 b, Vec2 c) noexcept
{
    if (Orient2D(a, b, c) == 0)
    {
        return std::nullopt;
    }
    const double x = Distance(b, c);
    const double y = Distance(c, a);
    const double z = Distance(a, b);
    const double s = x + y + z;
    return Vec2{float((x * a.x + y * b.x + z * c.x) / s), float((x * a.y + y * b.y + z * c.y) / s)};
}

[[nodiscard]] inline std::optional<Vec2> Orthocenter(Vec2 a, Vec2 b, Vec2 c) noexcept
{
    const auto o = Circumcenter(a, b, c);
    if (o.has_value() == false)
    {
        return std::nullopt;
    }
    return Vec2{float(double(a.x) + b.x + c.x - 2.0 * o->x), float(double(a.y) + b.y + c.y - 2.0 * o->y)};
}

[[nodiscard]] inline std::optional<std::array<double, 3>> Barycentric(Vec2 p, Vec2 a, Vec2 b, Vec2 c) noexcept
{
    const double d = Orient2D(a, b, c);
    if (d == 0 || std::isfinite(d) == false)
    {
        return std::nullopt;
    }
    return std::array<double, 3>{Orient2D(p, b, c) / d, Orient2D(a, p, c) / d, Orient2D(a, b, p) / d};
}

[[nodiscard]] inline double SignedAngleBetween(Vec2 a, Vec2 b) noexcept
{
    if (DistanceSquared(a, {}) == 0 || DistanceSquared(b, {}) == 0)
    {
        return NaNV<double>;
    }
    return std::atan2(double(a.x) * b.y - double(a.y) * b.x, double(a.x) * b.x + double(a.y) * b.y);
}

[[nodiscard]] inline double AngleBetween(Vec2 a, Vec2 b) noexcept
{
    return std::fabs(SignedAngleBetween(a, b));
}

[[nodiscard]] inline Vec2 CartesianToPolar(Vec2 p) noexcept
{
    return {float(std::hypot(double(p.x), double(p.y))), float(std::atan2(p.y, p.x))};
}

[[nodiscard]] inline Vec2 PolarToCartesian(Vec2 p) noexcept
{
    return {p.x * std::cos(p.y), p.x * std::sin(p.y)};
}

[[nodiscard]] inline std::optional<Vec3> Project(Vec3 v, Vec3 axis) noexcept
{
    const double d = DistanceSquared(axis, {});
    if (d == 0 || std::isfinite(d) == false)
    {
        return std::nullopt;
    }
    const double t = (double(v.x) * axis.x + double(v.y) * axis.y + double(v.z) * axis.z) / d;
    return Vec3{float(t * axis.x), float(t * axis.y), float(t * axis.z)};
}

[[nodiscard]] inline std::optional<Vec3> Reject(Vec3 v, Vec3 axis) noexcept
{
    const auto p = Project(v, axis);
    if (p.has_value() == false)
    {
        return std::nullopt;
    }
    return v - *p;
}

[[nodiscard]] inline Vec3 Reflect(Vec3 v, Vec3 normal) noexcept
{
    return v - normal * (2 * Vec3::Dot(v, normal));
}

[[nodiscard]] inline std::optional<Vec3> Refract(Vec3 v, Vec3 normal, float eta) noexcept
{
    const float d = Vec3::Dot(v, normal);
    const float k = 1 - eta * eta * (1 - d * d);
    if (k < 0 || std::isfinite(k) == false)
    {
        return std::nullopt;
    }
    return v * eta - normal * (eta * d + std::sqrt(k));
}
}
