#pragma once

#include "Raven/Math/MathQuaternion.h"

#include <optional>

namespace Raven::math
{
template<std::floating_point T>
struct SwingTwistResult
{
    Quaternion<T> m_Swing;
    Quaternion<T> m_Twist;
    T m_TwistAngle;
    bool m_IsTwistUnique;
};

// 純虚四元数の指数です。ベクトルの長さは回転角の半分（ラジアン）です。
template<std::floating_point T>
[[nodiscard]] std::optional<Quaternion<T>> QuaternionExp(const Vector<T, 3>& tangent);

// 回転四元数を正規化し、短い弧の純虚対数（半角ベクトル）を返します。
// 180 度では x、y、z の最初の非ゼロ成分が正になる代表を選びます。ゼロ・非有限入力は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<Vector<T, 3>> QuaternionLog(const Quaternion<T>& rotation);

// 等間隔のキー previous/current/next から current の SQUAD 制御四元数を求めます。
template<std::floating_point T>
[[nodiscard]] std::optional<Quaternion<T>> SquadControl(
    const Quaternion<T>& previous, const Quaternion<T>& current, const Quaternion<T>& next);

// 開始・終了キーとそれぞれの制御四元数を短い弧で補間します。t は [0,1] です。
// 不正な四元数または定義域外の時刻は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<Quaternion<T>> Squad(
    const Quaternion<T>& start, const Quaternion<T>& end, const Quaternion<T>& startControl,
    const Quaternion<T>& endControl, T t);

// q = swing·twist。twist は指定軸まわりの回転で、符号付き角は [-π,π] です。
// twist が数値的に非一意（直交軸まわりの半回転）なら単位 twist を返します。
// ゼロ・非有限の軸や四元数は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<SwingTwistResult<T>> DecomposeSwingTwist(
    const Quaternion<T>& rotation, const Vector<T, 3>& twistAxis);
}

#include "Raven/Math/Rotation/QuaternionOperations.inl"
