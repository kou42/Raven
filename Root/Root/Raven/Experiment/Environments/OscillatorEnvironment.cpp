#include "Raven/Experiment/Environments/OscillatorEnvironment.h"

#include "Raven/Math/Numerical/ODE/ExplicitODE.h"
#include "Raven/Math/Random/RandomEngine.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::experiment
{
namespace
{
FeatureSpec AxisFeature(const char* pName, const char* pUnit, double limit)
{
    return {pName, pUnit, "oscillator_axis", 1, DType::Float64, -limit, limit};
}
}

OscillatorEnvironment::OscillatorEnvironment(OscillatorConfig config) : m_Config(config)
{
    constexpr double bound = std::numeric_limits<double>::max();
    m_Schema.m_Features = {AxisFeature("position", "m", bound), AxisFeature("velocity", "m/s", bound),
        AxisFeature("target", "m", bound)};
    m_Schema.m_Actions = {ActionSpec{AxisFeature("force", "N", config.m_MaxForce)}};
}

const ExperimentSchema& OscillatorEnvironment::GetSchema() const noexcept
{
    return m_Schema;
}

double OscillatorEnvironment::GetFixedDeltaSeconds() const noexcept
{
    return m_Config.m_FixedDeltaSeconds;
}

std::size_t OscillatorEnvironment::GetWorkingBytes() const noexcept
{
    // 固定次元のschema、RK4の状態、観測と適用力の一時領域に対する保守的な見積もり。
    return sizeof(OscillatorEnvironment) + 4096;
}

ExperimentStatus OscillatorEnvironment::Reset(std::uint64_t seed, Observation& initial)
{
    const double parameters[] = {m_Config.m_Mass, m_Config.m_Stiffness, m_Config.m_Damping, m_Config.m_Target,
        m_Config.m_InitialPosition, m_Config.m_InitialVelocity, m_Config.m_ResetPositionSpread,
        m_Config.m_FixedDeltaSeconds, m_Config.m_MaxForce, m_Config.m_PositionTolerance,
        m_Config.m_VelocityTolerance};
    for (double value : parameters)
    {
        if (std::isfinite(value) == false)
        {
            return ExperimentStatus::NumericalFailure;
        }
    }
    if (m_Config.m_Mass <= 0 || m_Config.m_Stiffness <= 0 || m_Config.m_Damping < 0
        || m_Config.m_ResetPositionSpread < 0 || m_Config.m_FixedDeltaSeconds <= 0
        || m_Config.m_MaxForce <= 0 || m_Config.m_PositionTolerance < 0 || m_Config.m_VelocityTolerance < 0
        || m_Config.m_Horizon == 0)
    {
        return ExperimentStatus::InvalidInput;
    }

    // 乱数の上位53 bitから[0, 1)を作り、標準ライブラリの分布実装差を避ける。
    math::Xoshiro256StarStar random(seed);
    const double unit = static_cast<double>(random.NextUInt64() >> 11) * 0x1p-53;
    const double position = m_Config.m_InitialPosition + (2 * unit - 1) * m_Config.m_ResetPositionSpread;
    if (std::isfinite(position) == false)
    {
        return ExperimentStatus::NumericalFailure;
    }
    initial = Observation{{position, m_Config.m_InitialVelocity, m_Config.m_Target}, {}};
    m_Position = position;
    m_Velocity = m_Config.m_InitialVelocity;
    m_Steps = 0;
    m_IsActive = true;
    return ExperimentStatus::Success;
}

EnvironmentStep OscillatorEnvironment::Step(const Action& requested)
{
    EnvironmentStep step;
    auto& result = step.m_Result;
    if (m_IsActive == false || requested.m_Values.size() != 1)
    {
        result.m_Status = ExperimentStatus::InvalidInput;
        return step;
    }
    const double force = requested.m_Values.front();
    if (std::isfinite(force) == false)
    {
        result.m_Status = ExperimentStatus::NumericalFailure;
        return step;
    }
    const double applied = std::clamp(force, -m_Config.m_MaxForce, m_Config.m_MaxForce);

    using State = math::DenseVector<double, 2>;
    const auto derivative = [this, applied](double, const State& state)
    {
        const double acceleration = (applied - m_Config.m_Stiffness * (state[0] - m_Config.m_Target)
            - m_Config.m_Damping * state[1]) / m_Config.m_Mass;
        return State{state[1], acceleration};
    };
    // 系が自律的なので時刻の累積は不要。各stepの力は積分区間内で一定。
    const State next = math::RK4Step(derivative, 0.0, State{m_Position, m_Velocity}, m_Config.m_FixedDeltaSeconds);
    const double error = std::abs(next[0] - m_Config.m_Target);
    if (std::isfinite(error) == false || std::isfinite(next[1]) == false)
    {
        result.m_Status = ExperimentStatus::NumericalFailure;
        return step;
    }

    result.m_Observation = {{next[0], next[1], m_Config.m_Target}, {}};
    result.m_Reward = -error;
    result.m_Terminal = error <= m_Config.m_PositionTolerance && std::abs(next[1]) <= m_Config.m_VelocityTolerance;
    result.m_Truncated = result.m_Terminal == false && m_Steps + 1 == m_Config.m_Horizon;
    step.m_RequestedAction = requested;
    step.m_AppliedAction.m_Values = {applied};
    // 観測と作用の構築を済ませてから環境状態を確定する。
    m_Position = next[0];
    m_Velocity = next[1];
    ++m_Steps;
    result.m_DecisionTick = m_Steps;
    result.m_PhysicsTick = m_Steps;
    m_IsActive = result.m_Terminal == false && result.m_Truncated == false;
    return step;
}
}
