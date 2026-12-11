#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
namespace Raven::math::geometry
{
namespace detail
{
// 辺 (i, j) における内側の二面角です。残りの頂点 k, l へのベクトルを辺に垂直な平面へ射影し、そのなす角を atan2 で求めます。
// atan2 は acos より、角度が 0 や π に近い場合（sliver など）の精度が良いため使います。
template<std::floating_point T>
T DihedralAngle(const Vector<T, 3>& xi, const Vector<T, 3>& xj, const Vector<T, 3>& xk, const Vector<T, 3>& xl)
{
    const Vector<T, 3> edge = xj - xi;
    const T edgeSq = edge.LengthSq();
    const Vector<T, 3> u = xk - xi;
    const Vector<T, 3> v = xl - xi;
    const Vector<T, 3> uPerpendicular = u - edge * (Vector<T, 3>::Dot(u, edge) / edgeSq);
    const Vector<T, 3> vPerpendicular = v - edge * (Vector<T, 3>::Dot(v, edge) / edgeSq);
    return std::atan2(Vector<T, 3>::Cross(uPerpendicular, vPerpendicular).Length(), Vector<T, 3>::Dot(uPerpendicular, vPerpendicular));
}
}

template<std::floating_point T>
std::optional<TetrahedronQuality<T>> EvaluateTetrahedronQuality(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3)
{
    const std::array<Vector<T, 3>, 4> points{x0, x1, x2, x3};
    for (const Vector<T, 3>& point : points)
    {
        if (detail::IsFinite(point) == false)
        {
            return std::nullopt;
        }
    }
    const std::array<T, 6> lengths = TetrahedronEdgeLengths(x0, x1, x2, x3);
    for (const T length : lengths)
    {
        if (length == 0 || std::isfinite(length) == false)
        {
            return std::nullopt;
        }
    }

    TetrahedronQuality<T> quality;
    const Vector<T, 3> e1 = x1 - x0;
    const Vector<T, 3> e2 = x2 - x0;
    const Vector<T, 3> e3 = x3 - x0;
    const T determinant = Vector<T, 3>::Dot(e1, Vector<T, 3>::Cross(e2, e3));
    if (std::isfinite(determinant) == false)
    {
        return std::nullopt;
    }
    quality.m_SignedVolume = determinant / T(6);
    quality.m_Orientation = determinant > 0 ? PredicateSign::Positive : (determinant < 0 ? PredicateSign::Negative : PredicateSign::Zero);
    const T absoluteDeterminant = std::abs(determinant);

    // 二面角: 辺 (i, j) と、その辺を含まない 2 頂点 (k, l) の組です（TetrahedronEdges と同じ順）。
    constexpr std::array<std::array<std::size_t, 4>, 6> edgeFaces{{{0, 1, 2, 3}, {0, 2, 1, 3}, {0, 3, 1, 2}, {1, 2, 0, 3}, {1, 3, 0, 2}, {2, 3, 0, 1}}};
    quality.m_MinDihedralAngle = std::numeric_limits<T>::infinity();
    quality.m_MaxDihedralAngle = -std::numeric_limits<T>::infinity();
    for (const std::array<std::size_t, 4>& item : edgeFaces)
    {
        const T angle = detail::DihedralAngle(points[item[0]], points[item[1]], points[item[2]], points[item[3]]);
        quality.m_MinDihedralAngle = std::min(quality.m_MinDihedralAngle, angle);
        quality.m_MaxDihedralAngle = std::max(quality.m_MaxDihedralAngle, angle);
    }

    // 半径比 3r / R: r = 3|V| / S = |det| / (2 S)（S は 4 面の面積の和）、R は外接球の半径です。
    const T surface = TriangleArea(x1, x2, x3) + TriangleArea(x0, x2, x3) + TriangleArea(x0, x1, x3) + TriangleArea(x0, x1, x2);
    if (absoluteDeterminant > 0)
    {
        // 外接球の半径は TetrahedronCircumsphere と同じ式ですが、品質評価では悪い要素ほど値が必要なため許容値による失敗は使いません。
        const Vector<T, 3> numerator = Vector<T, 3>::Cross(e2, e3) * e1.LengthSq() + Vector<T, 3>::Cross(e3, e1) * e2.LengthSq() + Vector<T, 3>::Cross(e1, e2) * e3.LengthSq();
        const T circumradius = numerator.Length() / (T(2) * absoluteDeterminant);
        const T inradius = absoluteDeterminant / (T(2) * surface);
        quality.m_RadiusRatio = T(3) * inradius / circumradius;
    }

    // Scaled Jacobian: 頂点 i に集まる 3 辺の行列式の絶対値はどの頂点でも |det| なので、分母（3 辺の長さの積）が最大の頂点で最小になります。
    // 正四面体（辺長 L）では |det| = L³ / √2 なので √2 倍して 1 に正規化します。
    const std::array<T, 4> vertexLengthProducts{
        lengths[0] * lengths[1] * lengths[2],
        lengths[0] * lengths[3] * lengths[4],
        lengths[1] * lengths[3] * lengths[5],
        lengths[2] * lengths[4] * lengths[5]};
    const T maxProduct = *std::max_element(vertexLengthProducts.begin(), vertexLengthProducts.end());
    quality.m_MinScaledJacobian = std::sqrt(T(2)) * absoluteDeterminant / maxProduct;

    // 条件数 κ = ‖A‖_F ‖A⁻¹‖_F / 3、A = Dm W⁻¹ です。W は辺長 1 の正四面体
    // (0, 0, 0), (1, 0, 0), (1/2, √3/2, 0), (1/2, √3/6, √(2/3)) の辺行列です。
    // W⁻¹ の列は w_i（W の列）の双対基底で、A の列は Dm の列を W⁻¹ で組み合わせたものです。
    if (absoluteDeterminant == 0)
    {
        quality.m_ConditionNumber = std::numeric_limits<T>::infinity();
        return quality;
    }
    const T sqrt3 = std::sqrt(T(3));
    const T sqrt6 = std::sqrt(T(6));
    // W⁻¹（行優先）。W = [[1, 1/2, 1/2], [0, √3/2, √3/6], [0, 0, √6/3]] の上三角行列の逆行列です。
    const Matrix<T, 3> inverseReference{
        T(1), T(-1) / sqrt3, T(-1) / sqrt6,
        T(0), T(2) / sqrt3, T(-1) / sqrt6,
        T(0), T(0), T(3) / sqrt6};
    const Matrix<T, 3> edgeMatrix = TetrahedronEdgeMatrix(x0, x1, x2, x3);
    const Matrix<T, 3> a = edgeMatrix * inverseReference;
    // A⁻¹ = W Dm⁻¹。Dm⁻¹ の行は (e2 × e3), (e3 × e1), (e1 × e2) を det で割ったものです。
    const Vector<T, 3> row1 = Vector<T, 3>::Cross(e2, e3) / determinant;
    const Vector<T, 3> row2 = Vector<T, 3>::Cross(e3, e1) / determinant;
    const Vector<T, 3> row3 = Vector<T, 3>::Cross(e1, e2) / determinant;
    const Matrix<T, 3> inverseEdgeMatrix{
        row1.x, row1.y, row1.z,
        row2.x, row2.y, row2.z,
        row3.x, row3.y, row3.z};
    const Matrix<T, 3> reference{
        T(1), T(1) / T(2), T(1) / T(2),
        T(0), sqrt3 / T(2), sqrt3 / T(6),
        T(0), T(0), sqrt6 / T(3)};
    const Matrix<T, 3> inverseA = reference * inverseEdgeMatrix;
    T normA = 0;
    T normInverseA = 0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            normA += a[i][j] * a[i][j];
            normInverseA += inverseA[i][j] * inverseA[i][j];
        }
    }
    quality.m_ConditionNumber = std::sqrt(normA) * std::sqrt(normInverseA) / T(3);
    return quality;
}
}
