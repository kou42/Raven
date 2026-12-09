#pragma once

namespace Raven::math
{

template <std::floating_point T>
[[nodiscard]] inline T Sin(T x) noexcept
{
    return std::sin(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Cos(T x) noexcept
{
    return std::cos(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Tan(T x) noexcept
{
    return std::tan(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Asin(T x) noexcept
{
    return std::asin(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Acos(T x) noexcept
{
    return std::acos(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Atan(T x) noexcept
{
    return std::atan(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Atan2(T y, T x) noexcept
{
    return std::atan2(y, x);
}

template <std::floating_point T>
[[nodiscard]] inline SinCosResult<T> SinCos(T x) noexcept
{
    return {Sin(x), Cos(x)};
}

template <std::floating_point T>
[[nodiscard]] inline T SafeAsin(T x) noexcept
{
    return std::isfinite(x) ? Asin(std::clamp(x, T{-1}, T{1})) : NaNV<T>;
}

template <std::floating_point T>
[[nodiscard]] inline T SafeAcos(T x) noexcept
{
    return std::isfinite(x) ? Acos(std::clamp(x, T{-1}, T{1})) : NaNV<T>;
}

template <std::floating_point T>
[[nodiscard]] inline T SinPi(T x) noexcept
{
    if (std::isfinite(x) == false)
    {
        return NaNV<T>;
    }
    const T r = std::remainder(x, T{2});
    if (r == T{0} || std::fabs(r) == T{1})
    {
        return std::copysign(T{0}, x);
    }
    const T a = std::fabs(r);
    const T reduced = a > T{0.5} ? T{1} - a : a;
    return std::copysign(Sin(PiV<T> * reduced), r);
}

template <std::floating_point T>
[[nodiscard]] inline T CosPi(T x) noexcept
{
    if (std::isfinite(x) == false)
    {
        return NaNV<T>;
    }
    const T r = std::fabs(std::remainder(x, T{2}));
    if (r == T{0.5})
    {
        return T{0};
    }
    if (r == T{1})
    {
        return T{-1};
    }
    return r < T{0.5} ? Sin(PiV<T> * (T{0.5} - r)) : -Sin(PiV<T> * (r - T{0.5}));
}

template <std::floating_point T>
[[nodiscard]] inline T Sinc(T x) noexcept
{
    return x == T{0} ? T{1} : Sin(x) / x;
}

} // namespace Raven::math
