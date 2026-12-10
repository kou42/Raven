#pragma once

#include "Raven/Math/MathQuaternion.h"

#include <optional>

namespace Raven::math::lie
{
// 角度はラジアンです。Hat(w)·p は SO(3) では w×p に対応します。
// Vee の入力は Hat と同じ配置の反対称行列を前提とします。
template<std::floating_point T>
[[nodiscard]] constexpr Matrix<T, 2> SO2Hat(T angle);

template<std::floating_point T>
[[nodiscard]] constexpr T SO2Vee(const Matrix<T, 2>& skew);

template<std::floating_point T>
[[nodiscard]] constexpr Matrix<T, 3> SO3Hat(const Vector<T, 3>& angular);

template<std::floating_point T>
[[nodiscard]] constexpr Vector<T, 3> SO3Vee(const Matrix<T, 3>& skew);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 2>> SO2Exp(T angle);

// 主値は (-π, π] です。有限な正規回転行列の近似を許容します。
template<std::floating_point T>
[[nodiscard]] std::optional<T> SO2Log(const Matrix<T, 2>& rotation);

// 回転ベクトルの長さが全回転角です。QuaternionExp の半角に変換します。
template<std::floating_point T>
[[nodiscard]] std::optional<Quaternion<T>> SO3Exp(const Vector<T, 3>& angular);

// 主値のノルムは π 以下です。半回転の符号は QuaternionLog の規約に従います。
// 四元数は方向を正規化して扱い、ゼロまたは非有限の入力は失敗とします。
template<std::floating_point T>
[[nodiscard]] std::optional<Vector<T, 3>> SO3Log(const Quaternion<T>& rotation);
}

#include "Raven/Math/Lie/Rotation.inl"
