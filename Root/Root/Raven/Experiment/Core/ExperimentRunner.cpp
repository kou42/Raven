#include "Raven/Experiment/Core/ExperimentRunner.h"
#include "Raven/Experiment/Core/SeedSequence.h"

#include <utility>

namespace Raven::experiment
{
ExperimentRunner::ExperimentRunner(std::unique_ptr<Environment> environment, std::uint64_t runSeed, RunBudget budget)
    : m_Environment(std::move(environment)), m_Budget(budget), m_RunSeed(runSeed)
{
}

ExperimentStatus ExperimentRunner::CheckBudget(std::stop_token stop) const
{
    if (stop.stop_requested())
    {
        return ExperimentStatus::Cancelled;
    }
    if (m_Environment == nullptr || m_Budget.m_Timeout < std::chrono::steady_clock::duration::zero())
    {
        return ExperimentStatus::InvalidInput;
    }
    if (m_Steps >= m_Budget.m_MaxSteps || m_Environment->GetWorkingBytes() > m_Budget.m_MaxWorkingBytes
        || (m_Episodes > 0 && m_Budget.m_Timeout.count() > 0
            && std::chrono::steady_clock::now() - m_Start >= m_Budget.m_Timeout))
    {
        return ExperimentStatus::LimitReached;
    }
    return ExperimentStatus::Success;
}

ExperimentReset ExperimentRunner::Reset(std::stop_token stop)
{
    return ResetWithSeed(SeedSequence::Episode(m_RunSeed, m_Episodes), stop);
}

ExperimentReset ExperimentRunner::ResetWithSeed(std::uint64_t seed, std::stop_token stop)
{
    ExperimentReset reset;
    reset.m_Status = CheckBudget(stop);
    if (reset.m_Status != ExperimentStatus::Success)
    {
        return reset;
    }
    if (m_Episodes >= m_Budget.m_MaxEpisodes)
    {
        reset.m_Status = ExperimentStatus::LimitReached;
        return reset;
    }

    const auto start = std::chrono::steady_clock::now();
    reset.m_Status = m_Environment->Reset(seed, reset.m_Initial);
    if (reset.m_Status == ExperimentStatus::Success)
    {
        if (m_Episodes == 0)
        {
            m_Start = start;
        }
        ++m_Episodes;
        reset.m_Seed = seed;
        m_Clock = {};
        m_IsActive = true;
    }
    return reset;
}

EnvironmentStep ExperimentRunner::Step(const Action& requested, std::stop_token stop)
{
    EnvironmentStep step;
    step.m_Result.m_Status = CheckBudget(stop);
    if (step.m_Result.m_Status != ExperimentStatus::Success)
    {
        return step;
    }
    if (m_IsActive == false)
    {
        step.m_Result.m_Status = ExperimentStatus::InvalidInput;
        return step;
    }

    // キャンセルと時間制限はstep境界で判定する。開始したstepは環境とtickを一緒に確定する。
    step = m_Environment->Step(requested);
    if (step.m_Result.m_Status == ExperimentStatus::Success)
    {
        ++m_Steps;
        step.m_Result.m_DecisionTick = ++m_Clock.m_DecisionTick;
        step.m_Result.m_PhysicsTick = ++m_Clock.m_PhysicsTick;
        if (step.m_Result.m_Terminal == false && m_Steps == m_Budget.m_MaxSteps)
        {
            step.m_Result.m_Truncated = true;
        }
        m_IsActive = step.m_Result.m_Terminal == false && step.m_Result.m_Truncated == false;
    }
    return step;
}

ExperimentClock ExperimentRunner::GetClock() const noexcept
{
    return m_Clock;
}
}
