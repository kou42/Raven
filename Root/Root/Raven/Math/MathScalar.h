#pragma once

#include <concepts>
#include <type_traits>
#include <cmath>

namespace Raven::math
{

template <typename T>
concept Scalar = std::floating_point<T> || (std::integral<T> && std::same_as<T, bool> == false);

template <Scalar T>
struct MinMaxResult
{
    T m_Min;
    T m_Max;
};

// 符号付き整数は unsigned の絶対値を返し、最小値も表現可能にします。
template <Scalar T>
[[nodiscard]] constexpr auto Abs(T value) noexcept;

// NaN と ±0 は 0。符号ビットの取得には CopySign を使用します。
template <Scalar T>
[[nodiscard]] constexpr int Sign(T value) noexcept;

template <std::floating_point T>
[[nodiscard]] constexpr T CopySign(T magnitude, T sign) noexcept;

// 比較演算に従い、同値・unordered の場合は第1引数を返します。
template <Scalar T>
[[nodiscard]] constexpr T Min(T a, T b) noexcept;

template <Scalar T>
[[nodiscard]] constexpr T Max(T a, T b) noexcept;

template <Scalar T>
[[nodiscard]] constexpr MinMaxResult<T> MinMax(T a, T b) noexcept;

// low <= high が前提。NaN の境界は不可。value が NaN ならそのまま返します。
template <Scalar T>
[[nodiscard]] constexpr T Clamp(T value, T low, T high) noexcept;

template <Scalar T>
[[nodiscard]] constexpr T Saturate(T value) noexcept;

// 整数の暗黙の overflow を避けるため、累乗は浮動小数点型に限定します。
template <std::floating_point T>
[[nodiscard]] constexpr T Square(T value) noexcept;

template <std::floating_point T>
[[nodiscard]] constexpr T Cube(T value) noexcept;

// 以下の初等関数は標準数学関数の定義域・特殊値契約に従います。
template <std::floating_point T>
[[nodiscard]] inline T Sqrt(T value) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T InvSqrt(T value) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Cbrt(T value) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Pow(T base, T exponent) noexcept;

// ゼロ除算は IEEE 754 環境で符号付き無限大。安全版は Phase 04 で追加します。
template <std::floating_point T>
[[nodiscard]] constexpr T Reciprocal(T value) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Hypot(T x, T y) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Hypot(T x, T y, T z) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Fma(T a, T b, T c) noexcept;

} // namespace Raven::math

#include "Raven/Math/MathScalar.inl"
