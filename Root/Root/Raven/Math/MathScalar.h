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
// 値の絶対値を返します。
template <Scalar T>
[[nodiscard]] constexpr auto Abs(T value) noexcept;

// NaN と ±0 は 0。符号ビットの取得には CopySign を使用します。
// 負なら -1、正なら 1、それ以外なら 0 を返します。
template <Scalar T>
[[nodiscard]] constexpr int Sign(T value) noexcept;

// magnitude の絶対値に sign の符号ビットを付与します。
template <std::floating_point T>
[[nodiscard]] constexpr T CopySign(T magnitude, T sign) noexcept;

// 比較演算に従い、同値・unordered の場合は第1引数を返します。
// 2値のうち小さい値を返します。
template <Scalar T>
[[nodiscard]] constexpr T Min(T a, T b) noexcept;

// 2値のうち大きい値を返します。同値・比較不能時は第1引数を返します。
template <Scalar T>
[[nodiscard]] constexpr T Max(T a, T b) noexcept;

// 2値を昇順に並べた最小値と最大値を返します。比較不能時は入力順です。
template <Scalar T>
[[nodiscard]] constexpr MinMaxResult<T> MinMax(T a, T b) noexcept;

// low <= high が前提。NaN の境界は不可。value が NaN ならそのまま返します。
// value を閉区間 [low, high] に制限します。
template <Scalar T>
[[nodiscard]] constexpr T Clamp(T value, T low, T high) noexcept;

// value を閉区間 [0, 1] に制限します。
template <Scalar T>
[[nodiscard]] constexpr T Saturate(T value) noexcept;

// 整数の暗黙の overflow を避けるため、累乗は浮動小数点型に限定します。
// value の2乗を返します。
template <std::floating_point T>
[[nodiscard]] constexpr T Square(T value) noexcept;

// value の3乗を返します。
template <std::floating_point T>
[[nodiscard]] constexpr T Cube(T value) noexcept;

// 以下の初等関数は標準数学関数の定義域・特殊値契約に従います。
// value の非負平方根を返します。負値は定義域外です。
template <std::floating_point T>
[[nodiscard]] inline T Sqrt(T value) noexcept;

// value の平方根の逆数を返します。正の値が通常の定義域です。
template <std::floating_point T>
[[nodiscard]] inline T InvSqrt(T value) noexcept;

// value の実数立方根を返します。負値にも対応します。
template <std::floating_point T>
[[nodiscard]] inline T Cbrt(T value) noexcept;

// base の exponent 乗を返します。負の底と非整数指数などは定義域外です。
template <std::floating_point T>
[[nodiscard]] inline T Pow(T base, T exponent) noexcept;

// ゼロ除算は IEEE 754 環境で符号付き無限大。安全版は Phase 04 で追加します。
// value の逆数 1/value を返します。
template <std::floating_point T>
[[nodiscard]] constexpr T Reciprocal(T value) noexcept;

// 成分のユークリッドノルムを返します。中間の平方による桁あふれ・桁落ちを抑えます。
template <std::floating_point T>
[[nodiscard]] inline T Hypot(T x, T y) noexcept;

// 成分のユークリッドノルムを返します。中間の平方による桁あふれ・桁落ちを抑えます。
template <std::floating_point T>
[[nodiscard]] inline T Hypot(T x, T y, T z) noexcept;

// a*b+c を中間丸めなしの融合積和演算で計算します。
template <std::floating_point T>
[[nodiscard]] inline T Fma(T a, T b, T c) noexcept;

} // namespace Raven::math

#include "Raven/Math/MathScalar.inl"
