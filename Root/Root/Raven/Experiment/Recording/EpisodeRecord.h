#pragma once

#include "Raven/Experiment/Contracts/Action.h"
#include "Raven/Experiment/Contracts/RunManifest.h"
#include "Raven/Experiment/Contracts/StepResult.h"

#include <optional>

namespace Raven::experiment
{
struct BranchParent
{
    ExperimentId m_EpisodeId;
    ExperimentId m_BranchId;
    std::uint64_t m_Index = 0;
    bool operator==(const BranchParent&) const = default;
};

struct EpisodeRecord
{
    ExperimentId m_RunId;
    ExperimentId m_EpisodeId;
    ExperimentId m_BranchId;
    std::optional<BranchParent> m_Parent;
    std::uint64_t m_Index = 0;
    Action m_Action;
    StepResult m_Result;

    bool operator==(const EpisodeRecord&) const = default;
};

using Episode = std::vector<EpisodeRecord>;
}
