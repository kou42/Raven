#pragma once

namespace Raven::math
{

template <std::floating_point T>
[[nodiscard]] inline bool NearlyEqual(T a, T b, T absoluteTolerance, T relativeTolerance) noexcept
{
    if (std::isfinite(absoluteTolerance) == false || std::isfinite(relativeTolerance) == false || absoluteTolerance < T{0} || relativeTolerance < T{0})
    {
        return false;
    }
    if (a == b)
    {
        return true;
    }
    if (std::isfinite(a) == false || std::isfinite(b) == false)
    {
        return false;
    }
    const T scale = std::max(std::fabs(a), std::fabs(b));
    return std::fabs(a - b) <= absoluteTolerance || std::fabs(a / scale - b / scale) <= relativeTolerance;
}

template <std::floating_point T>
[[nodiscard]] inline bool NearlyZero(T x, T tolerance) noexcept
{
    return std::isfinite(tolerance) && tolerance >= T{0} && std::fabs(x) <= tolerance;
}

template <std::floating_point T>
[[nodiscard]] inline T AbsoluteError(T actual, T reference) noexcept
{
    return std::fabs(actual - reference);
}

template <std::floating_point T>
[[nodiscard]] inline T RelativeError(T actual, T reference) noexcept
{
    if (reference == T{0})
    {
        return actual == T{0} ? T{0} : (std::isnan(actual) ? NaNV<T> : InfinityV<T>);
    }
    if (std::isfinite(actual) && std::isfinite(reference) && std::signbit(actual) == std::signbit(reference))
    {
        return std::fabs(actual - reference) / std::fabs(reference);
    }
    return std::fabs(actual / reference - T{1});
}

template <std::floating_point T>
[[nodiscard]] inline T Ulp(T x) noexcept
{
    if (std::isfinite(x) == false)
    {
        return NaNV<T>;
    }
    x = std::fabs(x);
    const T next = std::nextafter(x, InfinityV<T>);
    return std::isinf(next) ? x - std::nextafter(x, T{0}) : next - x;
}

template <std::floating_point T>
[[nodiscard]] inline bool IsFinite(T x) noexcept
{
    return std::isfinite(x);
}

template <std::floating_point T>
[[nodiscard]] inline bool IsNaN(T x) noexcept
{
    return std::isnan(x);
}

template <std::floating_point T>
[[nodiscard]] inline bool IsInf(T x) noexcept
{
    return std::isinf(x);
}

template <std::floating_point T>
[[nodiscard]] inline bool IsNormal(T x) noexcept
{
    return std::isnormal(x);
}

template <std::floating_point T>
[[nodiscard]] inline T SafeDivide(T a, T b, T fallback) noexcept
{
    if (std::isfinite(a) == false || std::isfinite(b) == false || b == T{0})
    {
        return fallback;
    }
    const T result = a / b;
    return std::isfinite(result) ? result : fallback;
}

template <std::floating_point T>
[[nodiscard]] inline T SafeReciprocal(T x, T fallback) noexcept
{
    return SafeDivide(T{1}, x, fallback);
}

template <std::floating_point T>
[[nodiscard]] inline T SafeSqrt(T x, T fallback) noexcept
{
    return std::isfinite(x) && x >= T{0} ? std::sqrt(x) : fallback;
}

template <std::floating_point T>
[[nodiscard]] inline T NextAfter(T x, T toward) noexcept
{
    return std::nextafter(x, toward);
}

template <std::floating_point T>
[[nodiscard]] inline T KahanSum(std::span<const T> values) noexcept
{
    T sum = T{0};
    T correction = T{0};
    for (T value : values)
    {
        const T y = value - correction;
        const T next = sum + y;
        correction = (next - sum) - y;
        sum = next;
    }
    return sum;
}

template <std::floating_point T>
[[nodiscard]] inline T NeumaierSum(std::span<const T> values) noexcept
{
    T sum = T{0};
    T correction = T{0};
    for (T value : values)
    {
        const T next = sum + value;
        correction += std::fabs(sum) >= std::fabs(value) ? (sum - next) + value : (value - next) + sum;
        sum = next;
    }
    return sum + correction;
}

template <UlpFloat T>
[[nodiscard]] inline std::optional<std::uint64_t> UlpDistance(T a, T b) noexcept
{
    if (std::isfinite(a) == false || std::isfinite(b) == false)
    {
        return std::nullopt;
    }
    using U = std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint64_t>;
    const U sign = U{1} << (std::numeric_limits<U>::digits - 1);
    const auto key = [sign](T x) -> U
    {
        const U bits = std::bit_cast<U>(x);
        return (bits & sign) != 0 ? sign - (bits & (sign - U{1})) : sign + bits;
    };
    const U ka = key(a);
    const U kb = key(b);
    return static_cast<std::uint64_t>(ka >= kb ? ka - kb : kb - ka);
}

}
