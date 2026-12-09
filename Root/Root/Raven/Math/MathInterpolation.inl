#pragma once

namespace Raven::math
{

template <std::floating_point T>
[[nodiscard]] constexpr T Lerp(T a, T b, T t) noexcept
{
    return std::lerp(a, b, t);
}

template <std::floating_point T>
[[nodiscard]] constexpr T LerpClamped(T a, T b, T t) noexcept
{
    return Lerp(a, b, std::clamp(t, T{0}, T{1}));
}

template <std::floating_point T>
[[nodiscard]] inline T InverseLerp(T a, T b, T value) noexcept
{
    if (std::isfinite(a) == false || std::isfinite(b) == false || std::isfinite(value) == false || a == b)
    {
        return NaNV<T>;
    }
    if (value == a)
    {
        return T{0};
    }
    if (value == b)
    {
        return T{1};
    }
    const T width = b - a;
    const T offset = value - a;
    if (std::isfinite(width) && std::isfinite(offset))
    {
        return offset / width;
    }
    return (value / T{2} - a / T{2}) / (b / T{2} - a / T{2});
}

template <std::floating_point T>
[[nodiscard]] inline T Remap(T value, T inA, T inB, T outA, T outB) noexcept
{
    const T t = InverseLerp(inA, inB, value);
    return std::isnan(t) ? t : Lerp(outA, outB, t);
}

template <std::floating_point T>
[[nodiscard]] inline T RemapClamped(T value, T inA, T inB, T outA, T outB) noexcept
{
    const T t = InverseLerp(inA, inB, value);
    return std::isnan(t) ? t : LerpClamped(outA, outB, t);
}

template <std::floating_point T>
[[nodiscard]] constexpr T Bilerp(const std::array<T, 4>& values, T x, T y) noexcept
{
    return Lerp(Lerp(values[0], values[1], x), Lerp(values[2], values[3], x), y);
}

template <std::floating_point T>
[[nodiscard]] constexpr T Trilerp(const std::array<T, 8>& values, T x, T y, T z) noexcept
{
    return Lerp(Bilerp(std::array<T, 4>{values[0], values[1], values[2], values[3]}, x, y), Bilerp(std::array<T, 4>{values[4], values[5], values[6], values[7]}, x, y), z);
}

template <std::floating_point T>
[[nodiscard]] constexpr T SmoothStep(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    return t * t * (T{3} - T{2} * t);
}

template <std::floating_point T>
[[nodiscard]] constexpr T SmootherStep(T t) noexcept
{
    t = std::clamp(t, T{0}, T{1});
    return t * t * t * (t * (t * T{6} - T{15}) + T{10});
}

template <std::floating_point T>
[[nodiscard]] inline T MoveTowards(T current, T target, T maxDelta) noexcept
{
    if (std::isfinite(current) == false || std::isfinite(target) == false || std::isfinite(maxDelta) == false || maxDelta < T{0})
    {
        return NaNV<T>;
    }
    if (std::fabs(target - current) <= maxDelta)
    {
        return target;
    }
    return current < target ? current + maxDelta : current - maxDelta;
}

template <std::floating_point T>
[[nodiscard]] inline T ExpDecay(T value, T rate, T deltaTime) noexcept
{
    if (std::isfinite(rate) == false || std::isfinite(deltaTime) == false || rate < T{0} || deltaTime < T{0})
    {
        return NaNV<T>;
    }
    return value * std::exp(-rate * deltaTime);
}

template <std::floating_point T>
[[nodiscard]] inline T Damp(T current, T target, T rate, T deltaTime) noexcept
{
    if (std::isfinite(rate) == false || std::isfinite(deltaTime) == false || rate < T{0} || deltaTime < T{0})
    {
        return NaNV<T>;
    }
    return Lerp(current, target, -std::expm1(-rate * deltaTime));
}

template <std::floating_point T>
[[nodiscard]] inline T HalfLifeDecay(T value, T halfLife, T deltaTime) noexcept
{
    if (std::isfinite(halfLife) == false || std::isfinite(deltaTime) == false || halfLife <= T{0} || deltaTime < T{0})
    {
        return NaNV<T>;
    }
    return value * std::exp2(-deltaTime / halfLife);
}

template <std::floating_point T>
[[nodiscard]] inline SmoothDampResult<T> SmoothDamp(T current, T target, T velocity, T smoothTime, T deltaTime) noexcept
{
    if (std::isfinite(current) == false || std::isfinite(target) == false || std::isfinite(velocity) == false || std::isfinite(smoothTime) == false || std::isfinite(deltaTime) == false || smoothTime <= T{0} || deltaTime < T{0})
    {
        return {NaNV<T>, NaNV<T>};
    }
    if (deltaTime == T{0})
    {
        return {current, velocity};
    }
    const T omega = T{2} / smoothTime;
    const T scaledTime = omega * deltaTime;
    const T decay = std::exp(-scaledTime);
    if (decay == T{0})
    {
        return {target, T{0}};
    }
    const T offset = current - target;
    const T slope = velocity + omega * offset;
    const T step = slope * deltaTime;
    return {target + (offset + step) * decay, (velocity - omega * step) * decay};
}

} // namespace Raven::math
