#pragma once
#include "Raven/Math/Approximation/Polynomial.h"
#include "Raven/Math/MathConstants.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>
namespace Raven::math
{
namespace detail
{
// 誤差関数の符号付き極値（参照点の候補）です。
template<std::floating_point T>
struct RemezExtremum
{
    T m_X = 0;
    T m_Error = 0;
};

// t ∈ [-1, 1] での T_0(t)..T_{count-1}(t) を3項漸化式で values に書き込みます。
template<std::floating_point T>
void EvaluateChebyshevBasis(T t, std::size_t count, T* pValues)
{
    if (count == 0)
    {
        return;
    }
    pValues[0] = 1;
    if (count == 1)
    {
        return;
    }
    pValues[1] = t;
    for (std::size_t k = 2; k < count; ++k)
    {
        pValues[k] = T(2) * t * pValues[k - 1] - pValues[k - 2];
    }
}

// 誤差の重み s(x) です。絶対誤差では 1、相対誤差では |f(x)| です。
template<std::floating_point T>
T RemezErrorScale(MinimaxErrorKind kind, T value)
{
    return kind == MinimaxErrorKind::Absolute ? T(1) : std::abs(value);
}

// 参照点で p(x_i) + (-1)^i·E·s(x_i) = f(x_i) を解き、係数（Chebyshev 基底）と E を求めます。
template<std::floating_point T, class F>
bool SolveRemezSystem(F& f, const std::vector<T>& reference, T lower, T upper, std::size_t degree, MinimaxErrorKind kind, ChebyshevSeries<T>& series, T& levelledError)
{
    const std::size_t n = degree + 2;
    std::vector<T> matrix(n * n);
    std::vector<T> rhs(n);
    std::vector<T> basis(degree + 1);
    for (std::size_t i = 0; i < n; ++i)
    {
        const T x = reference[i];
        const T t = (T(2) * x - (lower + upper)) / (upper - lower);
        EvaluateChebyshevBasis(t, degree + 1, basis.data());
        for (std::size_t k = 0; k <= degree; ++k)
        {
            matrix[i * n + k] = basis[k];
        }
        const T value = static_cast<T>(f(x));
        const T scale = RemezErrorScale(kind, value);
        if ((scale > 0) == false || std::isfinite(value) == false)
        {
            return false;
        }
        matrix[i * n + degree + 1] = ((i % 2) == 0 ? T(1) : T(-1)) * scale;
        rhs[i] = value;
    }
    if (SolveLinearSystemInPlace(matrix, rhs, n) == false)
    {
        return false;
    }
    series.m_Lower = lower;
    series.m_Upper = upper;
    series.m_Coefficients.assign(rhs.begin(), rhs.begin() + static_cast<std::ptrdiff_t>(degree + 1));
    levelledError = std::abs(rhs[degree + 1]);
    return true;
}

// 重み付き誤差 e(x) = (p(x) - f(x)) / s(x) です。s(x) が 0 または非有限なら NaN を返します。
template<std::floating_point T, class F>
T RemezWeightedError(F& f, const ChebyshevSeries<T>& series, MinimaxErrorKind kind, T x)
{
    const T value = static_cast<T>(f(x));
    const T scale = RemezErrorScale(kind, value);
    if ((scale > 0) == false || std::isfinite(value) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return (EvaluateChebyshev(series, x) - value) / scale;
}
}

template<std::floating_point T, class F>
std::optional<MinimaxResult<T>> RemezPolynomial(F&& f, T lower, T upper, std::size_t degree, const MinimaxOptions<T>& options)
{
    if (std::isfinite(lower) == false || std::isfinite(upper) == false || (lower < upper) == false)
    {
        return std::nullopt;
    }
    const std::size_t referenceCount = degree + 2;
    const T middle = T(0.5) * (lower + upper);
    const T half = T(0.5) * (upper - lower);
    // 初期参照点は T_{degree+1} の極値点（Chebyshev の第2種点）で、最良近似の交代点のよい近似になっています。
    std::vector<T> reference(referenceCount);
    for (std::size_t i = 0; i < referenceCount; ++i)
    {
        const T angle = PiV<T> * static_cast<T>(i) / static_cast<T>(referenceCount - 1);
        reference[i] = middle - half * std::cos(angle);
    }
    reference.front() = lower;
    reference.back() = upper;

    MinimaxResult<T> result;
    if (detail::SolveRemezSystem(f, reference, lower, upper, degree, options.m_ErrorKind, result.m_Series, result.m_LevelledError) == false)
    {
        return std::nullopt;
    }
    const std::size_t gridCount = std::max<std::size_t>(options.m_SamplesPerNode, 4) * referenceCount;
    std::vector<T> grid(gridCount + 1);
    std::vector<T> errors(gridCount + 1);
    for (std::size_t iteration = 1; iteration <= options.m_MaxIterations; ++iteration)
    {
        result.m_Iterations = iteration;
        for (std::size_t i = 0; i <= gridCount; ++i)
        {
            // 格子も区間端に密な Chebyshev 型にし、端点付近で急変する誤差関数の極値を取り逃しにくくします。
            const T angle = PiV<T> * static_cast<T>(i) / static_cast<T>(gridCount);
            grid[i] = (i == 0) ? lower : ((i == gridCount) ? upper : middle - half * std::cos(angle));
            errors[i] = detail::RemezWeightedError(f, result.m_Series, options.m_ErrorKind, grid[i]);
            if (std::isnan(errors[i]) == true)
            {
                if (iteration == 1)
                {
                    return std::nullopt;
                }
                return result;
            }
        }
        // 同符号の連続区間ごとに |e| 最大の格子点を取り、隣接格子点の間で黄金分割探索により極値位置を精密化します。
        std::vector<detail::RemezExtremum<T>> extrema;
        std::size_t runStart = 0;
        while (runStart <= gridCount)
        {
            const bool isPositive = errors[runStart] >= 0;
            std::size_t runEnd = runStart;
            std::size_t best = runStart;
            while (runEnd + 1 <= gridCount && (errors[runEnd + 1] >= 0) == isPositive)
            {
                ++runEnd;
                if (std::abs(errors[runEnd]) > std::abs(errors[best]))
                {
                    best = runEnd;
                }
            }
            T left = grid[best == 0 ? 0 : best - 1];
            T right = grid[best == gridCount ? gridCount : best + 1];
            detail::RemezExtremum<T> extremum{grid[best], errors[best]};
            constexpr T GoldenRatioConjugate = T(0.6180339887498949);
            for (int step = 0; step < 40 && right - left > 0; ++step)
            {
                const T x1 = right - GoldenRatioConjugate * (right - left);
                const T x2 = left + GoldenRatioConjugate * (right - left);
                const T e1 = detail::RemezWeightedError(f, result.m_Series, options.m_ErrorKind, x1);
                const T e2 = detail::RemezWeightedError(f, result.m_Series, options.m_ErrorKind, x2);
                // 符号が逆の点は同じ極値の候補にしません（符号付きで比較）。
                const T s1 = isPositive == true ? e1 : -e1;
                const T s2 = isPositive == true ? e2 : -e2;
                if (s1 > s2)
                {
                    right = x2;
                }
                else
                {
                    left = x1;
                }
                if (std::abs(e1) > std::abs(extremum.m_Error) && (e1 >= 0) == isPositive)
                {
                    extremum = detail::RemezExtremum<T>{x1, e1};
                }
                if (std::abs(e2) > std::abs(extremum.m_Error) && (e2 >= 0) == isPositive)
                {
                    extremum = detail::RemezExtremum<T>{x2, e2};
                }
            }
            extrema.push_back(extremum);
            runStart = runEnd + 1;
        }
        // 極値が多すぎる場合は、両端のうち |e| の小さい方を取り除きます。交代性は保たれ、全体の最大誤差の点は残ります。
        while (extrema.size() > referenceCount)
        {
            if (std::abs(extrema.front().m_Error) < std::abs(extrema.back().m_Error))
            {
                extrema.erase(extrema.begin());
            }
            else
            {
                extrema.pop_back();
            }
        }
        T maxError = 0;
        T minError = std::numeric_limits<T>::infinity();
        for (const auto& extremum : extrema)
        {
            maxError = std::max(maxError, std::abs(extremum.m_Error));
            minError = std::min(minError, std::abs(extremum.m_Error));
        }
        result.m_MaxError = maxError;
        if (extrema.size() < referenceCount)
        {
            return result;
        }
        if (maxError - minError <= options.m_Tolerance * maxError)
        {
            result.m_IsConverged = true;
            return result;
        }
        for (std::size_t i = 0; i < referenceCount; ++i)
        {
            reference[i] = extrema[i].m_X;
        }
        MinimaxResult<T> next = result;
        if (detail::SolveRemezSystem(f, reference, lower, upper, degree, options.m_ErrorKind, next.m_Series, next.m_LevelledError) == false)
        {
            return result;
        }
        result = std::move(next);
    }
    return result;
}
}
