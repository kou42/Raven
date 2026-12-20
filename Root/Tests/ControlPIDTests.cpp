#include "Raven/Math/Control/PIDController.h"
#include "Raven/Math/MathInterpolation.h"

#include <cmath>
#include <iostream>
#include <limits>

using namespace Raven::math::control;

namespace
{
int g_Failures = 0;

void Check(bool condition, const char* pMessage)
{
    if (condition == false)
    {
        ++g_Failures;
        std::cerr << pMessage << '\n';
    }
}

template <typename T>
bool Near(T a, T b)
{
    const T absolute = std::same_as<T, float> ? T(2e-6) : T(1e-10);
    const T relative = std::same_as<T, float> ? T(2e-5) : T(1e-9);
    return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= absolute + relative * std::max(std::abs(a), std::abs(b));
}

template <typename T>
void CheckPID()
{
    PIDState<T> state{};
    PIDConfig<T> proportionalConfig{2, 0, 0};
    Check(Near(StepPID(proportionalConfig, state, T(3), T(1), T(.1)).Output, T(4)), "P recurrence");
    ResetPID(state);
    PIDConfig<T> integralConfig{2, 3, 0};
    Check(Near(StepPID(integralConfig, state, T(3), T(1), T(.1)).Output, T(4.6)), "PI first sample");
    Check(Near(StepPID(integralConfig, state, T(3), T(1), T(.1)).Output, T(5.2)), "PI second sample");
    ResetPID(state);
    PIDConfig<T> config{T(2), T(3), T(.5)};
    const auto first = StepPID(config, state, T(3), T(1), T(.1));
    const auto second = StepPID(config, state, T(3), T(1.2), T(.1));
    Check(first.Status == PIDStatus::Success && Near(first.Output, T(4.6)), "PID first sample");
    Check(Near(second.Output, T(3.74)) && Near(second.Integral, T(1.14)) && Near(second.Derivative, T(-1)), "PID recurrence");
    ResetPID(state);
    config = {2, 0, T(.5)};
    Check(Near(StepPID(config, state, T(3), T(1), T(.1)).Output, T(4)), "PD initial sample");
    Check(Near(StepPID(config, state, T(3), T(1.2), T(.1)).Output, T(2.6)), "PD recurrence");
    Check(StepPID(config, state, T(10), T(1.2), T(.1)).Derivative == 0, "setpoint jump");
    const auto copied = state;
    auto independent = copied;
    auto independentCopy = copied;
    const auto copyA = StepPID(config, independent, T(3), T(1), T(.1));
    const auto copyB = StepPID(config, independentCopy, T(3), T(1), T(.1));
    Check(copyA.Output == copyB.Output && independent.PreviousMeasurement == independentCopy.PreviousMeasurement, "independent state copy");
    for (int i = 0; i < 3; ++i)
    {
        const auto missing = StepPID(config, state, T(3), std::optional<T>{}, T(.1));
        Check(missing.Status == PIDStatus::MissingMeasurement && missing.Output == 0 && state.IntegralContribution == copied.IntegralContribution && state.PreviousMeasurement == copied.PreviousMeasurement, "missing measurement");
    }
    const auto zero = StepPID(config, state, T(3), T(1.2), T(0));
    Check(zero.Status == PIDStatus::NoTimeAdvance && state.IntegralContribution == copied.IntegralContribution, "zero time");
    const auto invalid = StepPID(config, state, std::numeric_limits<T>::infinity(), T(0), T(.1));
    Check(invalid.Status == PIDStatus::InvalidInput && state.IntegralContribution == copied.IntegralContribution, "invalid input");
    auto invalidConfig = config;
    invalidConfig.Kp = -1;
    Check(StepPID(invalidConfig, state, T(3), T(1), T(.1)).Status == PIDStatus::InvalidConfig, "invalid gain");
    Check(StepPID(config, state, T(3), T(1), T(-.1)).Status == PIDStatus::InvalidInput, "negative time");
    auto invalidState = state;
    invalidState.IntegralContribution = std::numeric_limits<T>::quiet_NaN();
    Check(StepPID(config, invalidState, T(3), T(1), T(.1)).Status == PIDStatus::InvalidState, "invalid state");
    const auto overflow = StepPID(config, state, std::numeric_limits<T>::max(), -std::numeric_limits<T>::max(), T(.1));
    Check(overflow.Status == PIDStatus::NonFiniteResult && state.IntegralContribution == copied.IntegralContribution, "overflow");
    ResetPID(state);
    Check(state.HasPreviousMeasurement == false && state.IntegralContribution == 0, "reset");
    Check(StepPID(config, state, T(3), T(2), T(.1)).Derivative == 0, "derivative after missing measurement reset");
    config = {T(4), T(2), T(0), T(-2), T(2)};
    for (T sign : {T(1), T(-1)})
    {
        ResetPID(state);
        for (int i = 0; i < 100; ++i)
        {
            const auto result = StepPID(config, state, sign * T(10), T(0), T(.1));
            Check(result.Output == sign * T(2) && result.IsSaturated && result.IsIntegralHeld && state.IntegralContribution == 0, "anti-windup");
        }
    }
    config = {0, 1, 0, -2, 2};
    state = {T(3), T(0), false};
    const auto held = StepPID(config, state, T(1), T(0), T(.1));
    Check(held.IsIntegralHeld && held.Integral == T(3), "same-direction saturation");
    const auto recovery = StepPID(config, state, T(-1), T(0), T(.1));
    Check(Near(recovery.Integral, T(2.9)) && recovery.IsIntegralHeld == false && recovery.Output == 2, "saturation recovery");
    config = {4, 2, 0, -2, 2};
    state = {T(1), T(0), false};
    const auto released = StepPID(config, state, T(-.1), T(0), T(.1));
    Check(Near(released.Integral, T(.98)) && Near(released.Output, T(.58)) && released.IsSaturated == false, "released saturation");
    T previousError = std::numeric_limits<T>::max();
    for (int hz : {30, 60, 120})
    {
        config = {4, 0, 0, -100, 100};
        ResetPID(state);
        const T h = T(1) / T(hz);
        T velocity = 0;
        for (int i = 0; i < hz * 2; ++i)
        {
            const auto result = StepPID(config, state, T(1), velocity, h);
            velocity += h * result.Output;
            Check(Near(velocity, T(1) - std::pow(T(1) - T(4) * h, T(i + 1))), "P analytic recurrence");
            if (i + 1 == hz / 2)
            {
                const T continuousError = std::abs(velocity - (T(1) - std::exp(T(-2))));
                Check(continuousError <= T(.025) && continuousError < previousError, "continuous reference convergence");
                previousError = continuousError;
            }
        }
        Check(std::abs(velocity - T(1)) <= T(4e-4), "P convergence");
    }
    config = {4, 4, 0, -100, 100};
    ResetPID(state);
    T velocity = 0;
    T output = 0;
    const T h = T(1) / T(60);
    for (int i = 0; i < 600; ++i)
    {
        output = StepPID(config, state, T(1), velocity, h).Output;
        velocity += h * (output - T(.5));
    }
    Check(std::abs(velocity - T(1)) <= T(1e-5) && std::abs(output - T(.5)) <= T(1e-5), "PI disturbance convergence");
    for (T integralGain : {T(0), T(2)})
    {
        config = {4, integralGain, T(.05), -100, 100};
        ResetPID(state);
        velocity = 0;
        T referenceVelocity = 0;
        T previous = 0;
        T integral = 0;
        for (int i = 0; i < 300; ++i)
        {
            integral += h * integralGain * (T(1) - referenceVelocity);
            const T derivative = i == 0 ? T(0) : -T(.05) * (referenceVelocity - previous) / h;
            const T referenceOutput = T(4) * (T(1) - referenceVelocity) + integral + derivative;
            previous = referenceVelocity;
            referenceVelocity += h * referenceOutput;
            const auto result = StepPID(config, state, T(1), velocity, h);
            velocity += h * result.Output;
            Check(Near(velocity, referenceVelocity) && std::abs(velocity) <= T(1.5), "PD/PID independent recurrence");
        }
        Check(std::abs(velocity - T(1)) <= T(.05), "PD/PID convergence");
    }
    config = {4, 0, 0, -100, 100};
    ResetPID(state);
    velocity = 0;
    T error = 1;
    for (int i = 0; i < 80; ++i)
    {
        const T dt = T(1) / T(i % 2 == 0 ? 30 : 120);
        velocity += dt * StepPID(config, state, T(1), velocity, dt).Output;
        error *= T(1) - T(4) * dt;
        Check(Near(velocity, T(1) - error), "variable timestep");
    }
    ResetPID(state);
    Check(StepPID(config, state, T(1), T(0), T(.5)).Output == T(4), "large timestep sign reversal");
}
}

int main()
{
    CheckPID<float>();
    CheckPID<double>();
    std::cout << "Control PID failures=" << g_Failures << '\n';
    return g_Failures == 0 ? 0 : 1;
}
