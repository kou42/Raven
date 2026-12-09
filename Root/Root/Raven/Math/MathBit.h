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
// x が正の2の累乗か判定します。ゼロは false です。
template <BitUnsigned T>
[[nodiscard]] constexpr bool IsPowerOfTwo(T x) noexcept;

// x 以上の最小の2の累乗を返します。ゼロは1、表現不能なら nullopt です。
template <BitUnsigned T>
[[nodiscard]] constexpr std::optional<T> NextPowerOfTwo(T x) noexcept;

// x 以下の最大の2の累乗を返します。ゼロは0です。
template <BitUnsigned T>
[[nodiscard]] constexpr T PrevPowerOfTwo(T x) noexcept;

// x が正の2の累乗 alignment の倍数か判定します。
template <BitUnsigned T>
[[nodiscard]] constexpr bool IsAligned(T x, T alignment) noexcept;

// x 以下の最大の alignment の倍数を返します。不正な alignment は nullopt です。
template <BitUnsigned T>
[[nodiscard]] constexpr std::optional<T> AlignDown(T x, T alignment) noexcept;

// x 以上の最小の alignment の倍数を返します。不正な alignment や桁あふれは nullopt です。
template <BitUnsigned T>
[[nodiscard]] constexpr std::optional<T> AlignUp(T x, T alignment) noexcept;

// 整数除算 a/b の数学的な切り上げを返します。ゼロ除算・表現不能結果は nullopt です。
template <Integer T>
[[nodiscard]] constexpr std::optional<T> CeilDiv(T a, T b) noexcept;

// 整数除算 a/b の数学的な切り下げを返します。ゼロ除算・表現不能結果は nullopt です。
template <Integer T>
[[nodiscard]] constexpr std::optional<T> FloorDiv(T a, T b) noexcept;

// 2整数の絶対値の最大公約数を符号なし型で返します。
template <Integer T>
[[nodiscard]] constexpr std::make_unsigned_t<T> GCD(T a, T b) noexcept;

// 2整数の絶対値の最小公倍数を返します。表現不能なら nullopt です。
template <Integer T>
[[nodiscard]] constexpr std::optional<std::make_unsigned_t<T>> LCM(T a, T b) noexcept;

// x のビット列に含まれる1の個数を返します。
template <BitUnsigned T>
[[nodiscard]] constexpr int PopCount(T x) noexcept;

// 最上位ビットから連続する0の個数を返します。ゼロなら型のビット幅です。
template <BitUnsigned T>
[[nodiscard]] constexpr int CountLeadingZeros(T x) noexcept;

// 最下位ビットから連続する0の個数を返します。ゼロなら型のビット幅です。
template <BitUnsigned T>
[[nodiscard]] constexpr int CountTrailingZeros(T x) noexcept;

// x の全ビットの並び順を反転します。
template <BitUnsigned T>
[[nodiscard]] constexpr T ReverseBits(T x) noexcept;

struct Morton2D { std::uint32_t m_X; std::uint32_t m_Y; };
struct Morton3D { std::uint32_t m_X; std::uint32_t m_Y; std::uint32_t m_Z; };
// 2軸の32bit座標を交互に配置し、64bit Morton code に変換します。
[[nodiscard]] constexpr std::uint64_t MortonEncode2D(std::uint32_t x, std::uint32_t y) noexcept;
// 64bit Morton code から2軸の32bit座標を復元します。
[[nodiscard]] constexpr Morton2D MortonDecode2D(std::uint64_t code) noexcept;
// 3D は各軸21bit。範囲外は nullopt。
// 3軸の21bit座標を交互に配置し、63bit Morton code に変換します。範囲外は nullopt です。
[[nodiscard]] constexpr std::optional<std::uint64_t> MortonEncode3D(std::uint32_t x, std::uint32_t y, std::uint32_t z) noexcept;
// 63bit Morton code から3軸の座標を復元します。最上位ビットが1なら nullopt です。
[[nodiscard]] constexpr std::optional<Morton3D> MortonDecode3D(std::uint64_t code) noexcept;

}

#include "Raven/Math/MathBit.inl"
