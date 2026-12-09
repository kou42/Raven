#pragma once

namespace Raven::math
{

template <std::floating_point T>
[[nodiscard]] inline T Exp(T x) noexcept
{
    return std::exp(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Exp2(T x) noexcept
{
    return std::exp2(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Expm1(T x) noexcept
{
    return std::expm1(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Log(T x) noexcept
{
    return std::log(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Log2(T x) noexcept
{
    return std::log2(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Log10(T x) noexcept
{
    return std::log10(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Log1p(T x) noexcept
{
    return std::log1p(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Sinh(T x) noexcept
{
    return std::sinh(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Cosh(T x) noexcept
{
    return std::cosh(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Tanh(T x) noexcept
{
    return std::tanh(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Asinh(T x) noexcept
{
    return std::asinh(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Acosh(T x) noexcept
{
    return std::acosh(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Atanh(T x) noexcept
{
    return std::atanh(x);
}

template <std::floating_point T>
[[nodiscard]] inline T LogBase(T x, T base) noexcept
{
    if (std::isfinite(base) == false || base <= T{0} || base == T{1})
    {
        return NaNV<T>;
    }
    return Log(x) / Log(base);
}

} // namespace Raven::math
