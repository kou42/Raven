#pragma once

namespace Raven::math
{

template <BitUnsigned T>
[[nodiscard]] constexpr bool IsPowerOfTwo(T x) noexcept
{
    return std::has_single_bit(x);
}

template <BitUnsigned T>
[[nodiscard]] constexpr std::optional<T> NextPowerOfTwo(T x) noexcept
{
    const T top = static_cast<T>(T{1} << (std::numeric_limits<T>::digits - 1));
    return x > top ? std::nullopt : std::optional<T>{std::bit_ceil(x)};
}

template <BitUnsigned T>
[[nodiscard]] constexpr T PrevPowerOfTwo(T x) noexcept
{
    return std::bit_floor(x);
}

template <BitUnsigned T>
[[nodiscard]] constexpr bool IsAligned(T x, T alignment) noexcept
{
    return IsPowerOfTwo(alignment) && x % alignment == 0;
}

template <BitUnsigned T>
[[nodiscard]] constexpr std::optional<T> AlignDown(T x, T alignment) noexcept
{
    if (IsPowerOfTwo(alignment) == false)
    {
        return std::nullopt;
    }
    return static_cast<T>(x - x % alignment);
}

template <BitUnsigned T>
[[nodiscard]] constexpr std::optional<T> AlignUp(T x, T alignment) noexcept
{
    if (IsPowerOfTwo(alignment) == false)
    {
        return std::nullopt;
    }
    const T remainder = static_cast<T>(x % alignment);
    const T delta = remainder == 0 ? T{0} : static_cast<T>(alignment - remainder);
    return delta > std::numeric_limits<T>::max() - x ? std::nullopt : std::optional<T>{static_cast<T>(x + delta)};
}

template <Integer T>
[[nodiscard]] constexpr std::optional<T> CeilDiv(T a, T b) noexcept
{
    if (b == 0 || (std::signed_integral<T> && a == std::numeric_limits<T>::min() && b == static_cast<T>(-1)))
    {
        return std::nullopt;
    }
    const T q = static_cast<T>(a / b);
    const T r = static_cast<T>(a % b);
    return static_cast<T>(q + (r != 0 && (r > 0) == (b > 0)));
}

template <Integer T>
[[nodiscard]] constexpr std::optional<T> FloorDiv(T a, T b) noexcept
{
    if (b == 0 || (std::signed_integral<T> && a == std::numeric_limits<T>::min() && b == static_cast<T>(-1)))
    {
        return std::nullopt;
    }
    const T q = static_cast<T>(a / b);
    const T r = static_cast<T>(a % b);
    return static_cast<T>(q - (r != 0 && (r > 0) != (b > 0)));
}

template <Integer T>
[[nodiscard]] constexpr std::make_unsigned_t<T> GCD(T a, T b) noexcept
{
    return std::gcd(Abs(a), Abs(b));
}

template <Integer T>
[[nodiscard]] constexpr std::optional<std::make_unsigned_t<T>> LCM(T a, T b) noexcept
{
    using U = std::make_unsigned_t<T>;
    const U x = Abs(a);
    const U y = Abs(b);
    if (x == 0 || y == 0)
    {
        return U{0};
    }
    const U q = static_cast<U>(x / std::gcd(x, y));
    return q > std::numeric_limits<U>::max() / y ? std::nullopt : std::optional<U>{static_cast<U>(q * y)};
}

template <BitUnsigned T>
[[nodiscard]] constexpr int PopCount(T x) noexcept
{
    return std::popcount(x);
}

template <BitUnsigned T>
[[nodiscard]] constexpr int CountLeadingZeros(T x) noexcept
{
    return std::countl_zero(x);
}

template <BitUnsigned T>
[[nodiscard]] constexpr int CountTrailingZeros(T x) noexcept
{
    return std::countr_zero(x);
}

template <BitUnsigned T>
[[nodiscard]] constexpr T ReverseBits(T x) noexcept
{
    T result = 0;
    for (int i = 0; i < std::numeric_limits<T>::digits; ++i)
    {
        result = static_cast<T>((result << 1) | (x & T{1}));
        x = static_cast<T>(x >> 1);
    }
    return result;
}

constexpr std::uint64_t MortonEncode2D(std::uint32_t x, std::uint32_t y) noexcept
{
    std::uint64_t code = 0;
    for (unsigned i = 0; i < 32; ++i)
    {
        code |= std::uint64_t{(x >> i) & 1u} << (2 * i);
        code |= std::uint64_t{(y >> i) & 1u} << (2 * i + 1);
    }
    return code;
}
constexpr Morton2D MortonDecode2D(std::uint64_t code) noexcept
{
    Morton2D result{};
    for (unsigned i = 0; i < 32; ++i)
    {
        result.m_X |= static_cast<std::uint32_t>((code >> (2 * i)) & 1u) << i;
        result.m_Y |= static_cast<std::uint32_t>((code >> (2 * i + 1)) & 1u) << i;
    }
    return result;
}
constexpr std::optional<std::uint64_t> MortonEncode3D(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept
{
    if ((x | y | z) >= (1u << 21))
    {
        return std::nullopt;
    }
    std::uint64_t code = 0;
    for (unsigned i = 0; i < 21; ++i)
    {
        code |= std::uint64_t{(x >> i) & 1u} << (3 * i);
        code |= std::uint64_t{(y >> i) & 1u} << (3 * i + 1);
        code |= std::uint64_t{(z >> i) & 1u} << (3 * i + 2);
    }
    return code;
}
constexpr std::optional<Morton3D> MortonDecode3D(std::uint64_t code) noexcept
{
    if ((code >> 63) != 0)
    {
        return std::nullopt;
    }
    Morton3D result{};
    for (unsigned i = 0; i < 21; ++i)
    {
        result.m_X |= static_cast<std::uint32_t>((code >> (3 * i)) & 1u) << i;
        result.m_Y |= static_cast<std::uint32_t>((code >> (3 * i + 1)) & 1u) << i;
        result.m_Z |= static_cast<std::uint32_t>((code >> (3 * i + 2)) & 1u) << i;
    }
    return result;
}

}
