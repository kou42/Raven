#pragma once

#include "Raven/Experiment/Contracts/Observation.h"

namespace Raven::experiment
{
struct StepResult
{
    std::uint64_t m_DecisionTick = 0;
    std::uint64_t m_PhysicsTick = 0;
    Observation m_Observation;
    double m_Reward = 0;
    bool m_Terminal = false;
    bool m_Truncated = false;
    ExperimentStatus m_Status = ExperimentStatus::Success;

    ExperimentStatus Validate(const ExperimentSchema& schema) const;
    bool operator==(const StepResult&) const = default;
};
}
