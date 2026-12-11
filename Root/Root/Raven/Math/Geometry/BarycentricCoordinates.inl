#pragma once
#include <cmath>
namespace Raven::math::geometry
{
namespace detail
{
// 重心座標がすべて有限なら位置を添えて返し、そうでなければ（途中で溢れた場合など）nullopt を返します。
template<std::floating_point T, std::size_t VertexCount>
std::optional<BarycentricCoordinates<T, VertexCount>> MakeBarycentric(const std::array<T, VertexCount>& weights)
{
    for (const T weight : weights)
    {
        if (std::isfinite(weight) == false)
        {
            return std::nullopt;
        }
    }
    return BarycentricCoordinates<T, VertexCount>{weights, ClassifyBarycentric(weights)};
}
}

template<std::floating_point T, std::size_t VertexCount>
SimplexLocation ClassifyBarycentric(const std::array<T, VertexCount>& weights)
{
    bool hasZero = false;
    for (const T weight : weights)
    {
        if (weight < 0)
        {
            return SimplexLocation::Outside;
        }
        if (weight == 0)
        {
            hasZero = true;
        }
    }
    return hasZero == true ? SimplexLocation::Boundary : SimplexLocation::Inside;
}

template<std::floating_point T>
std::optional<BarycentricCoordinates<T, 3>> TriangleBarycentric(const Vector<T, 2>& p, const Vector<T, 2>& a, const Vector<T, 2>& b, const Vector<T, 2>& c, T relativeTolerance)
{
    const Vector<T, 2> u = b - a;
    const Vector<T, 2> v = c - a;
    const T area2 = Vector<T, 2>::Cross(u, v);
    if (std::isfinite(area2) == false || std::abs(area2) <= relativeTolerance * u.Length() * v.Length())
    {
        return std::nullopt;
    }
    // b_i は p を頂点 i の代わりに置いた三角形と元の三角形の符号付き面積の比です。b0 は和が 1 になるよう残りから求めます。
    const Vector<T, 2> w = p - a;
    const T weight1 = Vector<T, 2>::Cross(w, v) / area2;
    const T weight2 = Vector<T, 2>::Cross(u, w) / area2;
    return detail::MakeBarycentric(std::array<T, 3>{T(1) - weight1 - weight2, weight1, weight2});
}

template<std::floating_point T>
std::optional<BarycentricCoordinates<T, 3>> TriangleBarycentric(const Vector<T, 3>& p, const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c, T relativeTolerance)
{
    const Vector<T, 3> u = b - a;
    const Vector<T, 3> v = c - a;
    const Vector<T, 3> n = Vector<T, 3>::Cross(u, v);
    const T nn = n.LengthSq();
    if (std::isfinite(nn) == false || std::sqrt(nn) <= relativeTolerance * u.Length() * v.Length())
    {
        return std::nullopt;
    }
    // 2 次元版の面積比を法線方向の成分で表した式です。n との内積を取るため、平面外の成分は自動的に除かれ、射影点の座標になります。
    const Vector<T, 3> w = p - a;
    const T weight1 = Vector<T, 3>::Dot(Vector<T, 3>::Cross(w, v), n) / nn;
    const T weight2 = Vector<T, 3>::Dot(Vector<T, 3>::Cross(u, w), n) / nn;
    return detail::MakeBarycentric(std::array<T, 3>{T(1) - weight1 - weight2, weight1, weight2});
}

template<std::floating_point T>
std::optional<Matrix<T, 3>> InverseTetrahedronEdgeMatrix(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3, T relativeTolerance)
{
    const Vector<T, 3> e1 = x1 - x0;
    const Vector<T, 3> e2 = x2 - x0;
    const Vector<T, 3> e3 = x3 - x0;
    const Vector<T, 3> c23 = Vector<T, 3>::Cross(e2, e3);
    const T determinant = Vector<T, 3>::Dot(e1, c23);
    // |det| / (|e1||e2||e3|) は辺の長さで正規化した体積で、相似変換で変わらない悪条件の目安です。
    if (std::isfinite(determinant) == false || std::abs(determinant) <= relativeTolerance * e1.Length() * e2.Length() * e3.Length())
    {
        return std::nullopt;
    }
    // Dm = [e1, e2, e3] の逆行列の行は (e2 × e3), (e3 × e1), (e1 × e2) を det で割ったものです（随伴行列の公式）。
    const Vector<T, 3> row1 = c23 / determinant;
    const Vector<T, 3> row2 = Vector<T, 3>::Cross(e3, e1) / determinant;
    const Vector<T, 3> row3 = Vector<T, 3>::Cross(e1, e2) / determinant;
    const Matrix<T, 3> inverse{
        row1.x, row1.y, row1.z,
        row2.x, row2.y, row2.z,
        row3.x, row3.y, row3.z};
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            if (std::isfinite(inverse[i][j]) == false)
            {
                return std::nullopt;
            }
        }
    }
    return inverse;
}

template<std::floating_point T>
std::optional<BarycentricCoordinates<T, 4>> TetrahedronBarycentric(const Vector<T, 3>& p, const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3, T relativeTolerance)
{
    const std::optional<Matrix<T, 3>> inverse = InverseTetrahedronEdgeMatrix(x0, x1, x2, x3, relativeTolerance);
    if (inverse.has_value() == false)
    {
        return std::nullopt;
    }
    const Vector<T, 3> local = *inverse * (p - x0);
    return detail::MakeBarycentric(std::array<T, 4>{T(1) - local.x - local.y - local.z, local.x, local.y, local.z});
}

template<std::floating_point T, std::size_t N>
Vector<T, N> InterpolateBarycentric(const std::array<T, 3>& weights, const Vector<T, N>& a, const Vector<T, N>& b, const Vector<T, N>& c)
{
    return a * weights[0] + b * weights[1] + c * weights[2];
}

template<std::floating_point T, std::size_t N>
Vector<T, N> InterpolateBarycentric(const std::array<T, 4>& weights, const Vector<T, N>& x0, const Vector<T, N>& x1, const Vector<T, N>& x2, const Vector<T, N>& x3)
{
    return x0 * weights[0] + x1 * weights[1] + x2 * weights[2] + x3 * weights[3];
}

template<std::floating_point T>
std::optional<std::array<Vector<T, 3>, 4>> TetrahedronShapeFunctionGradients(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3, T relativeTolerance)
{
    const std::optional<Matrix<T, 3>> inverse = InverseTetrahedronEdgeMatrix(x0, x1, x2, x3, relativeTolerance);
    if (inverse.has_value() == false)
    {
        return std::nullopt;
    }
    // N_i（i = 1, 2, 3）は (Dm⁻¹ (p - X0))_i なので勾配は Dm⁻¹ の第 i 行です。N0 = 1 - Σ N_i なので勾配は残りの負の和です。
    const Vector<T, 3> gradient1 = inverse->Row(0);
    const Vector<T, 3> gradient2 = inverse->Row(1);
    const Vector<T, 3> gradient3 = inverse->Row(2);
    return std::array<Vector<T, 3>, 4>{-(gradient1 + gradient2 + gradient3), gradient1, gradient2, gradient3};
}
}
