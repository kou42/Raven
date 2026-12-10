#pragma once

#include "Raven/Math/Lie/RigidTransform.h"

namespace Raven::math::lie
{
// 左: Exp(x+d) ≈ Exp(Jl(x)·d)·Exp(x)。右: Exp(x+d) ≈ Exp(x)·Exp(Jr(x)·d)。
// SE の成分順は並進 v、回転 ω です。非有限入力、表現範囲外、逆行列の特異点は nullopt です。
// SO(2) は可換なので左右、逆 Jacobian、Adjoint はすべて恒等写像です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> SO2Jacobian(T angle);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 3>> SO3LeftJacobian(const Vector<T, 3>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 3>> SO3RightJacobian(const Vector<T, 3>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 3>> SO3LeftJacobianInverse(const Vector<T, 3>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 3>> SO3RightJacobianInverse(const Vector<T, 3>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 3>> SE2LeftJacobian(const Vector<T, 3>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 3>> SE2RightJacobian(const Vector<T, 3>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 3>> SE2LeftJacobianInverse(const Vector<T, 3>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 3>> SE2RightJacobianInverse(const Vector<T, 3>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 6>> SE3LeftJacobian(const Vector<T, 6>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 6>> SE3RightJacobian(const Vector<T, 6>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 6>> SE3LeftJacobianInverse(const Vector<T, 6>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Matrix<T, 6>> SE3RightJacobianInverse(const Vector<T, 6>& tangent);

// Ad は g·Exp(x)·g⁻¹ = Exp(Ad_g·x) を満たします。入力は正規の剛体変換です。
template<std::floating_point T>
[[nodiscard]] constexpr T SO2Adjoint(const Matrix<T, 2>& rotation);

template<std::floating_point T>
[[nodiscard]] Matrix<T, 3> SO3Adjoint(const Quaternion<T>& rotation);

template<std::floating_point T>
[[nodiscard]] Matrix<T, 3> SE2Adjoint(const SE2<T>& transform);

template<std::floating_point T>
[[nodiscard]] Matrix<T, 6> SE3Adjoint(const SE3<T>& transform);
}

#include "Raven/Math/Lie/LieJacobian.inl"
