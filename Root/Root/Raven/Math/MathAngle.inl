#pragma once

namespace Raven::math
{

template <std::floating_point T>
[[nodiscard]] constexpr T ToRadians(T degrees) noexcept
{
    return degrees * DegToRadV<T>;
}

template <std::floating_point T>
[[nodiscard]] constexpr T ToDegrees(T radians) noexcept
{
    return radians * RadToDegV<T>;
}

template <std::floating_point T>
[[nodiscard]] inline T NormalizeAngleSigned(T angle) noexcept
{
    if (std::isfinite(angle) == false)
    {
        return NaNV<T>;
    }
    const T r = std::remainder(angle, TwoPiV<T>);
    return r >= PiV<T> ? -PiV<T> : r;
}

template <std::floating_point T>
[[nodiscard]] inline T NormalizeAnglePositive(T angle) noexcept
{
    return PositiveMod(angle, TwoPiV<T>);
}

template <std::floating_point T>
[[nodiscard]] inline T DeltaAngle(T from, T to) noexcept
{
    return NormalizeAngleSigned(NormalizeAngleSigned(to) - NormalizeAngleSigned(from));
}

template <std::floating_point T>
[[nodiscard]] inline T LerpAngle(T from, T to, T t) noexcept
{
    return from + DeltaAngle(from, to) * t;
}

template <std::floating_point T>
[[nodiscard]] inline T LerpAngleClamped(T from, T to, T t) noexcept
{
    return LerpAngle(from, to, std::clamp(t, T{0}, T{1}));
}

template <std::floating_point T>
[[nodiscard]] inline T MoveTowardsAngle(T from, T to, T maxDelta) noexcept
{
    if (std::isfinite(maxDelta) == false || maxDelta < T{0})
    {
        return NaNV<T>;
    }
    const T delta = DeltaAngle(from, to);
    return from + std::clamp(delta, -maxDelta, maxDelta);
}

template <std::floating_point T>
[[nodiscard]] inline T UnwrapAngle(T previous, T angle) noexcept
{
    return previous + DeltaAngle(previous, angle);
}

} // namespace Raven::math
