#pragma once
#include "Raven/Math/Approximation/Polynomial.h"
namespace Raven::math
{
template<std::floating_point T>
T EvaluateRational(const RationalFunction<T>& function, T x) noexcept
{
    const T u = x - function.m_Center;
    const T numerator = EvaluatePolynomial(std::span<const T>(function.m_Numerator), u);
    const T denominator = EvaluatePolynomial(std::span<const T>(function.m_Denominator), u);
    return numerator / denominator;
}

template<std::floating_point T>
std::optional<RationalFunction<T>> PadeApproximant(std::span<const T> taylorCoefficients, std::size_t numeratorDegree, std::size_t denominatorDegree, T center)
{
    const std::size_t m = numeratorDegree;
    const std::size_t n = denominatorDegree;
    if (taylorCoefficients.size() < m + n + 1)
    {
        return std::nullopt;
    }
    const auto coefficient = [&](std::ptrdiff_t index) -> T
    {
        return index < 0 ? T(0) : taylorCoefficients[static_cast<std::size_t>(index)];
    };
    RationalFunction<T> result;
    result.m_Center = center;
    result.m_Denominator.assign(n + 1, T(0));
    result.m_Denominator[0] = 1;
    if (n > 0)
    {
        // k = m+1..m+n について Σ_{j=0}^{n} b_j·c_{k-j} = 0（b_0 = 1）を b_1..b_n について解きます。
        std::vector<T> matrix(n * n);
        std::vector<T> rhs(n);
        for (std::size_t row = 0; row < n; ++row)
        {
            const std::ptrdiff_t k = static_cast<std::ptrdiff_t>(m + 1 + row);
            for (std::size_t column = 0; column < n; ++column)
            {
                matrix[row * n + column] = coefficient(k - static_cast<std::ptrdiff_t>(column + 1));
            }
            rhs[row] = -coefficient(k);
        }
        if (detail::SolveLinearSystemInPlace(matrix, rhs, n) == false)
        {
            return std::nullopt;
        }
        for (std::size_t j = 0; j < n; ++j)
        {
            result.m_Denominator[j + 1] = rhs[j];
        }
    }
    // 分子は a_k = Σ_{j=0}^{min(k,n)} b_j·c_{k-j} です（P = Q·f の k 次係数）。
    result.m_Numerator.assign(m + 1, T(0));
    for (std::size_t k = 0; k <= m; ++k)
    {
        T sum = 0;
        for (std::size_t j = 0; j <= n && j <= k; ++j)
        {
            sum += result.m_Denominator[j] * coefficient(static_cast<std::ptrdiff_t>(k - j));
        }
        result.m_Numerator[k] = sum;
    }
    return result;
}
}
