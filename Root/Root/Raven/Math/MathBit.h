#pragma once

#include "Raven/Math/MathScalar.h"
#include <bit>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>

namespace Raven::math
{

template <typename T>
concept BitUnsigned = std::same_as<T, unsigned char> || std::same_as<T, unsigned short> || std::same_as<T, unsigned int> || std::same_as<T, unsigned long> || std::same_as<T, unsigned long long>;
template <typename T>
concept Integer = BitUnsigned<T> || std::same_as<T, signed char> || std::same_as<T, short> || std::same_as<T, int> || std::same_as<T, long> || std::same_as<T, long long>;

// optional は表現不能・不正な入力で nullopt。alignment は2の累乗。
// NextPowerOfTwo(0)=1、PrevPowerOfTwo(0)=0。GCD/LCM は非負 magnitude。
template <BitUnsigned T>
[[nodiscard]] constexpr bool IsPowerOfTwo(T x) noexcept;

template <BitUnsigned T>
[[nodiscard]] constexpr std::optional<T> NextPowerOfTwo(T x) noexcept;

template <BitUnsigned T>
[[nodiscard]] constexpr T PrevPowerOfTwo(T x) noexcept;

template <BitUnsigned T>
[[nodiscard]] constexpr bool IsAligned(T x, T alignment) noexcept;

template <BitUnsigned T>
[[nodiscard]] constexpr std::optional<T> AlignDown(T x, T alignment) noexcept;

template <BitUnsigned T>
[[nodiscard]] constexpr std::optional<T> AlignUp(T x, T alignment) noexcept;

template <Integer T>
[[nodiscard]] constexpr std::optional<T> CeilDiv(T a, T b) noexcept;

template <Integer T>
[[nodiscard]] constexpr std::optional<T> FloorDiv(T a, T b) noexcept;

template <Integer T>
[[nodiscard]] constexpr std::make_unsigned_t<T> GCD(T a, T b) noexcept;

template <Integer T>
[[nodiscard]] constexpr std::optional<std::make_unsigned_t<T>> LCM(T a, T b) noexcept;

template <BitUnsigned T>
[[nodiscard]] constexpr int PopCount(T x) noexcept;

template <BitUnsigned T>
[[nodiscard]] constexpr int CountLeadingZeros(T x) noexcept;

template <BitUnsigned T>
[[nodiscard]] constexpr int CountTrailingZeros(T x) noexcept;

template <BitUnsigned T>
[[nodiscard]] constexpr T ReverseBits(T x) noexcept;

struct Morton2D { std::uint32_t m_X; std::uint32_t m_Y; };
struct Morton3D { std::uint32_t m_X; std::uint32_t m_Y; std::uint32_t m_Z; };
[[nodiscard]] constexpr std::uint64_t MortonEncode2D(std::uint32_t x, std::uint32_t y) noexcept;
[[nodiscard]] constexpr Morton2D MortonDecode2D(std::uint64_t code) noexcept;
// 3D は各軸21bit。範囲外は nullopt。
[[nodiscard]] constexpr std::optional<std::uint64_t> MortonEncode3D(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept;
[[nodiscard]] constexpr std::optional<Morton3D> MortonDecode3D(std::uint64_t code) noexcept;

}

#include "Raven/Math/MathBit.inl"
