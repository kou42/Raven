#pragma once
#include <cmath>
namespace Raven::math::geometry
{
namespace detail
{
// ベクトルの全成分が有限か判定します。
template<std::floating_point T, std::size_t N>
bool IsFinite(const Vector<T, N>& value)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        if (std::isfinite(value[i]) == false)
        {
            return false;
        }
    }
    return true;
}

// 外接球の中心・半径が有限なら値を、そうでなければ（途中で溢れた場合など）nullopt を返します。
template<std::floating_point T, std::size_t N>
std::optional<Circumsphere<T, N>> MakeCircumsphere(const Vector<T, N>& origin, const Vector<T, N>& offset)
{
    const Circumsphere<T, N> result{origin + offset, offset.Length()};
    if (IsFinite(result.m_Center) == false || std::isfinite(result.m_Radius) == false)
    {
        return std::nullopt;
    }
    return result;
}
}

template<std::floating_point T>
constexpr T DefaultRelativeTolerance() noexcept
{
    return T(16) * std::numeric_limits<T>::epsilon();
}

template<std::floating_point T>
T SignedTriangleArea(const Vector<T, 2>& a, const Vector<T, 2>& b, const Vector<T, 2>& c)
{
    return Vector<T, 2>::Cross(b - a, c - a) / T(2);
}

template<std::floating_point T>
Vector<T, 3> TriangleAreaVector(const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c)
{
    return Vector<T, 3>::Cross(b - a, c - a) / T(2);
}

template<std::floating_point T>
T TriangleArea(const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c)
{
    return TriangleAreaVector(a, b, c).Length();
}

template<std::floating_point T>
T TriangleArea(const Vector<T, 2>& a, const Vector<T, 2>& b, const Vector<T, 2>& c)
{
    return std::abs(SignedTriangleArea(a, b, c));
}

template<std::floating_point T>
std::optional<Vector<T, 3>> TriangleNormal(const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c, T relativeTolerance)
{
    const Vector<T, 3> u = b - a;
    const Vector<T, 3> v = c - a;
    const Vector<T, 3> n = Vector<T, 3>::Cross(u, v);
    const T length = n.Length();
    // 辺の長さの積で正規化した |u × v| は 2 辺のなす角の正弦です。座標の単位に依存しない判定にするため相対値で比べます。
    if (std::isfinite(length) == false || length <= relativeTolerance * u.Length() * v.Length())
    {
        return std::nullopt;
    }
    return n / length;
}

template<std::floating_point T>
Matrix<T, 3> TetrahedronEdgeMatrix(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3)
{
    const Vector<T, 3> e1 = x1 - x0;
    const Vector<T, 3> e2 = x2 - x0;
    const Vector<T, 3> e3 = x3 - x0;
    // Matrix は行優先格納なので、列ベクトル e_i は m[行][i] に入ります。
    return Matrix<T, 3>{
        e1.x, e2.x, e3.x,
        e1.y, e2.y, e3.y,
        e1.z, e2.z, e3.z};
}

template<std::floating_point T>
T SignedTetrahedronVolume(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3)
{
    // det[e1, e2, e3] = e1 · (e2 × e3)（スカラー三重積）です。
    const Vector<T, 3> e1 = x1 - x0;
    const Vector<T, 3> e2 = x2 - x0;
    const Vector<T, 3> e3 = x3 - x0;
    return Vector<T, 3>::Dot(e1, Vector<T, 3>::Cross(e2, e3)) / T(6);
}

template<std::floating_point T>
T TetrahedronVolume(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3)
{
    return std::abs(SignedTetrahedronVolume(x0, x1, x2, x3));
}

template<std::floating_point T, std::size_t N>
Vector<T, N> TriangleCentroid(const Vector<T, N>& a, const Vector<T, N>& b, const Vector<T, N>& c)
{
    return (a + b + c) / T(3);
}

template<std::floating_point T>
Vector<T, 3> TetrahedronCentroid(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3)
{
    return (x0 + x1 + x2 + x3) / T(4);
}

