#pragma once
#include "Raven/Math/Control/StateSpace.h"
#include "Raven/Math/Lie/Rotation.h"

namespace Raven::math::control
{
template <std::floating_point T>
struct OrientationControllerConfig
{
    T Kp = 0;
    T Kd = 0;
    T MaximumTorque = std::numeric_limits<T>::max();
};

template <std::floating_point T>
struct OrientationControlResult
{
    ControlStatus Status = ControlStatus::InvalidInput;
    Vector<T, 3> ErrorWorld{};
    Vector<T, 3> RawTorqueWorld{};
    Vector<T, 3> AppliedTorqueWorld{};
    bool IsSaturated = false;
};

// 姿勢は Body→World、角速度・出力トルクは World 座標です。
template <std::floating_point T>
[[nodiscard]] OrientationControlResult<T> EvaluateOrientationPD(const OrientationControllerConfig<T>& config,
    Quaternion<T> current, Quaternion<T> target, const Vector<T, 3>& velocity, const Vector<T, 3>& targetVelocity);
}
#include "Raven/Math/Control/OrientationController.inl"
