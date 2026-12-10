#pragma once
#include <cmath>
#include <utility>
namespace Raven::math
{
template<std::floating_point T>
constexpr T EvaluatePolynomial(std::span<const T> coefficients, T x) noexcept
{
    T result = 0;
    for (std::size_t i = coefficients.size(); i > 0; --i)
    {
        result = result * x + coefficients[i - 1];
    }
    return result;
}

template<std::floating_point T>
constexpr T EvaluateHorner(std::span<const T> coefficients, T x) noexcept
{
    return EvaluatePolynomial(coefficients, x);
}

template<std::floating_point T>
T EvaluateEstrin(std::span<const T> coefficients, T x) noexcept
{
    // 係数を2個ずつ結合した列を作業領域に作り、x の冪を2乗しながら同じ結合を繰り返します。
    // 動的確保を避けるため、64 項ごとの固定長バッファで処理し、それを超える次数は Horner に任せます
    // （ゲーム用途の近似多項式は高々十数次で、64 項を超える入力は想定していません）。
    constexpr std::size_t MaxTerms = 64;
    const std::size_t count = coefficients.size();
    if (count == 0)
    {
        return 0;
    }
    if (count > MaxTerms)
    {
        return EvaluatePolynomial(coefficients, x);
    }
    T work[MaxTerms] = {};
    std::size_t length = 0;
    for (std::size_t i = 0; i < count; i += 2)
    {
        const T high = (i + 1 < count) ? coefficients[i + 1] : T(0);
        work[length] = coefficients[i] + high * x;
        ++length;
    }
    T power = x * x;
    while (length > 1)
    {
        std::size_t next = 0;
        for (std::size_t i = 0; i < length; i += 2)
        {
            const T high = (i + 1 < length) ? work[i + 1] : T(0);
            work[next] = work[i] + high * power;
            ++next;
        }
        length = next;
        power = power * power;
    }
    return work[0];
}

template<std::floating_point T>
constexpr PolynomialValueAndDerivative<T> EvaluatePolynomialWithDerivative(std::span<const T> coefficients, T x) noexcept
{
    // Horner 法の漸化式 p_k = p_{k+1}·x + c_k を x で微分すると d_k = d_{k+1}·x + p_{k+1} になります。
    PolynomialValueAndDerivative<T> result;
    for (std::size_t i = coefficients.size(); i > 0; --i)
    {
        result.m_Derivative = result.m_Derivative * x + result.m_Value;
        result.m_Value = result.m_Value * x + coefficients[i - 1];
    }
    return result;
}

template<std::floating_point T>
std::vector<T> MakeTaylorCoefficients(std::span<const T> derivatives)
{
    std::vector<T> coefficients(derivatives.size());
    T factorial = 1;
    for (std::size_t k = 0; k < derivatives.size(); ++k)
    {
        if (k > 0)
        {
            factorial *= static_cast<T>(k);
        }
        coefficients[k] = derivatives[k] / factorial;
    }
    return coefficients;
}

template<std::floating_point T>
constexpr T EvaluateTaylor(std::span<const T> coefficients, T center, T x) noexcept
{
    return EvaluatePolynomial(coefficients, x - center);
}

namespace detail
{
template<std::floating_point T>
bool SolveLinearSystemInPlace(std::vector<T>& a, std::vector<T>& b, std::size_t n)
{
    for (std::size_t column = 0; column < n; ++column)
    {
        std::size_t pivot = column;
        T pivotMagnitude = std::abs(a[column * n + column]);
        for (std::size_t row = column + 1; row < n; ++row)
        {
            const T magnitude = std::abs(a[row * n + column]);
            if (magnitude > pivotMagnitude)
            {
                pivot = row;
                pivotMagnitude = magnitude;
            }
        }
        // NaN も含めて「正の値でない」ピボットは解けないものとして扱います。
        if ((pivotMagnitude > 0) == false)
        {
            return false;
        }
        if (pivot != column)
        {
            for (std::size_t k = 0; k < n; ++k)
            {
                std::swap(a[pivot * n + k], a[column * n + k]);
            }
            std::swap(b[pivot], b[column]);
        }
        for (std::size_t row = column + 1; row < n; ++row)
        {
            const T factor = a[row * n + column] / a[column * n + column];
            if (factor == 0)
            {
                continue;
            }
            for (std::size_t k = column; k < n; ++k)
            {
                a[row * n + k] -= factor * a[column * n + k];
            }
            b[row] -= factor * b[column];
        }
    }
    for (std::size_t i = n; i > 0; --i)
    {
        const std::size_t row = i - 1;
        T sum = b[row];
        for (std::size_t k = row + 1; k < n; ++k)
        {
            sum -= a[row * n + k] * b[k];
        }
        b[row] = sum / a[row * n + row];
    }
    return true;
}
}
}
