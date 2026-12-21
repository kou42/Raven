#include "Raven/Physics/Numerical/Stochastic/LangevinParticle.h"
#include "Raven/Math/Stochastic/OrnsteinUhlenbeck.h"

namespace Raven::ph::numerical
{
namespace Stochastic = math::stochastic;
namespace
{
bool IsFiniteVector(const math::DenseVector<double, 3>& value)
{
    return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]);
}

bool IsValid(const LangevinParticleConfig& config, const LangevinParticleState& state, double deltaTime)
{
    return std::isfinite(config.m_Mass) && config.m_Mass > 0 &&
        std::isfinite(config.m_RelaxationRate) && config.m_RelaxationRate >= 0 &&
        std::isfinite(config.m_ThermalEnergy) && config.m_ThermalEnergy >= 0 &&
        std::isfinite(deltaTime) && deltaTime >= 0 &&
        IsFiniteVector(state.m_Position) && IsFiniteVector(state.m_Velocity);
}

double Diffusion(const LangevinParticleConfig& config)
{
    if (config.m_RelaxationRate == 0 || config.m_ThermalEnergy == 0)
    {
        return 0;
    }
    return std::sqrt(2.0) * std::sqrt(config.m_RelaxationRate) * std::sqrt(config.m_ThermalEnergy / config.m_Mass);
}

struct LangevinItoModel
{
    double m_Rate = 0;
    double m_Diffusion = 0;

    bool EvaluateDrift(double, const math::DenseVector<double, 6>& state, math::DenseVector<double, 6>& drift) const
    {
        for (std::size_t i = 0; i < 3; ++i)
        {
            drift[i] = state[i + 3];
            drift[i + 3] = -m_Rate * state[i + 3];
        }
        return true;
    }

    bool EvaluateDiffusion(double, const math::DenseVector<double, 6>&, math::DenseMatrixRect<double, 6, 3>& diffusion) const
    {
        for (std::size_t i = 0; i < 3; ++i)
        {
            diffusion[i + 3][i] = m_Diffusion;
        }
        return true;
    }
};
}

Stochastic::StochasticResult<LangevinParticleState> StepLangevinExactVelocityTrapezoid(
    const LangevinParticleConfig& config, const LangevinParticleState& state, double deltaTime,
    const math::DenseVector<double, 3>& standardNormal)
{
    if (IsValid(config, state, deltaTime) == false || IsFiniteVector(standardNormal) == false)
    {
        return {};
    }
    if (deltaTime == 0)
    {
        return {Stochastic::StochasticStatus::Success, state};
    }
    const double sigma = Diffusion(config);
    if (std::isfinite(sigma) == false)
    {
        return {Stochastic::StochasticStatus::NonFiniteResult};
    }
    const auto velocity = Stochastic::StepOrnsteinUhlenbeckExact(
        Stochastic::OrnsteinUhlenbeckConfig<double>{config.m_RelaxationRate, 0, sigma},
        state.m_Velocity, deltaTime, standardNormal);
    if (velocity.m_Status != Stochastic::StochasticStatus::Success)
    {
        return {velocity.m_Status};
    }
    LangevinParticleState next{state.m_Position, velocity.m_Value};
    // 速度は厳密遷移ですが、位置 MSD の誤差は台形積分の離散化として独立に評価します。
    for (std::size_t i = 0; i < 3; ++i)
    {
        const double averageVelocity = .5 * state.m_Velocity[i] + .5 * next.m_Velocity[i];
        next.m_Position[i] += deltaTime * averageVelocity;
    }
    if (IsFiniteVector(next.m_Position) == false)
    {
        return {Stochastic::StochasticStatus::NonFiniteResult};
    }
    return {Stochastic::StochasticStatus::Success, next};
}

Stochastic::StochasticResult<LangevinParticleState> StepLangevinEulerMaruyama(
    const LangevinParticleConfig& config, const LangevinParticleState& state,
    const Stochastic::WienerIncrement<double, 3>& increment)
{
    if (IsValid(config, state, increment.m_DeltaTime) == false || IsFiniteVector(increment.m_DeltaW) == false ||
        (increment.m_DeltaTime == 0 && increment.m_DeltaW != math::DenseVector<double, 3>{}) ||
        config.m_RelaxationRate * increment.m_DeltaTime >= 2)
    {
        return {};
    }
    if (increment.m_DeltaTime == 0)
    {
        return {Stochastic::StochasticStatus::Success, state};
    }
    const double sigma = Diffusion(config);
    if (std::isfinite(sigma) == false)
    {
        return {Stochastic::StochasticStatus::NonFiniteResult};
    }
    const math::DenseVector<double, 6> initial{state.m_Position[0], state.m_Position[1], state.m_Position[2],
        state.m_Velocity[0], state.m_Velocity[1], state.m_Velocity[2]};
    const auto result = Stochastic::EulerMaruyamaStep(LangevinItoModel{config.m_RelaxationRate, sigma}, 0.0, initial, increment);
    if (result.m_Status != Stochastic::StochasticStatus::Success)
    {
        return {result.m_Status};
    }
    const auto& value = result.m_Value.m_State;
    return {Stochastic::StochasticStatus::Success, {{value[0], value[1], value[2]}, {value[3], value[4], value[5]}}};
}
}
