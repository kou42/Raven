#pragma once

#include "Raven/Math/MathMatrix.h"

namespace Raven::math
{
template<std::floating_point T>
struct Quaternion
{
    T x = T{0.0};
    T y = T{0.0};
    T z = T{0.0};
    T w = T{1.0};

    constexpr Quaternion() = default;
    constexpr Quaternion(T xValue, T yValue, T zValue, T wValue);

    static constexpr Quaternion Identity();

    static Quaternion FromAxisAngle(const Vector<T, 3>& axis, T rad);

    static Quaternion FromEulerXYZ(T pitchX, T yawY, T rollZ);

    // FromEulerXYZ()と同じ回転順序(qz * qy * qx)に対応するEuler角へ戻します。
    // SceneのTransformComponentが現在Euler角を保持しているため、Animation側でQuaternionを
    // 正規表現として使いつつ、Scene境界で互換形式へ変換するために利用します。
    Vector<T, 3> ToEulerXYZ() const;

    constexpr Quaternion operator*(const Quaternion& q) const;

    constexpr Quaternion operator*(T s) const;

    constexpr Quaternion operator+(const Quaternion& q) const;

    T LengthSq() const;

    T Length() const;

    Quaternion Normalized(T eps = static_cast<T>(Epsilon)) const;

    void Normalize(T eps = static_cast<T>(Epsilon));

    constexpr Quaternion Conjugate() const;

    Quaternion Inversed(T eps = static_cast<T>(Epsilon)) const;

    Vector<T, 3> Rotate(const Vector<T, 3>& v) const;

    Matrix<T, 3> ToMat3() const;

    Matrix<T, 4> ToMat4() const;

    static T Dot(const Quaternion& a, const Quaternion& b);

    static Quaternion Lerp(const Quaternion& a, const Quaternion& b, T t);

    static Quaternion Slerp(Quaternion a, Quaternion b, T t);
};

using Quat = Quaternion<float>;
using DQuat = Quaternion<double>;
}

#include "Raven/Math/MathQuaternion.inl"
