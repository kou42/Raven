#pragma once

#include "Raven/Math/Lie/RigidTransform.h"

#include <span>

namespace Raven::math
{
// 剛体変換は r + εd、d = (t.x,t.y,t.z,0)·r/2 で表します。単位条件は |r|=1、dot(r,d)=0 です。
// r と d を同時に反転しても同じ剛体変換です。積 a*b は b を先に作用させます。
template<std::floating_point T>
struct DualQuaternion
{
    Quaternion<T> m_Real;
    Quaternion<T> m_Dual{T{}, T{}, T{}, T{}};

    [[nodiscard]] DualQuaternion operator*(const DualQuaternion& other) const;
};

// 実部の長さで両部を割り、双対部の実部方向成分を除きます。
// ゼロ実部、非有限入力、または表現範囲外の結果は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<DualQuaternion<T>> NormalizeDualQuaternion(const DualQuaternion<T>& value);

template<std::floating_point T>
[[nodiscard]] std::optional<DualQuaternion<T>> MakeDualQuaternion(const lie::SE3<T>& transform);

template<std::floating_point T>
[[nodiscard]] std::optional<lie::SE3<T>> ToRigidTransform(const DualQuaternion<T>& value);

template<std::floating_point T>
[[nodiscard]] std::optional<Vector<T, 3>> TransformPoint(
    const DualQuaternion<T>& value, const Vector<T, 3>& point);

// 正の重みを持つ最初の回転へ全ペアの符号を揃えてから、加重和を正規化します。
// 重みは有限・非負で、少なくとも一つは正である必要があります。重みゼロの変換は参照しません。
template<std::floating_point T>
[[nodiscard]] std::optional<DualQuaternion<T>> BlendDualQuaternions(
    std::span<const DualQuaternion<T>> values, std::span<const T> weights);

// a·Exp(t·Log(a⁻¹·b)) を剛体変換として計算します。t は [0,1] です。
template<std::floating_point T>
[[nodiscard]] std::optional<DualQuaternion<T>> ScLERP(
    const DualQuaternion<T>& a, const DualQuaternion<T>& b, T t);
}

#include "Raven/Math/Rotation/DualQuaternion.inl"
