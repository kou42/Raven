#pragma once
#include "Raven/Math/Statistics/DescriptiveStatistics.h"
#include <cmath>
#include <limits>
namespace Raven::math
{
template<std::floating_point T>
std::optional<LinearRegressionResult<T>> LinearRegression(std::span<const T> x, std::span<const T> y)
{
    if (x.size() != y.size() || x.size() < 2)
    {
        return std::nullopt;
    }
    const T meanX = Mean(x).value();
    const T meanY = Mean(y).value();
    const T sxx = detail::CenteredProductSum(x, x, meanX, meanX);
    const T sxy = detail::CenteredProductSum(x, y, meanX, meanY);
    const T syy = detail::CenteredProductSum(y, y, meanY, meanY);
    if (sxx <= 0)
    {
        return std::nullopt;
    }
    LinearRegressionResult<T> result;
    result.m_Slope = sxy / sxx;
    result.m_Intercept = meanY - result.m_Slope * meanX;
    if (syy <= 0)
    {
        result.m_RSquared = 1;
    }
    else
    {
        // 単回帰では SS_res = Syy - Sxy²/Sxx なので、R² = Sxy²/(Sxx·Syy) です。
        result.m_RSquared = std::min(T(1), sxy * sxy / (sxx * syy));
    }
    return result;
}

template<std::size_t Degree, std::floating_point T>
std::optional<DenseVector<T, Degree + 1>> PolynomialRegression(std::span<const T> x, std::span<const T> y, T tolerance)
{
    constexpr std::size_t Columns = Degree + 1;
    if (x.size() != y.size() || x.size() < Columns)
    {
        return std::nullopt;
    }
    // r は上三角行列 R、qtb は Qᵀy の先頭 Columns 成分です。
    DenseMatrix<T, Columns> r{};
    DenseVector<T, Columns> qtb{};
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        DenseVector<T, Columns> row{};
        T power = 1;
        for (std::size_t j = 0; j < Columns; ++j)
        {
            row[j] = power;
            power *= x[i];
        }
        T rhs = y[i];
        // 新しい行を Givens 回転で1列ずつ消去し、R へ取り込みます。
        for (std::size_t j = 0; j < Columns; ++j)
        {
            if (row[j] == 0)
            {
                continue;
            }
            const T radius = std::hypot(r[j][j], row[j]);
            const T c = r[j][j] / radius;
            const T s = row[j] / radius;
            for (std::size_t k = j; k < Columns; ++k)
            {
                const T upper = r[j][k];
                const T lower = row[k];
                r[j][k] = c * upper + s * lower;
                row[k] = -s * upper + c * lower;
            }
            const T upperRhs = qtb[j];
            qtb[j] = c * upperRhs + s * rhs;
            rhs = -s * upperRhs + c * rhs;
        }
    }
    T maxDiagonal = 0;
    for (std::size_t j = 0; j < Columns; ++j)
    {
        maxDiagonal = std::max(maxDiagonal, std::abs(r[j][j]));
    }
    if (std::isfinite(maxDiagonal) == false)
    {
        return std::nullopt;
    }
    const T threshold = tolerance >= 0 ? tolerance : static_cast<T>(Columns) * std::numeric_limits<T>::epsilon() * maxDiagonal;
    DenseVector<T, Columns> coefficients{};
    for (std::size_t j = Columns; j-- > 0;)
    {
        if (std::abs(r[j][j]) <= threshold)
        {
            return std::nullopt;
        }
        T value = qtb[j];
        for (std::size_t k = j + 1; k < Columns; ++k)
        {
            value -= r[j][k] * coefficients[k];
        }
        coefficients[j] = value / r[j][j];
    }
    return coefficients;
}
}
