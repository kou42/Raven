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

struct ReplayStep
{
    Observation m_Before;
    Action m_RequestedAction;
    std::uint64_t m_Seed = 0;
    std::uint64_t m_StateSummary = 0;
    bool operator==(const ReplayStep&) const = default;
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
    // actionは適用値。過去の行にはReplay用の初期状態や要求値が含まれない。
    std::optional<ReplayStep> m_Replay;

    bool operator==(const EpisodeRecord&) const = default;
};

struct EpisodeFailure
{
    std::uint64_t m_NextIndex = 0;
    ExperimentStatus m_Status = ExperimentStatus::InvalidInput;
};

using Episode = std::vector<EpisodeRecord>;
}
