#pragma once
#include "Raven/Math/MathVector.h"
#include <array>
#include <span>
#include <vector>
#include <optional>
#include <algorithm>
namespace Raven::math
{
// 線形 Bézier 曲線を評価します。
template<class V> V LinearBezier(V a, V b, float t) noexcept
{
    return a * (1 - t) + b * t;
}
// 2次 Bézier 曲線を de Casteljau 法で評価します。
template<class V> V QuadraticBezier(V a, V b, V c, float t) noexcept
{
    return LinearBezier(LinearBezier(a, b, t), LinearBezier(b, c, t), t);
}
// 3次 Bézier 曲線を de Casteljau 法で評価します。
template<class V> V CubicBezier(V a, V b, V c, V d, float t) noexcept
{
    return LinearBezier(QuadraticBezier(a, b, c, t), QuadraticBezier(b, c, d, t), t);
}
// 端点と端点接線から3次 Hermite 曲線を評価します。
template<class V> V Hermite(V a, V b, V tangentA, V tangentB, float t) noexcept
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    return a * (2 * t3 - 3 * t2 + 1) + b * (-2 * t3 + 3 * t2) + tangentA * (t3 - 2 * t2 + t) + tangentB * (t3 - t2);
}
// Uniform Catmull-Rom 曲線の中央区間を評価します。
template<class V> V CatmullRom(V a, V b, V c, V d, float t) noexcept
{
    return Hermite(b, c, (c - a) * 0.5f, (d - b) * 0.5f, t);
}
// 非一様 Catmull-Rom を評価します。alpha=0.5 は centripetal、1 は chordal。
// 隣接制御点の一致または無効な alpha は nullopt です。
template<class V> std::optional<V> CatmullRom(V a, V b, V c, V d, float t, float alpha) noexcept
{
    if (alpha == 0)
    {
        return CatmullRom(a, b, c, d, t);
    }
    if (alpha < 0 || alpha > 1 || std::isfinite(alpha) == false)
    {
        return std::nullopt;
    }
    const float x = std::pow((b - a).Length(), alpha);
    const float y = std::pow((c - b).Length(), alpha);
    const float z = std::pow((d - c).Length(), alpha);
    if (x <= 0 || y <= 0 || z <= 0 || std::isfinite(x + y + z) == false)
    {
        return std::nullopt;
    }
    const V m = ((b - a) / x - (c - a) / (x + y) + (c - b) / y) * y;
    const V n = ((c - b) / y - (d - b) / (y + z) + (d - c) / z) * y;
    return Hermite(b, c, m, n, t);
}
// 3次 Bézier のパラメータ微分（非正規化接線）を返します。
template<class V> V BezierTangent(V a, V b, V c, V d, float t) noexcept
{
    return QuadraticBezier((b - a) * 3, (c - b) * 3, (d - c) * 3, t);
}
// 2次元3次 Bézier の左単位法線を返します。接線ゼロは nullopt です。
inline std::optional<Vec2> BezierNormal(Vec2 a, Vec2 b, Vec2 c, Vec2 d, float t) noexcept
{
    const auto v = BezierTangent(a, b, c, d, t);
    const float length = v.Length();
    if (length <= 0 || std::isfinite(length) == false)
    {
        return std::nullopt;
    }
    return Vec2{-v.y / length, v.x / length};
}
// 2次元3次 Bézier の符号付き曲率を返します。接線ゼロは NaN です。
inline double BezierCurvature(Vec2 a, Vec2 b, Vec2 c, Vec2 d, float t) noexcept
{
    const auto v = BezierTangent(a, b, c, d, t);
    const auto w = LinearBezier((c - b * 2 + a) * 6, (d - c * 2 + b) * 6, t);
    const double length = std::hypot(double(v.x), double(v.y));
    return length == 0 ? NaNV<double> : (double(v.x) * w.y - double(v.y) * w.x) / (length * length * length);
}
// 分割後の左右の3次 Bézier 制御点です。
template<class V> struct BezierSplitResult
{
    std::array<V, 4> m_Left;
    std::array<V, 4> m_Right;
};
// 3次 Bézier を t で分割します。
template<class V> BezierSplitResult<V> SplitBezier(V a, V b, V c, V d, float t) noexcept
{
    const V ab = LinearBezier(a, b, t);
    const V bc = LinearBezier(b, c, t);
    const V cd = LinearBezier(c, d, t);
    const V x = LinearBezier(ab, bc, t);
    const V y = LinearBezier(bc, cd, t);
    const V p = LinearBezier(x, y, t);
    return {{a, ab, x, p}, {p, y, cd, d}};
}
// 3次 Bézier を指定分割数の折れ線へ変換します。誤差保証はありません。
template<class V> std::vector<V> FlattenBezier(V a, V b, V c, V d, std::size_t segments)
{
    std::vector<V> result;
    if (segments == 0)
    {
        return result;
    }
    for (std::size_t i = 0; i < segments; ++i)
    {
        result.push_back(CubicBezier(a, b, c, d, float(double(i) / double(segments))));
    }
    result.push_back(d);
    return result;
}
// 非一様 B-spline を de Boor 法で評価します。不正なノット・定義域は nullopt です。
template<class V> std::optional<V> BSpline(std::span<const V> points, std::span<const float> knots, std::size_t degree, float t)
{
    const std::size_t n = points.size();
    if (n == 0 || degree >= n || knots.size() != n + degree + 1 || std::isfinite(t) == false)
    {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < knots.size(); ++i)
    {
        if (std::isfinite(knots[i]) == false || (i > 0 && knots[i] < knots[i - 1]))
        {
            return std::nullopt;
        }
    }
    if (knots[degree] >= knots[n] || t < knots[degree] || t > knots[n])
    {
        return std::nullopt;
    }
    std::size_t k = n - 1;
    if (t < knots[n])
    {
        k = std::size_t(std::upper_bound(knots.begin() + degree, knots.begin() + n, t) - knots.begin() - 1);
    }
    std::vector<V> work;
    for (std::size_t j = 0; j <= degree; ++j)
    {
        work.push_back(points[k - degree + j]);
    }
    for (std::size_t r = 1; r <= degree; ++r)
    {
        for (std::size_t j = degree; j >= r; --j)
        {
            const std::size_t i = k - degree + j;
            const float width = knots[i + degree - r + 1] - knots[i];
            const float a = width == 0 ? 0 : (t - knots[i]) / width;
            work[j] = LinearBezier(work[j - 1], work[j], a);
        }
    }
    return work[degree];
}
// 正の有限重みを持つ3次元 NURBS を同次座標で評価します。
inline std::optional<Vec3> NURBS(std::span<const Vec3> points, std::span<const float> weights, std::span<const float> knots, std::size_t degree, float t)
{
    if (points.size() != weights.size())
    {
        return std::nullopt;
    }
    std::vector<Vec4> homogeneous;
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        const float w = weights[i];
        if (w <= 0 || std::isfinite(w) == false)
        {
            return std::nullopt;
        }
        homogeneous.emplace_back(points[i] * w, w);
    }
    const auto p = BSpline<Vec4>(homogeneous, knots, degree, t);
    if (p.has_value() == false || p->w <= 0 || std::isfinite(p->w) == false)
    {
        return std::nullopt;
    }
    return Vec3{p->x / p->w, p->y / p->w, p->z / p->w};
}
}
