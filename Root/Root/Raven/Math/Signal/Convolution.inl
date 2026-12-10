#pragma once
#include <cstddef>
namespace Raven::math
{
template<std::floating_point T>
std::vector<T> Convolve(std::span<const T> a, std::span<const T> b)
{
    std::vector<T> result;
    if (a.empty() == true || b.empty() == true)
    {
        return result;
    }
    result.assign(a.size() + b.size() - 1, T(0));
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        for (std::size_t j = 0; j < b.size(); ++j)
        {
            result[i + j] += a[i] * b[j];
        }
    }
    return result;
}

template<std::floating_point T>
std::vector<T> CrossCorrelate(std::span<const T> a, std::span<const T> b)
{
    std::vector<T> result;
    if (a.empty() == true || b.empty() == true)
    {
        return result;
    }
    result.assign(a.size() + b.size() - 1, T(0));
    const std::size_t last = b.size() - 1;
    // c[k] = Σᵢ a[i + k - last]·b[i] を、a の添字 p = i + k - last から k = p - i + last として足し込みます。
    for (std::size_t p = 0; p < a.size(); ++p)
    {
        for (std::size_t i = 0; i < b.size(); ++i)
        {
            result[p + last - i] += a[p] * b[i];
        }
    }
    return result;
}
}
