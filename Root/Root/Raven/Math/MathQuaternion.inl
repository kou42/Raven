#pragma once

#include <algorithm>

namespace Raven::math
{
template<std::floating_point T>
constexpr Quaternion<T>::Quaternion(T xValue, T yValue, T zValue, T wValue)
    : x(xValue), y(yValue), z(zValue), w(wValue)
{
}

template<std::floating_point T>
constexpr Quaternion<T> Quaternion<T>::Identity()
{
    return { 0, 0, 0, 1 };
}

template<std::floating_point T>
constexpr Quaternion<T> Quaternion<T>::operator*(const Quaternion& q) const
{
    return {
        w * q.x + x * q.w + y * q.z - z * q.y,
        w * q.y - x * q.z + y * q.w + z * q.x,
        w * q.z + x * q.y - y * q.x + z * q.w,
        w * q.w - x * q.x - y * q.y - z * q.z
    };
}

template<std::floating_point T>
constexpr Quaternion<T> Quaternion<T>::operator*(T s) const
{
    return { x * s, y * s, z * s, w * s };
}

template<std::floating_point T>
constexpr Quaternion<T> Quaternion<T>::operator+(const Quaternion& q) const
{
    return { x + q.x, y + q.y, z + q.z, w + q.w };
}

template<std::floating_point T>
constexpr Quaternion<T> Quaternion<T>::Conjugate() const
{
    return { -x, -y, -z, w };
}

template<std::floating_point T>
Quaternion<T> Quaternion<T>::FromAxisAngle(const Vector<T, 3>& axis, T rad)
{
    Vector<T, 3> n = axis.Normalized();
    T half = rad * T{0.5};
    T s = std::sin(half);
    T c = std::cos(half);
    return { n.x * s, n.y * s, n.z * s, c };
}

template<std::floating_point T>
Quaternion<T> Quaternion<T>::FromEulerXYZ(T pitchX, T yawY, T rollZ)
{
    Quaternion qx = FromAxisAngle({ 1, 0, 0 }, pitchX);
    Quaternion qy = FromAxisAngle({ 0, 1, 0 }, yawY);
    Quaternion qz = FromAxisAngle({ 0, 0, 1 }, rollZ);
    return qz * qy * qx;
}

template<std::floating_point T>
Vector<T, 3> Quaternion<T>::ToEulerXYZ() const
{
    // ========================================================================
    // Quaternion -> Euler XYZ
    // ========================================================================
    // FromEulerXYZ()では q = qz * qy * qx としているため、対応する
    // R = Rz * Ry * Rx の行列成分からX/Y/Z角を復元します。
    //
    // Quaternionはqと-qが同じ姿勢を表すため、まずNormalizeして数値誤差を抑えます。
    const Quaternion q = Normalized();

    const T sinX = T{2.0} * (q.w * q.x + q.y * q.z);
    const T cosX = T{1.0} - T{2.0} * (q.x * q.x + q.y * q.y);
    const T pitchX = std::atan2(sinX, cosX);

    // asin入力は浮動小数誤差で[-1, 1]を僅かに外れることがあるためClampします。
    const T sinY = std::clamp(
        T{2.0} * (q.w * q.y - q.z * q.x),
        T{-1.0},
        T{1.0});
    const T yawY = std::asin(sinY);

    const T sinZ = T{2.0} * (q.w * q.z + q.x * q.y);
    const T cosZ = T{1.0} - T{2.0} * (q.y * q.y + q.z * q.z);
    const T rollZ = std::atan2(sinZ, cosZ);

    return { pitchX, yawY, rollZ };
}

template<std::floating_point T>
T Quaternion<T>::LengthSq() const
{
    return x * x + y * y + z * z + w * w;
}

template<std::floating_point T>
T Quaternion<T>::Length() const
{
    return std::sqrt(LengthSq());
}

template<std::floating_point T>
Quaternion<T> Quaternion<T>::Normalized(T eps) const
{
    T len = Length();
    if (len <= eps)
    {
        return Identity();
    }
    return { x / len, y / len, z / len, w / len };
}

template<std::floating_point T>
void Quaternion<T>::Normalize(T eps)
{
    *this = Normalized(eps);
}

template<std::floating_point T>
Quaternion<T> Quaternion<T>::Inversed(T eps) const
{
    T ls = LengthSq();
    assert(ls > eps);
    (void)eps;
    return Conjugate() * (T{1.0} / ls);
}

template<std::floating_point T>
Vector<T, 3> Quaternion<T>::Rotate(const Vector<T, 3>& v) const
{
    Quaternion p{ v.x, v.y, v.z, T{0.0} };
    Quaternion r = (*this) * p * this->Inversed();
    return { r.x, r.y, r.z };
}

template<std::floating_point T>
Matrix<T, 3> Quaternion<T>::ToMat3() const
{
    Quaternion q = Normalized();

    T xx = q.x * q.x;
    T yy = q.y * q.y;
    T zz = q.z * q.z;
    T xy = q.x * q.y;
    T xz = q.x * q.z;
    T yz = q.y * q.z;
    T wx = q.w * q.x;
    T wy = q.w * q.y;
    T wz = q.w * q.z;

    return {
        T{1.0} - T{2.0} * (yy + zz), T{2.0} * (xy - wz),        T{2.0} * (xz + wy),
        T{2.0} * (xy + wz),        T{1.0} - T{2.0} * (xx + zz), T{2.0} * (yz - wx),
        T{2.0} * (xz - wy),        T{2.0} * (yz + wx),        T{1.0} - T{2.0} * (xx + yy)
    };
}

template<std::floating_point T>
Matrix<T, 4> Quaternion<T>::ToMat4() const
{
    Matrix<T, 3> r = ToMat3();
    return {
        r[0][0], r[0][1], r[0][2], 0,
        r[1][0], r[1][1], r[1][2], 0,
        r[2][0], r[2][1], r[2][2], 0,
        0,       0,       0,       1
    };
}

template<std::floating_point T>
T Quaternion<T>::Dot(const Quaternion& a, const Quaternion& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

template<std::floating_point T>
Quaternion<T> Quaternion<T>::Lerp(const Quaternion& a, const Quaternion& b, T t)
{
    return (a * (T{1.0} - t) + b * t).Normalized();
}

template<std::floating_point T>
Quaternion<T> Quaternion<T>::Slerp(Quaternion a, Quaternion b, T t)
{
    T cosTheta = Dot(a, b);

    if (cosTheta < T{0.0})
    {
        b = b * T{-1.0};
        cosTheta = -cosTheta;
    }

    if (cosTheta > T{0.9995})
    {
        return Lerp(a, b, t);
    }

    T theta = std::acos(cosTheta);
    T sinTheta = std::sin(theta);

    T wa = std::sin((T{1.0} - t) * theta) / sinTheta;
    T wb = std::sin(t * theta) / sinTheta;

    return (a * wa + b * wb).Normalized();
}
}
