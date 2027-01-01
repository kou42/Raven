#pragma once

#include "Raven/Experiment/Core/Environment.h"

namespace Raven::experiment
{
struct OscillatorConfig
{
    double m_Mass = 1;
    double m_Stiffness = 4;
    double m_Damping = 2;
    double m_Target = 0;
    double m_InitialPosition = 1;
    double m_InitialVelocity = 0;
    double m_ResetPositionSpread = 0.1;
    double m_FixedDeltaSeconds = 0.01;
    double m_MaxForce = 10;
    double m_PositionTolerance = 0.001;
    double m_VelocityTolerance = 0.001;
    std::uint64_t m_Horizon = 1000;
};

class OscillatorEnvironment final : public Environment
{
public:
    explicit OscillatorEnvironment(OscillatorConfig config = {});
    const ExperimentSchema& GetSchema() const noexcept override;
    double GetFixedDeltaSeconds() const noexcept override;
    std::size_t GetWorkingBytes() const noexcept override;
    ExperimentStatus Reset(std::uint64_t seed, Observation& initial) override;
    EnvironmentStep Step(const Action& requested) override;

private:
    OscillatorConfig m_Config;
    ExperimentSchema m_Schema;
    double m_Position = 0;
    double m_Velocity = 0;
    std::uint64_t m_Steps = 0;
    bool m_IsActive = false;
};
}
