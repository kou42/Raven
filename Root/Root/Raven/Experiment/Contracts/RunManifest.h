#pragma once

#include "Raven/Experiment/Contracts/ExperimentId.h"
#include "Raven/Experiment/Contracts/ExperimentSchema.h"

namespace Raven::experiment
{
struct RunManifest
{
    static constexpr std::uint64_t s_MaxEpisodeBytes = 8 * 1024 * 1024;
    static constexpr std::uint64_t s_MaxSteps = 4096;

    ExperimentId m_RunId;
    ExperimentSchema m_Schema;
    std::string m_Environment;
    std::string m_RandomEngine;
    std::uint64_t m_Seed = 0;
    double m_FixedDeltaSeconds = 0;
    std::uint64_t m_MaxSteps = s_MaxSteps;
    std::uint64_t m_MaxEpisodeBytes = s_MaxEpisodeBytes;

    ExperimentStatus Validate() const;
    bool operator==(const RunManifest&) const = default;
};
}
