#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/DenseSVD.h"

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
struct PolarFactors
{
    Matrix<T, 3> m_Left;
    Matrix<T, 3> m_Right;
    std::array<T, 3> m_Singular{};
    T m_Scale{};
    std::size_t m_Rank{};
};

template<std::floating_point T>
std::optional<PolarFactors<T>> ComputePolarFactors(const Matrix<T, 3>& matrix, T tolerance)
{
    if (std::isfinite(tolerance) == false || tolerance <= T{} || tolerance >= T{1})
    {
        return std::nullopt;
    }
    PolarFactors<T> factors;
    for (const auto& row : matrix.m)
    {
        for (const T value : row)
        {
            if (std::isfinite(value) == false)
            {
                return std::nullopt;
            }
            factors.m_Scale = std::max(factors.m_Scale, std::abs(value));
        }
    }
    if (factors.m_Scale == T{})
    {
        factors.m_Left = Matrix<T, 3>::Identity();
        factors.m_Right = Matrix<T, 3>::Identity();
        return factors;
    }

    // Jacobi SVD 内部で二乗和を取るので、分解前に最大成分でスケーリングします。
    auto normalized = ToDense(matrix);
    for (auto& row : normalized)
    {
        for (T& value : row)
        {
            value /= factors.m_Scale;
        }
    }
    const auto svd = SingularValueDecompose(normalized);
    if (svd.has_value() == false || svd->m_Converged == false)
    {
        return std::nullopt;
    }
    factors.m_Left = FromDense(svd->m_U);
    factors.m_Right = FromDense(svd->m_V);
    factors.m_Singular = svd->m_Singular;
    const T cutoff = factors.m_Singular[0] * tolerance;
    while (factors.m_Rank < 3 && factors.m_Singular[factors.m_Rank] > cutoff)
    {
        ++factors.m_Rank;
    }
    for (std::size_t column = factors.m_Rank; column < 3; ++column)
    {
        // 既存の列の直交補空間へ各座標軸を射影し、長さが最大の軸を選びます。
        // 同じ長さなら x、y、z の順を優先します。
        Vector<T, 3> best;
        T bestLengthSquared{};
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            Vector<T, 3> candidate;
            candidate[axis] = T{1};
            for (std::size_t previous = 0; previous < column; ++previous)
            {
                const auto basis = factors.m_Left.Column(previous);
                candidate -= basis * Vector<T, 3>::Dot(basis, candidate);
            }
            const T lengthSquared = candidate.LengthSq();
            if (lengthSquared > bestLengthSquared)
            {
                best = candidate;
                bestLengthSquared = lengthSquared;
            }
        }
        const auto unit = best / std::sqrt(bestLengthSquared);
        for (std::size_t row = 0; row < 3; ++row)
        {
            factors.m_Left.m[row][column] = unit[row];
        }
        factors.m_Singular[column] = T{};
    }
    return factors;
}

template<std::floating_point T>
ClosestRotationResult<T> ComposeOrthogonalFactor(const PolarFactors<T>& factors, bool requiresProperRotation)
{
    auto rotation = factors.m_Left * factors.m_Right.Transposed();
    const bool hasCorrection = requiresProperRotation && rotation.Determinant() < T{};
    if (hasCorrection == true)
    {
        rotation = rotation - OuterProduct(factors.m_Left.Column(2), factors.m_Right.Column(2)) * T{2};
    }
    return {rotation, factors.m_Rank, hasCorrection};
}
}

template<std::floating_point T>
std::optional<PolarDecompositionResult<T>> PolarDecompose(const Matrix<T, 3>& matrix, T tolerance)
{
    const auto factors = detail::ComputePolarFactors(matrix, tolerance);
    if (factors.has_value() == false)
    {
        return std::nullopt;
    }
    Matrix<T, 3> stretch;
    for (std::size_t row = 0; row < 3; ++row)
    {
        for (std::size_t column = row; column < 3; ++column)
        {
            T value{};
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                value += factors->m_Right.m[row][axis] * factors->m_Singular[axis] * factors->m_Right.m[column][axis];
            }
            value *= factors->m_Scale;
            if (std::isfinite(value) == false)
            {
                return std::nullopt;
            }
            stretch.m[row][column] = value;
            stretch.m[column][row] = value;
        }
    }
    return PolarDecompositionResult<T>{factors->m_Left * factors->m_Right.Transposed(), stretch, factors->m_Rank};
}

template<std::floating_point T>
std::optional<ClosestRotationResult<T>> ClosestRotation(const Matrix<T, 3>& matrix, T tolerance)
{
    const auto factors = detail::ComputePolarFactors(matrix, tolerance);
    if (factors.has_value() == false)
    {
        return std::nullopt;
    }
    return detail::ComposeOrthogonalFactor(*factors, true);
}
}
