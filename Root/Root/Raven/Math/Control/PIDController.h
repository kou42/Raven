#pragma once

#include <concepts>
#include <limits>
#include <optional>

namespace Raven::math::control
{
enum class PIDStatus
{
    Success,
    NoTimeAdvance,
    InvalidConfig,
    InvalidInput,
    InvalidState,
    NonFiniteResult,
    MissingMeasurement
};

template <std::floating_point T>
struct PIDConfig
{
    T Kp = 0;
    T Ki = 0;
    T Kd = 0;
    T OutputMin = -std::numeric_limits<T>::max();
    T OutputMax = std::numeric_limits<T>::max();
};

template <std::floating_point T>
struct PIDState
{
    T IntegralContribution = 0;
    T PreviousMeasurement = 0;
    bool HasPreviousMeasurement = false;
};

template <std::floating_point T>
struct PIDStepResult
{
    PIDStatus Status = PIDStatus::Success;
    T Output = 0;
    T RawOutput = 0;
    T Proportional = 0;
    T Integral = 0;
    T Derivative = 0;
    bool IsSaturated = false;
    bool IsIntegralHeld = false;
};

// 状態は呼出側が所有します。成功時のみ更新し、欠測や演算失敗で履歴を失わないようにします。
template <std::floating_point T>
[[nodiscard]] PIDStepResult<T> StepPID(const PIDConfig<T>& config, PIDState<T>& state,
    T target, std::optional<T> measurement, T deltaTime) noexcept;

template <std::floating_point T>
[[nodiscard]] PIDStepResult<T> StepPID(const PIDConfig<T>& config, PIDState<T>& state,
    T target, T measurement, T deltaTime) noexcept;

template <std::floating_point T>
void ResetPID(PIDState<T>& state) noexcept;
}

#include "Raven/Math/Control/PIDController.inl"
