#pragma once
#include "Raven/Math/MathConstants.h"
#include <cmath>
namespace Raven::math
{
template<std::floating_point T, class F>
std::optional<ChebyshevSeries<T>> FitChebyshev(F&& f, T lower, T upper, std::size_t degree)
{
    if (std::isfinite(lower) == false || std::isfinite(upper) == false || (lower < upper) == false)
    {
        return std::nullopt;
    }
    const std::size_t count = degree + 1;
    const T half = T(0.5) * (upper - lower);
    const T middle = T(0.5) * (upper + lower);
    std::vector<T> values(count);
    for (std::size_t j = 0; j < count; ++j)
    {
        // 第1種 Chebyshev 点 t_j = cos(π(j + 1/2)/n) です。
        const T angle = PiV<T> * (static_cast<T>(j) + T(0.5)) / static_cast<T>(count);
        values[j] = static_cast<T>(f(middle + half * std::cos(angle)));
    }
    ChebyshevSeries<T> series;
    series.m_Lower = lower;
    series.m_Upper = upper;
    series.m_Coefficients.resize(count);
    // 離散直交性 Σ_j T_k(t_j)T_m(t_j) = (n/2)δ_km（k = m = 0 のときは n）から係数を求めます（離散コサイン変換と同じ形）。
    for (std::size_t k = 0; k < count; ++k)
    {
        T sum = 0;
        for (std::size_t j = 0; j < count; ++j)
        {
            const T angle = PiV<T> * static_cast<T>(k) * (static_cast<T>(j) + T(0.5)) / static_cast<T>(count);
            sum += values[j] * std::cos(angle);
        }
        const T scale = (k == 0) ? T(1) : T(2);
        series.m_Coefficients[k] = scale * sum / static_cast<T>(count);
    }
    return series;
}

template<std::floating_point T>
T EvaluateChebyshev(std::span<const T> coefficients, T t) noexcept
{
    if (coefficients.empty() == true)
    {
        return 0;
    }
    // Clenshaw: b_k = c_k + 2t·b_{k+1} - b_{k+2}、結果は c_0 + t·b_1 - b_2 です。
    T next = 0;
    T nextNext = 0;
    for (std::size_t k = coefficients.size() - 1; k >= 1; --k)
    {
        const T current = coefficients[k] + T(2) * t * next - nextNext;
        nextNext = next;
        next = current;
    }
    return coefficients[0] + t * next - nextNext;
}

template<std::floating_point T>
T EvaluateChebyshev(const ChebyshevSeries<T>& series, T x) noexcept
{
    const T width = series.m_Upper - series.m_Lower;
    if (width == 0)
    {
        return series.m_Coefficients.empty() == true ? T(0) : series.m_Coefficients[0];
    }
    const T t = (T(2) * x - (series.m_Lower + series.m_Upper)) / width;
    return EvaluateChebyshev(std::span<const T>(series.m_Coefficients), t);
}

template<std::floating_point T>
std::vector<T> ChebyshevToMonomial(const ChebyshevSeries<T>& series)
{
    const std::size_t count = series.m_Coefficients.size();
    std::vector<T> result(count, T(0));
    if (count == 0)
    {
        return result;
    }
    // t = α·x + β として T_k(t) を x の多項式で持ち、漸化式 T_{k+1} = 2t·T_k - T_{k-1} で順に作りながら係数を足し込みます。
    const T width = series.m_Upper - series.m_Lower;
    const T alpha = (width == 0) ? T(0) : T(2) / width;
    const T beta = (width == 0) ? T(0) : -(series.m_Lower + series.m_Upper) / width;
    std::vector<T> previous(count, T(0));
    std::vector<T> current(count, T(0));
    previous[0] = 1;
    result[0] += series.m_Coefficients[0];
    if (count == 1)
    {
        return result;
    }
    current[0] = beta;
    current[1] = alpha;
    for (std::size_t i = 0; i < count; ++i)
    {
        result[i] += series.m_Coefficients[1] * current[i];
    }
    for (std::size_t k = 2; k < count; ++k)
    {
        std::vector<T> next(count, T(0));
        for (std::size_t i = 0; i < count; ++i)
        {
            next[i] = T(2) * beta * current[i] - previous[i];
            if (i > 0)
            {
                next[i] += T(2) * alpha * current[i - 1];
            }
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            result[i] += series.m_Coefficients[k] * next[i];
        }
        previous = std::move(current);
        current = std::move(next);
    }
    return result;
}
}
