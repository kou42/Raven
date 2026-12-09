#pragma once

#include "Raven/Math/MathConstants.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace Raven::math
{

// 臨界減衰後の値と速度。
template <std::floating_point T>
struct SmoothDampResult
{
    T m_Value;
    T m_Velocity;
};

// a から b へ線形補間します。t が [0,1] 外なら外挿します。
template <std::floating_point T>
[[nodiscard]] constexpr T Lerp(T a, T b, T t) noexcept;

// t を [0,1] に制限して線形補間します。
template <std::floating_point T>
[[nodiscard]] constexpr T LerpClamped(T a, T b, T t) noexcept;

// value に対応する補間係数を返します。退化区間・非有限入力は NaN です。
template <std::floating_point T>
[[nodiscard]] inline T InverseLerp(T a, T b, T value) noexcept;

// 入力区間から出力区間へ線形写像します。退化入力区間は NaN です。
template <std::floating_point T>
[[nodiscard]] inline T Remap(T value, T inA, T inB, T outA, T outB) noexcept;

// 入力区間の外側を端点に制限して線形写像します。
template <std::floating_point T>
[[nodiscard]] inline T RemapClamped(T value, T inA, T inB, T outA, T outB) noexcept;

// x が最速で変化する順の4頂点を双線形補間します。
template <std::floating_point T>
[[nodiscard]] constexpr T Bilerp(const std::array<T, 4>& values, T x, T y) noexcept;

// x,y,z の順に変化する8頂点を三線形補間します。
template <std::floating_point T>
[[nodiscard]] constexpr T Trilerp(const std::array<T, 8>& values, T x, T y, T z) noexcept;

// [0,1] に制限した t に3次の滑らかな補間曲線を適用します。
template <std::floating_point T>
[[nodiscard]] constexpr T SmoothStep(T t) noexcept;

// [0,1] に制限した t に端点の1階・2階微分がゼロの5次曲線を適用します。
template <std::floating_point T>
[[nodiscard]] constexpr T SmootherStep(T t) noexcept;

// 非負有限の maxDelta 以内で目標へ移動します。不正入力は NaN です。
template <std::floating_point T>
[[nodiscard]] inline T MoveTowards(T current, T target, T maxDelta) noexcept;

// 非負有限の減衰率と時間で value*exp(-rate*deltaTime) を返します。
template <std::floating_point T>
[[nodiscard]] inline T ExpDecay(T value, T rate, T deltaTime) noexcept;

// 一定目標へ指数減衰で接近します。非負有限の rate と deltaTime が必要です。
template <std::floating_point T>
[[nodiscard]] inline T Damp(T current, T target, T rate, T deltaTime) noexcept;

// 正の有限半減期と非負有限時間で値を指数減衰させます。
template <std::floating_point T>
[[nodiscard]] inline T HalfLifeDecay(T value, T halfLife, T deltaTime) noexcept;

// 一定目標への臨界減衰の解析解で位置・速度を更新します。正の smoothTime と非負時間が必要です。速度制限なし。
template <std::floating_point T>
[[nodiscard]] inline SmoothDampResult<T> SmoothDamp(T current, T target, T velocity, T smoothTime, T deltaTime) noexcept;

} // namespace Raven::math

#include "Raven/Math/MathInterpolation.inl"
