#pragma once
#include "Raven/Math/Precision/DoubleWord.h"
#include <algorithm>
namespace Raven::math
{
template<std::floating_point T>
T CompensatedDot(std::span<const T> a, std::span<const T> b) noexcept
{
    const std::size_t count = std::min(a.size(), b.size());
    if (count == 0)
    {
        return 0;
    }
    const ErrorFreeResult<T> first = TwoProduct(a[0], b[0]);
    T p = first.m_Value;
    T s = first.m_Error;
    for (std::size_t i = 1; i < count; ++i)
    {
        const ErrorFreeResult<T> product = TwoProduct(a[i], b[i]);
        const ErrorFreeResult<T> sum = TwoSum(p, product.m_Value);
        p = sum.m_Value;
        s += sum.m_Error + product.m_Error;
    }
    return p + s;
}

template<std::floating_point T>
T CompensatedHorner(std::span<const T> coefficients, T x) noexcept
{
    if (coefficients.empty() == true)
    {
        return 0;
    }
    T s = coefficients.back();
    T correction = 0;
    for (std::size_t i = coefficients.size() - 1; i > 0; --i)
    {
        const ErrorFreeResult<T> product = TwoProduct(s, x);
        const ErrorFreeResult<T> sum = TwoSum(product.m_Value, coefficients[i - 1]);
        s = sum.m_Value;
        correction = correction * x + (product.m_Error + sum.m_Error);
    }
    return s + correction;
}
}
