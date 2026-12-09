#pragma once

#include <concepts>
#include <limits>
#include <numbers>

namespace Raven::math
{

// 型別の数学定数。既存の float Pi / Epsilon とは別名で提供します。
template <std::floating_point T>
inline constexpr T PiV = std::numbers::pi_v<T>;

template <std::floating_point T>
inline constexpr T TwoPiV = T{2} * PiV<T>;

template <std::floating_point T>
inline constexpr T HalfPiV = PiV<T> / T{2};

template <std::floating_point T>
inline constexpr T QuarterPiV = PiV<T> / T{4};

template <std::floating_point T>
inline constexpr T InvPiV = std::numbers::inv_pi_v<T>;

template <std::floating_point T>
inline constexpr T InvTwoPiV = InvPiV<T> / T{2};

template <std::floating_point T>
inline constexpr T EV = std::numbers::e_v<T>;

template <std::floating_point T>
inline constexpr T Ln2V = std::numbers::ln2_v<T>;

template <std::floating_point T>
inline constexpr T Ln10V = std::numbers::ln10_v<T>;

template <std::floating_point T>
inline constexpr T Sqrt2V = std::numbers::sqrt2_v<T>;

template <std::floating_point T>
inline constexpr T Sqrt3V = std::numbers::sqrt3_v<T>;

template <std::floating_point T>
inline constexpr T InvSqrt2V = Sqrt2V<T> / T{2};

template <std::floating_point T>
inline constexpr T GoldenRatioV = std::numbers::phi_v<T>;

// 丸め済みの Pi を再除算せず、高精度の変換係数から変換します。
template <std::floating_point T>
inline constexpr T DegToRadV = static_cast<T>(0.017453292519943295769236907684886127L);

template <std::floating_point T>
inline constexpr T RadToDegV = static_cast<T>(57.29577951308232087679815481410517L);

// 1 と次の表現可能な値との差。用途別の許容誤差ではありません。
template <std::floating_point T>
inline constexpr T MachineEpsilonV = std::numeric_limits<T>::epsilon();

template <std::floating_point T>
inline constexpr T InfinityV = std::numeric_limits<T>::infinity();

template <std::floating_point T>
inline constexpr T NaNV = std::numeric_limits<T>::quiet_NaN();

} // namespace Raven::math
