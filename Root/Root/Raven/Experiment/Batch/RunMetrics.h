#pragma once

#include "Raven/Experiment/Contracts/ExperimentId.h"
#include "Raven/Experiment/Contracts/ExperimentStatus.h"

#include <cstdint>

namespace Raven::experiment
{
struct RunMetrics
{
    ExperimentId m_RunId;
    ExperimentStatus m_Status = ExperimentStatus::Cancelled;
    std::uint64_t m_EpisodeSeed = 0;
    std::uint64_t m_DecisionSteps = 0;
    std::uint64_t m_PhysicsSteps = 0;
    double m_TotalReward = 0;
    bool m_Terminal = false;
    bool m_Truncated = false;
    bool operator==(const RunMetrics&) const = default;
};
}
