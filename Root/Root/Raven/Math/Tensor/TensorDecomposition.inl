#pragma once
#include <algorithm>
#include <cmath>
namespace Raven::math::tensor
{
namespace detail
{
// 成分の最大絶対値を maxAbs に書き込みます。非有限成分を含めば false を返します（許容値の基準が決まらないため）。
template<std::floating_point T, std::size_t N>
bool MaxAbsIfFinite(const Matrix<T, N>& value, T& maxAbs)
{
    maxAbs = 0;
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            if (std::isfinite(value[i][j]) == false)
            {
                return false;
            }
            maxAbs = std::max(maxAbs, std::abs(value[i][j]));
        }
    }
    return true;
}
}

template<std::floating_point T>
constexpr T DefaultTensorTolerance() noexcept
{
    return T(16) * std::numeric_limits<T>::epsilon();
}

template<FractionalElement T, std::size_t N>
constexpr Matrix<T, N> Symmetric(const Matrix<T, N>& value)
{
    Matrix<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            result[i][j] = (value[i][j] + value[j][i]) / T(2);
        }
    }
    return result;
}

template<FractionalElement T, std::size_t N>
constexpr Matrix<T, N> Skew(const Matrix<T, N>& value)
{
    Matrix<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            result[i][j] = (value[i][j] - value[j][i]) / T(2);
        }
    }
    return result;
}

template<FractionalElement T, std::size_t N>
constexpr SymmetricSkewParts<T, N> DecomposeSymmetricSkew(const Matrix<T, N>& value)
{
    return SymmetricSkewParts<T, N>{Symmetric(value), Skew(value)};
}

template<std::floating_point T, std::size_t N>
bool IsSymmetric(const Matrix<T, N>& value, T relativeTolerance)
{
    T maxAbs = 0;
    if (detail::MaxAbsIfFinite(value, maxAbs) == false)
    {
        return false;
    }
    const T limit = relativeTolerance * maxAbs;
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = i + 1; j < N; ++j)
        {
            if (std::abs(value[i][j] - value[j][i]) > limit)
            {
                return false;
            }
        }
    }
    return true;
}

template<std::floating_point T, std::size_t N>
bool IsSkew(const Matrix<T, N>& value, T relativeTolerance)
{
    T maxAbs = 0;
    if (detail::MaxAbsIfFinite(value, maxAbs) == false)
    {
        return false;
    }
    const T limit = relativeTolerance * maxAbs;
    for (std::size_t i = 0; i < N; ++i)
    {
        // j = i の場合は |2Aii| を判定します（反対称なら対角はゼロ）。
        for (std::size_t j = i; j < N; ++j)
        {
            if (std::abs(value[i][j] + value[j][i]) > limit)
            {
                return false;
            }
        }
    }
    return true;
}

template<FractionalElement T, std::size_t N>
constexpr Matrix<T, N> Spherical(const Matrix<T, N>& value)
{
    const T mean = value.Trace() / T(static_cast<int>(N));
    Matrix<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i][i] = mean;
    }
    return result;
}

template<FractionalElement T, std::size_t N>
constexpr Matrix<T, N> Deviatoric(const Matrix<T, N>& value)
{
    return value - Spherical(value);
}

template<FractionalElement T, std::size_t N>
constexpr SphericalDeviatoricParts<T, N> DecomposeSphericalDeviatoric(const Matrix<T, N>& value)
{
    const Matrix<T, N> spherical = Spherical(value);
    return SphericalDeviatoricParts<T, N>{spherical, value - spherical};
}
}
