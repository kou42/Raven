#pragma once
namespace Raven::math
{
namespace detail
{
// 3行3列の行列式を計算します。
inline double Det3(double a, double b, double c, double d, double e, double f, double g, double h, double i) noexcept
{
    return a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
}
}
inline double Orient2D(Vec2 a, Vec2 b, Vec2 c) noexcept
{
    return (double(b.x) - a.x) * (double(c.y) - a.y) - (double(b.y) - a.y) * (double(c.x) - a.x);
}

inline double Orient3D(Vec3 a, Vec3 b, Vec3 c, Vec3 d) noexcept
{
    return detail::Det3(double(b.x) - a.x, double(b.y) - a.y, double(b.z) - a.z, double(c.x) - a.x, double(c.y) - a.y, double(c.z) - a.z, double(d.x) - a.x, double(d.y) - a.y, double(d.z) - a.z);
}

inline double InCircle(Vec2 a, Vec2 b, Vec2 c, Vec2 p) noexcept
{
    const double ax = double(a.x) - p.x;
    const double ay = double(a.y) - p.y;
    const double bx = double(b.x) - p.x;
    const double by = double(b.y) - p.y;
    const double cx = double(c.x) - p.x;
    const double cy = double(c.y) - p.y;
    return detail::Det3(ax, ay, ax * ax + ay * ay, bx, by, bx * bx + by * by, cx, cy, cx * cx + cy * cy);
}

inline double InSphere(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 p) noexcept
{
    const std::array<Vec3, 4> points{a, b, c, d};
    double m[4][4]{};
    for (int i = 0; i < 4; ++i)
    {
        m[i][0] = double(points[i].x) - p.x;
        m[i][1] = double(points[i].y) - p.y;
        m[i][2] = double(points[i].z) - p.z;
        m[i][3] = m[i][0] * m[i][0] + m[i][1] * m[i][1] + m[i][2] * m[i][2];
    }
    double result = 0;
    for (int i = 0; i < 4; ++i)
    {
        int j[3]{};
        int k = 0;
        for (int r = 0; r < 4; ++r)
        {
            if (r != i)
            {
                j[k++] = r;
            }
        }
        result += (i % 2 == 0 ? 1.0 : -1.0) * m[i][3] * detail::Det3(m[j[0]][0], m[j[0]][1], m[j[0]][2], m[j[1]][0], m[j[1]][1], m[j[1]][2], m[j[2]][0], m[j[2]][1], m[j[2]][2]);
    }
    return result;
}
inline bool IsCollinear(Vec2 a, Vec2 b, Vec2 c, double tolerance) noexcept
{
    return std::fabs(Orient2D(a, b, c)) <= tolerance;
}
inline bool IsCoplanar(Vec3 a, Vec3 b, Vec3 c, Vec3 d, double tolerance) noexcept
{
    return std::fabs(Orient3D(a, b, c, d)) <= tolerance;
}
inline bool IsConvex(std::span<const Vec2> points) noexcept
{
    if (points.size() < 3)
    {
        return false;
    }
    int sign = 0;
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        const double v = Orient2D(points[i], points[(i + 1) % points.size()], points[(i + 2) % points.size()]);
        if (std::isfinite(v) == false)
        {
            return false;
        }
        const int next = (v > 0) - (v < 0);
        if (next != 0)
        {
            if (sign != 0 && sign != next)
            {
                return false;
            }
            sign = next;
        }
    }
    return sign != 0;
}
}
