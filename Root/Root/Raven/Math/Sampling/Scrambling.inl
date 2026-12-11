#pragma once

#include <algorithm>
#include <cmath>

namespace Raven::math
{
namespace detail
{
[[nodiscard]] constexpr std::uint32_t ScrambleHash(std::uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    return value ^ (value >> 16);
}
}

template<std::floating_point T>
std::optional<T> OwenScrambledSobol(std::uint32_t index, std::uint32_t dimension, std::uint32_t seed)
{
    if (dimension >= SobolMaxDimension)
    {
        return std::nullopt;
    }
    const auto bits = static_cast<std::uint32_t>(std::ldexp(Sobol<double>(index, dimension), 32));
    const auto key = detail::ScrambleHash(seed ^ detail::ScrambleHash(dimension + 1u));
    std::uint32_t prefix = 1;
    std::uint32_t result = 0;
    for (int offset = 31; offset >= 0; --offset)
    {
        const auto digit = (bits >> offset) & 1u;
        const auto flip = detail::ScrambleHash(key ^ prefix) & 1u;
        result = (result << 1) | (digit ^ flip);
        prefix = (prefix << 1) | digit;
    }
    return std::min(std::ldexp(static_cast<T>(result), -32), std::nextafter(T{1}, T{}));
}

template<std::floating_point T>
std::optional<T> MisBalanceWeight(T a, T b)
{
    if (std::isfinite(a) == false || std::isfinite(b) == false || a < T{} || b < T{})
    {
        return std::nullopt;
    }
    const T scale = std::max(a, b);
    return scale == T{} ? T{} : (a / scale) / (a / scale + b / scale);
}

template<std::floating_point T>
std::optional<T> MisPowerWeight(T a, T b)
{
    if (std::isfinite(a) == false || std::isfinite(b) == false || a < T{} || b < T{})
    {
        return std::nullopt;
    }
    const T scale = std::max(a, b);
    if (scale == T{})
    {
        return T{};
    }
    const T x = a / scale;
    const T y = b / scale;
    return x * x / (x * x + y * y);
}
}
