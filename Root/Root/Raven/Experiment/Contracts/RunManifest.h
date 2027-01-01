#pragma once

#include "Raven/Experiment/Contracts/ExperimentId.h"
#include "Raven/Experiment/Contracts/ExperimentSchema.h"

#include <optional>

namespace Raven::experiment
{
struct ReplayIdentity
{
    std::string m_Implementation;
    std::string m_Asset;
    std::string m_Model;
    std::string m_Execution;
    bool operator==(const ReplayIdentity&) const = default;
};

struct ReplayTolerance
{
    double m_Absolute = 0;
    double m_Relative = 0;
    double m_Scale = 1;
    bool m_Bitwise = true;
    bool operator==(const ReplayTolerance&) const = default;
};

struct ReplayReport
{
    ExperimentId m_SourceRun;
    ExperimentId m_SourceEpisode;
    ExperimentStatus m_Status = ExperimentStatus::Success;
    std::uint64_t m_ComparedSteps = 0;
    std::uint64_t m_FirstMismatchTick = 0;
    std::string m_FirstMismatchField;
    double m_MaxAbsoluteError = 0;
    ReplayTolerance m_Tolerance;
    bool operator==(const ReplayReport&) const = default;
};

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

    std::optional<ReplayIdentity> m_ReplayIdentity;
    std::optional<ReplayReport> m_ReplayReport;

    ExperimentStatus Validate() const;
    bool operator==(const RunManifest&) const = default;
};
}
