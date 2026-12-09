#pragma once

namespace Raven::math
{

template <Scalar T>
[[nodiscard]] constexpr auto Abs(T value) noexcept
{
    if constexpr (std::signed_integral<T>)
    {
        using U = std::make_unsigned_t<T>;
        return value < T{0} ? static_cast<U>(U{0} - static_cast<U>(value)) : static_cast<U>(value);
    }
    else if constexpr (std::floating_point<T>)
    {
        return std::fabs(value);
    }
    else
    {
        return value;
    }
}

template <Scalar T>
[[nodiscard]] constexpr int Sign(T value) noexcept
{
    return (T{0} < value) - (value < T{0});
}

template <std::floating_point T>
[[nodiscard]] constexpr T CopySign(T magnitude, T sign) noexcept
{
    return std::copysign(magnitude, sign);
}

template <Scalar T>
[[nodiscard]] constexpr T Min(T a, T b) noexcept
{
    return b < a ? b : a;
}

template <Scalar T>
[[nodiscard]] constexpr T Max(T a, T b) noexcept
{
    return a < b ? b : a;
}

template <Scalar T>
[[nodiscard]] constexpr MinMaxResult<T> MinMax(T a, T b) noexcept
{
    return b < a ? MinMaxResult<T>{b, a} : MinMaxResult<T>{a, b};
}

template <Scalar T>
[[nodiscard]] constexpr T Clamp(T value, T low, T high) noexcept
{
    return value < low ? low : (high < value ? high : value);
}

template <Scalar T>
[[nodiscard]] constexpr T Saturate(T value) noexcept
{
    return Clamp(value, T{0}, T{1});
}

template <std::floating_point T>
[[nodiscard]] constexpr T Square(T value) noexcept
{
    return value * value;
}

template <std::floating_point T>
[[nodiscard]] constexpr T Cube(T value) noexcept
{
    return value * value * value;
}

template <std::floating_point T>
[[nodiscard]] inline T Sqrt(T value) noexcept
{
    return std::sqrt(value);
}

template <std::floating_point T>
[[nodiscard]] inline T InvSqrt(T value) noexcept
{
    return T{1} / std::sqrt(value);
}

template <std::floating_point T>
[[nodiscard]] inline T Cbrt(T value) noexcept
{
    return std::cbrt(value);
}

template <std::floating_point T>
[[nodiscard]] inline T Pow(T base, T exponent) noexcept
{
    return std::pow(base, exponent);
}

template <std::floating_point T>
[[nodiscard]] constexpr T Reciprocal(T value) noexcept
{
    return T{1} / value;
}

template <std::floating_point T>
[[nodiscard]] inline T Hypot(T x, T y) noexcept
{
    return std::hypot(x, y);
}

template <std::floating_point T>
[[nodiscard]] inline T Hypot(T x, T y, T z) noexcept
{
    return std::hypot(x, y, z);
}

template <std::floating_point T>
[[nodiscard]] inline T Fma(T a, T b, T c) noexcept
{
    return std::fma(a, b, c);
}

} // namespace Raven::math
