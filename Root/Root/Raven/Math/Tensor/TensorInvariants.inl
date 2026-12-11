#pragma once
#include <algorithm>
#include <cmath>
namespace Raven::math::tensor
{
template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr T FirstInvariant(const Matrix<T, N>& value)
{
    return value.Trace();
}

template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr T SecondInvariant(const Matrix<T, N>& value)
{
    // ((tr A)² − tr(A²)) / 2 = Σ(i<j) (Aii Ajj − Aij Aji)。2 での除算がないため整数でも厳密です。
    T sum{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = i + 1; j < N; ++j)
        {
            sum = sum + (value[i][i] * value[j][j] - value[i][j] * value[j][i]);
        }
    }
    return sum;
}

template<Raven::math::detail::VectorElement T>
constexpr T ThirdInvariant(const Matrix<T, 3>& value)
{
    // 第 1 行での余因子展開です。
    return value[0][0] * (value[1][1] * value[2][2] - value[1][2] * value[2][1])
        - value[0][1] * (value[1][0] * value[2][2] - value[1][2] * value[2][0])
        + value[0][2] * (value[1][0] * value[2][1] - value[1][1] * value[2][0]);
}

template<Raven::math::detail::VectorElement T>
constexpr PrincipalInvariantSet<T> PrincipalInvariants(const Matrix<T, 3>& value)
{
    return PrincipalInvariantSet<T>{FirstInvariant(value), SecondInvariant(value), ThirdInvariant(value)};
}

template<FractionalElement T, std::size_t N>
constexpr T J2(const Matrix<T, N>& value)
{
    const Matrix<T, N> deviatoric = Deviatoric(value);
    return FrobeniusInner(deviatoric, deviatoric) / T(2);
}

template<FractionalElement T>
constexpr T J3(const Matrix<T, 3>& value)
{
    return ThirdInvariant(Deviatoric(value));
}

template<std::floating_point T, std::size_t N>
std::optional<PrincipalDecomposition<T, N>> PrincipalValues(const Matrix<T, N>& value, T separationTolerance, T eigenTolerance)
{
    if (separationTolerance < 0 || std::isfinite(separationTolerance) == false)
    {
        return std::nullopt;
    }
    const auto eigen = JacobiEigenvalue(ToDense(value), eigenTolerance);
    if (eigen.has_value() == false || eigen->m_Converged == false)
    {
        return std::nullopt;
    }

    PrincipalDecomposition<T, N> result;
    result.m_Sweeps = eigen->m_Sweeps;
    T maxAbs = 0;
    for (std::size_t k = 0; k < N; ++k)
    {
        result.m_Values[k] = eigen->m_Values[k];
        maxAbs = std::max(maxAbs, std::abs(eigen->m_Values[k]));
    }
    result.m_Directions = FromDense(eigen->m_Vectors);

    if constexpr (N == 3)
    {
        // 固有ベクトルの符号は任意なので、最後の列の符号を反転して右手系（det = +1）にそろえます。
        // 回転行列として使えるようにするためで、固有ベクトルであることは変わりません。
        if (result.m_Directions.Determinant() < 0)
        {
            for (std::size_t row = 0; row < N; ++row)
            {
                result.m_Directions[row][N - 1] = -result.m_Directions[row][N - 1];
            }
        }
    }

    // 昇順なので、隣接する主値との差だけを見れば重複を判定できます。全主値がゼロ（零行列）なら全方向が非一意です。
    const T limit = separationTolerance * maxAbs;
    for (std::size_t k = 0; k < N; ++k)
    {
        bool isUnique = true;
        if (k > 0 && result.m_Values[k] - result.m_Values[k - 1] <= limit)
        {
            isUnique = false;
        }
        if (k + 1 < N && result.m_Values[k + 1] - result.m_Values[k] <= limit)
        {
            isUnique = false;
        }
        result.m_IsDirectionUnique[k] = isUnique;
    }
    return result;
}
}