template<std::floating_point T, std::size_t N>
std::array<T, 3> TriangleEdgeLengths(const Vector<T, N>& a, const Vector<T, N>& b, const Vector<T, N>& c)
{
    return std::array<T, 3>{(b - a).Length(), (c - b).Length(), (a - c).Length()};
}

template<std::floating_point T>
std::array<T, 6> TetrahedronEdgeLengths(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3)
{
    const std::array<Vector<T, 3>, 4> points{x0, x1, x2, x3};
    std::array<T, 6> result{};
    for (std::size_t i = 0; i < TetrahedronEdges.size(); ++i)
    {
        result[i] = (points[TetrahedronEdges[i][1]] - points[TetrahedronEdges[i][0]]).Length();
    }
    return result;
}

template<std::floating_point T>
std::optional<Circumsphere<T, 2>> TriangleCircumcircle(const Vector<T, 2>& a, const Vector<T, 2>& b, const Vector<T, 2>& c, T relativeTolerance)
{
    const Vector<T, 2> u = b - a;
    const Vector<T, 2> v = c - a;
    const T cross = Vector<T, 2>::Cross(u, v);
    if (std::isfinite(cross) == false || std::abs(cross) <= relativeTolerance * u.Length() * v.Length())
    {
        return std::nullopt;
    }
    // a を原点とした外心 o は連立方程式 2 u·o = |u|²、2 v·o = |v|² の解で、Cramer の公式で求めます（分母は 2 (u × v)）。
    const T uu = u.LengthSq();
    const T vv = v.LengthSq();
    const T denominator = T(2) * cross;
    const Vector<T, 2> offset{(v.y * uu - u.y * vv) / denominator, (u.x * vv - v.x * uu) / denominator};
    return detail::MakeCircumsphere(a, offset);
}

template<std::floating_point T>
std::optional<Circumsphere<T, 3>> TriangleCircumcircle(const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c, T relativeTolerance)
{
    const Vector<T, 3> u = b - a;
    const Vector<T, 3> v = c - a;
    const Vector<T, 3> n = Vector<T, 3>::Cross(u, v);
    const T nn = n.LengthSq();
    if (std::isfinite(nn) == false || std::sqrt(nn) <= relativeTolerance * u.Length() * v.Length())
    {
        return std::nullopt;
    }
    // a を原点とした外心は (|v|² (n × u) + |u|² (v × n)) / (2 |n|²) です（n = u × v、中心は三角形の平面上）。
    const Vector<T, 3> offset = (Vector<T, 3>::Cross(n, u) * v.LengthSq() + Vector<T, 3>::Cross(v, n) * u.LengthSq()) / (T(2) * nn);
    return detail::MakeCircumsphere(a, offset);
}

template<std::floating_point T>
std::optional<Circumsphere<T, 3>> TetrahedronCircumsphere(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3, T relativeTolerance)
{
    const Vector<T, 3> e1 = x1 - x0;
    const Vector<T, 3> e2 = x2 - x0;
    const Vector<T, 3> e3 = x3 - x0;
    const T determinant = Vector<T, 3>::Dot(e1, Vector<T, 3>::Cross(e2, e3));
    if (std::isfinite(determinant) == false || std::abs(determinant) <= relativeTolerance * e1.Length() * e2.Length() * e3.Length())
    {
        return std::nullopt;
    }
    // x0 を原点とした外心 o は 2 e_i·o = |e_i|²（i = 1, 2, 3）の解で、Cramer の公式から
    // o = (|e1|² (e2 × e3) + |e2|² (e3 × e1) + |e3|² (e1 × e2)) / (2 det[e1, e2, e3]) です。
    const Vector<T, 3> numerator = Vector<T, 3>::Cross(e2, e3) * e1.LengthSq() + Vector<T, 3>::Cross(e3, e1) * e2.LengthSq() + Vector<T, 3>::Cross(e1, e2) * e3.LengthSq();
    return detail::MakeCircumsphere(x0, numerator / (T(2) * determinant));
}
}
