#pragma once

#include "Raven/Math/Lie/Rotation.h"

namespace Raven::math::lie
{
// 接ベクトルは並進 v が先、回転 ω が後です。作用は列ベクトルに対する R·p+t です。
// 合成 a*b は b を先に作用させます。公開成分に設定する回転は正規回転を前提とします。
template<std::floating_point T>
struct SE2
{
    Matrix<T, 2> m_Rotation = Matrix<T, 2>::Identity();
    Vector<T, 2> m_Translation;

    [[nodiscard]] Vector<T, 2> TransformPoint(const Vector<T, 2>& point) const;
    [[nodiscard]] SE2 operator*(const SE2& other) const;
    [[nodiscard]] SE2 Inverse() const;
    [[nodiscard]] Matrix<T, 3> ToMatrix() const;
};

template<std::floating_point T>
struct SE3
{
    Quaternion<T> m_Rotation;
    Vector<T, 3> m_Translation;

    [[nodiscard]] Vector<T, 3> TransformPoint(const Vector<T, 3>& point) const;
    [[nodiscard]] SE3 operator*(const SE3& other) const;
    [[nodiscard]] SE3 Inverse() const;
    [[nodiscard]] Matrix<T, 4> ToMatrix() const;
};

template<std::floating_point T>
[[nodiscard]] constexpr Matrix<T, 3> SE2Hat(const Vector<T, 3>& tangent);

template<std::floating_point T>
[[nodiscard]] constexpr Vector<T, 3> SE2Vee(const Matrix<T, 3>& algebra);

template<std::floating_point T>
[[nodiscard]] constexpr Matrix<T, 4> SE3Hat(const Vector<T, 6>& tangent);

template<std::floating_point T>
[[nodiscard]] constexpr Vector<T, 6> SE3Vee(const Matrix<T, 4>& algebra);

// Log は回転の主値を使います。非有限入力、不正な回転、または表現範囲外の結果は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<SE2<T>> SE2Exp(const Vector<T, 3>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Vector<T, 3>> SE2Log(const SE2<T>& transform);

template<std::floating_point T>
[[nodiscard]] std::optional<SE3<T>> SE3Exp(const Vector<T, 6>& tangent);

template<std::floating_point T>
[[nodiscard]] std::optional<Vector<T, 6>> SE3Log(const SE3<T>& transform);
}

#include "Raven/Math/Lie/RigidTransform.inl"
