#pragma once

#include "Raven/Experiment/Batch/RunMetrics.h"
#include "Raven/Experiment/Core/ExperimentRunner.h"
#include "Raven/Experiment/Environments/OscillatorEnvironment.h"

#include <span>

namespace Raven
{
class JobSystem;

namespace experiment
{
struct ExperimentBatchRun
{
    ExperimentId m_RunId;
    OscillatorConfig m_Config;
    std::vector<Action> m_Actions;
};

struct ExperimentBatchResult
{
    ExperimentStatus m_Status = ExperimentStatus::Success;
    std::vector<RunMetrics> m_Runs;
    std::size_t m_WorkerFailures = 0;
    std::size_t m_WorkerSkips = 0;
};

// JobSystemは任意。入力は処理完了まで借用し、結果は入力と同じ順序で返す。
ExperimentBatchResult RunExperimentBatch(std::span<const ExperimentBatchRun> runs, std::uint64_t seed,
    RunBudget budget = {}, JobSystem* pJobs = nullptr, std::stop_token stop = {});
}
}
