#pragma once

#include <concepts>
#include <limits>
#include <numbers>

namespace Raven::math
{

// 型別の数学定数。既存の float Pi / Epsilon とは別名で提供します。
// 円周率 π を表します。
template <std::floating_point T>
inline constexpr T PiV = std::numbers::pi_v<T>;

// 一周分の角度 2π（ラジアン）を表します。
template <std::floating_point T>
inline constexpr T TwoPiV = T{2} * PiV<T>;

// 直角 π/2（ラジアン）を表します。
template <std::floating_point T>
inline constexpr T HalfPiV = PiV<T> / T{2};

// 45度に相当する π/4 を表します。
template <std::floating_point T>
inline constexpr T QuarterPiV = PiV<T> / T{4};

// 円周率の逆数 1/π を表します。
template <std::floating_point T>
inline constexpr T InvPiV = std::numbers::inv_pi_v<T>;

// 一周分の角度の逆数 1/(2π) を表します。
template <std::floating_point T>
inline constexpr T InvTwoPiV = InvPiV<T> / T{2};

// 自然対数の底 e を表します。
template <std::floating_point T>
inline constexpr T EV = std::numbers::e_v<T>;

// 2 の自然対数を表します。
template <std::floating_point T>
inline constexpr T Ln2V = std::numbers::ln2_v<T>;

// 10 の自然対数を表します。
template <std::floating_point T>
inline constexpr T Ln10V = std::numbers::ln10_v<T>;

// 2 の正の平方根を表します。
template <std::floating_point T>
inline constexpr T Sqrt2V = std::numbers::sqrt2_v<T>;

// 3 の正の平方根を表します。
template <std::floating_point T>
inline constexpr T Sqrt3V = std::numbers::sqrt3_v<T>;

// 2 の平方根の逆数を表します。
template <std::floating_point T>
inline constexpr T InvSqrt2V = Sqrt2V<T> / T{2};

// 黄金比 (1+√5)/2 を表します。
template <std::floating_point T>
inline constexpr T GoldenRatioV = std::numbers::phi_v<T>;

// 丸め済みの Pi を再除算せず、高精度の変換係数から変換します。
// 度数に乗算してラジアンへ変換する係数 π/180 です。
template <std::floating_point T>
inline constexpr T DegToRadV = static_cast<T>(0.017453292519943295769236907684886127L);

// ラジアンに乗算して度数へ変換する係数 180/π です。
template <std::floating_point T>
inline constexpr T RadToDegV = static_cast<T>(57.29577951308232087679815481410517L);

// 1 と次の表現可能な値との差。用途別の許容誤差ではありません。
// 型 T のマシンイプシロンを表します。
template <std::floating_point T>
inline constexpr T MachineEpsilonV = std::numeric_limits<T>::epsilon();

// 型 T の正の無限大を表します。
template <std::floating_point T>
inline constexpr T InfinityV = std::numeric_limits<T>::infinity();

// 型 T の quiet NaN を表します。
template <std::floating_point T>
inline constexpr T NaNV = std::numeric_limits<T>::quiet_NaN();

} // namespace Raven::math
