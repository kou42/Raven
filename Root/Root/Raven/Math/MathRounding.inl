#pragma once

namespace Raven::math
{

template <std::floating_point T>
[[nodiscard]] inline T Floor(T x) noexcept
{
    return std::floor(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Ceil(T x) noexcept
{
    return std::ceil(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Round(T x) noexcept
{
    return std::round(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Trunc(T x) noexcept
{
    return std::trunc(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Frac(T x) noexcept
{
    return x - std::floor(x);
}

template <std::floating_point T>
[[nodiscard]] inline T Fmod(T x, T y) noexcept
{
    return std::fmod(x, y);
}

template <std::floating_point T>
[[nodiscard]] inline T PositiveMod(T x, T period) noexcept
{
    if (std::isfinite(x) == false || std::isfinite(period) == false || period <= T{0})
    {
        return NaNV<T>;
    }
    T r = std::fmod(x, period);
    if (r < T{0})
    {
        r += period;
    }
    return r >= period || r == T{0} ? T{0} : r;
}

template <std::floating_point T>
[[nodiscard]] inline T Wrap(T x, T low, T high) noexcept
{
    const T width = high - low;
    if (std::isfinite(x) == false || std::isfinite(low) == false || std::isfinite(high) == false || std::isfinite(width) == false || width <= T{0})
    {
        return NaNV<T>;
    }
    if (x >= low && x < high)
    {
        return x;
    }
    // 差 x-low の overflow を避けるため個別に剰余を取ります。
    const T offset = PositiveMod(PositiveMod(x, width) - PositiveMod(low, width), width);
    const T result = low + offset;
    return result >= high ? low : result;
}

template <std::floating_point T>
[[nodiscard]] inline T Repeat(T x, T period) noexcept
{
    return PositiveMod(x, period);
}

template <std::floating_point T>
[[nodiscard]] inline T PingPong(T x, T length) noexcept
{
    if (std::isfinite(length) == false || length <= T{0} || length > std::numeric_limits<T>::max() / T{2})
    {
        return NaNV<T>;
    }
    const T r = PositiveMod(x, T{2} * length);
    return r <= length ? r : T{2} * length - r;
}

template <std::floating_point T>
[[nodiscard]] inline T Snap(T x, T step) noexcept
{
    if (std::isfinite(x) == false || std::isfinite(step) == false || step <= T{0})
    {
        return NaNV<T>;
    }
    // quotient の overflow を避け、半端値はゼロから遠い側へ丸めます。
    const T r = std::fmod(x, step);
    const T base = x - r;
    return std::fabs(r) >= step - std::fabs(r) ? base + std::copysign(step, x) : base;
}

template <std::floating_point T>
[[nodiscard]] inline T Quantize(T x, T step) noexcept
{
    return Snap(x, step);
}

}
