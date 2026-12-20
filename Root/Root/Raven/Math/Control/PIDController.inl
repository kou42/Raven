#pragma once

#include <algorithm>
#include <cmath>

namespace Raven::math::control
{
template <std::floating_point T>
PIDStepResult<T> StepPID(const PIDConfig<T>& config, PIDState<T>& state,
    T target, std::optional<T> measurement, T deltaTime) noexcept
{
    if (std::isfinite(config.Kp) == false || std::isfinite(config.Ki) == false ||
        std::isfinite(config.Kd) == false || std::isfinite(config.OutputMin) == false ||
        std::isfinite(config.OutputMax) == false || config.Kp < 0 || config.Ki < 0 ||
        config.Kd < 0 || config.OutputMin > 0 || config.OutputMax < 0)
    {
        return {PIDStatus::InvalidConfig};
    }
    if (std::isfinite(state.IntegralContribution) == false ||
        (state.HasPreviousMeasurement == true && std::isfinite(state.PreviousMeasurement) == false))
    {
        return {PIDStatus::InvalidState};
    }
    if (std::isfinite(target) == false || std::isfinite(deltaTime) == false || deltaTime < 0)
    {
        return {PIDStatus::InvalidInput};
    }
    if (measurement.has_value() == false)
    {
        return {PIDStatus::MissingMeasurement};
    }
    if (std::isfinite(*measurement) == false)
    {
        return {PIDStatus::InvalidInput};
    }
    if (deltaTime == 0)
    {
        return {PIDStatus::NoTimeAdvance};
    }

    // ゼロゲインの項は計算を省略し、不要な差分や乗算による overflow を避けます。
    T error = 0;
    if (config.Kp != 0 || config.Ki != 0)
    {
        error = target - *measurement;
    }
    const T proportional = config.Kp == 0 ? T{0} : config.Kp * error;
    T derivative = 0;
    if (config.Kd != 0 && state.HasPreviousMeasurement == true)
    {
        // 目標値の変更による derivative kick を避けるため観測値の差分を使います。
        derivative = -config.Kd * (*measurement - state.PreviousMeasurement) / deltaTime;
    }
    const T integralRate = config.Ki == 0 ? T{0} : config.Ki * error;
    T integral = config.Ki == 0 ? T{0} : state.IntegralContribution + deltaTime * integralRate;
    const T trial = proportional + integral + derivative;
    if (std::isfinite(error) == false || std::isfinite(proportional) == false ||
        std::isfinite(derivative) == false || std::isfinite(integralRate) == false ||
        std::isfinite(integral) == false || std::isfinite(trial) == false)
    {
        return {PIDStatus::NonFiniteResult};
    }

    // 飽和を悪化させる積分だけを棄却し、逆向きの積分で飽和から回復できるようにします。
    const bool isIntegralHeld = (trial > config.OutputMax && integralRate > 0) ||
        (trial < config.OutputMin && integralRate < 0);
    if (isIntegralHeld == true)
    {
        integral = state.IntegralContribution;
    }
    const T raw = proportional + integral + derivative;
    if (std::isfinite(raw) == false)
    {
        return {PIDStatus::NonFiniteResult};
    }
    const T output = std::clamp(raw, config.OutputMin, config.OutputMax);
    state = {integral, *measurement, true};
    return {PIDStatus::Success, output, raw, proportional, integral, derivative, raw != output, isIntegralHeld};
}

template <std::floating_point T>
PIDStepResult<T> StepPID(const PIDConfig<T>& config, PIDState<T>& state,
    T target, T measurement, T deltaTime) noexcept
{
    return StepPID(config, state, target, std::optional<T>{measurement}, deltaTime);
}

template <std::floating_point T>
void ResetPID(PIDState<T>& state) noexcept
{
    state = {};
}
}
