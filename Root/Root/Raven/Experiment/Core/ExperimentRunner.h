#pragma once

#include "Raven/Experiment/Core/Environment.h"
#include "Raven/Experiment/Core/ExperimentClock.h"
#include "Raven/Experiment/Core/RunBudget.h"

#include <memory>
#include <stop_token>

namespace Raven::experiment
{
struct ExperimentReset
{
    ExperimentStatus m_Status = ExperimentStatus::Success;
    Observation m_Initial;
    std::uint64_t m_Seed = 0;
};

class ExperimentRunner
{
public:
    ExperimentRunner(std::unique_ptr<Environment> environment, std::uint64_t runSeed, RunBudget budget = {});
    ExperimentReset Reset(std::stop_token stop = {});
    ExperimentReset ResetWithSeed(std::uint64_t seed, std::stop_token stop = {});
    EnvironmentStep Step(const Action& requested, std::stop_token stop = {});
    ExperimentClock GetClock() const noexcept;

private:
    ExperimentStatus CheckBudget(std::stop_token stop) const;

    std::unique_ptr<Environment> m_Environment;
    RunBudget m_Budget;
    std::uint64_t m_RunSeed;
    std::uint64_t m_Episodes = 0;
    std::uint64_t m_Steps = 0;
    ExperimentClock m_Clock;
    std::chrono::steady_clock::time_point m_Start;
    bool m_IsActive = false;
};
}
