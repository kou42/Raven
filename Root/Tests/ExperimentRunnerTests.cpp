// CPU-only。リポジトリ直下からC++20でこのファイルと次の4翻訳単位を直接リンクする。
// Include: Root/Root。Sources: Experiment/{Contracts/ExperimentSchema,Core/ExperimentRunner,
// Core/SeedSequence,Environments/OscillatorEnvironment}.cpp（Root/Root/Raven下）。
#include "Raven/Experiment/Core/ExperimentRunner.h"
#include "Raven/Experiment/Core/SeedSequence.h"
#include "Raven/Experiment/Environments/OscillatorEnvironment.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

namespace
{
namespace Experiment = Raven::experiment;
using ExperimentStatus = Experiment::ExperimentStatus;

int g_Checks = 0;

void Check(bool passed, std::source_location location = std::source_location::current())
{
    ++g_Checks;
    if (passed == false)
    {
        throw std::runtime_error("ExperimentRunnerTests.cpp:" + std::to_string(location.line()));
    }
}

void CheckAnalyticSolution()
{
    Experiment::OscillatorConfig config;
    config.m_ResetPositionSpread = 0;
    config.m_Horizon = 100;
    Experiment::ExperimentRunner runner(std::make_unique<Experiment::OscillatorEnvironment>(config), 42);
    const auto initial = runner.Reset();
    Check(initial.m_Status == ExperimentStatus::Success);
    Check(initial.m_Initial.m_Values == std::vector<double>({1, 0, 0}));
    const double omega = std::sqrt(3.0);
    double maxPositionError = 0;
    double maxVelocityError = 0;
    for (std::uint64_t tick = 1; tick <= config.m_Horizon; ++tick)
    {
        const auto step = runner.Step({{0}});
        const auto& result = step.m_Result;
        Check(result.m_Status == ExperimentStatus::Success);
        Check(result.m_DecisionTick == tick && result.m_PhysicsTick == tick);
        Check(result.m_Terminal == false && result.m_Truncated == (tick == config.m_Horizon));

        // m=1,k=4,c=2,x(0)=1,v(0)=0,F=0 の解析解。
        const double time = static_cast<double>(tick) * config.m_FixedDeltaSeconds;
        const double decay = std::exp(-time);
        const double sine = std::sin(omega * time);
        const double position = decay * (std::cos(omega * time) + sine / omega);
        const double velocity = -4 * decay * sine / omega;
        maxPositionError = std::max(maxPositionError, std::abs(result.m_Observation.m_Values.at(0) - position));
        maxVelocityError = std::max(maxVelocityError, std::abs(result.m_Observation.m_Values.at(1) - velocity));
    }
    Check(maxPositionError < 1e-8 && maxVelocityError < 1e-8);
    Check(runner.Step({{0}}).m_Result.m_Status == ExperimentStatus::InvalidInput);
    std::cout << "Max absolute error: x=" << maxPositionError << ", v=" << maxVelocityError << '\n';
}

void CheckSeedAndActions()
{
    Experiment::OscillatorConfig config;
    config.m_PositionTolerance = 0;
    config.m_VelocityTolerance = 0;
    Experiment::ExperimentRunner first(std::make_unique<Experiment::OscillatorEnvironment>(config), 42);
    Experiment::ExperimentRunner replay(std::make_unique<Experiment::OscillatorEnvironment>(config), 42);
    Experiment::ExperimentRunner different(std::make_unique<Experiment::OscillatorEnvironment>(config), 43);
    Check(first.Step({{0}}).m_Result.m_Status == ExperimentStatus::InvalidInput);
    const auto initial = first.Reset();
    const auto replayInitial = replay.Reset();
    const auto differentInitial = different.Reset();
    Check(initial.m_Status == ExperimentStatus::Success && initial.m_Seed == replayInitial.m_Seed);
    Check(initial.m_Initial == replayInitial.m_Initial && initial.m_Initial != differentInitial.m_Initial);
    Check(Experiment::SeedSequence::Episode(42, 0) != Experiment::SeedSequence::Episode(42, 1));
    Check(Experiment::SeedSequence::Worker(initial.m_Seed, 0) != Experiment::SeedSequence::Worker(initial.m_Seed, 1));
    Check(first.Step({{}}).m_Result.m_Status == ExperimentStatus::InvalidInput);
    Check(first.Step({{std::numeric_limits<double>::quiet_NaN()}}).m_Result.m_Status == ExperimentStatus::NumericalFailure);
    Check(first.GetClock().m_DecisionTick == 0 && first.GetClock().m_PhysicsTick == 0);

    for (int i = 0; i < 1000; ++i)
    {
        const Experiment::Action action{{i % 2 == 0 ? 100.0 : -100.0}};
        const auto a = first.Step(action);
        const auto b = replay.Step(action);
        Check(a.m_Result.m_Status == ExperimentStatus::Success && a.m_Result == b.m_Result);
        Check(a.m_RequestedAction == action);
        Check(a.m_AppliedAction.m_Values.at(0) == (i % 2 == 0 ? 10 : -10));
    }
    Check(first.GetClock().m_DecisionTick == 1000);
}

void CheckLimits()
{
    Experiment::RunBudget budget;
    budget.m_MaxSteps = 2;
    budget.m_MaxEpisodes = 2;
    Experiment::ExperimentRunner runner(std::make_unique<Experiment::OscillatorEnvironment>(), 42, budget);
    std::stop_source stop;
    stop.request_stop();
    Check(runner.Reset(stop.get_token()).m_Status == ExperimentStatus::Cancelled);
    const auto first = runner.Reset();
    Check(first.m_Status == ExperimentStatus::Success);
    Check(runner.Step({{0}}, stop.get_token()).m_Result.m_Status == ExperimentStatus::Cancelled);
    Check(runner.GetClock().m_DecisionTick == 0);
    Check(runner.Step({{0}}).m_Result.m_Truncated == false);
    const auto second = runner.Reset();
    Check(second.m_Status == ExperimentStatus::Success && second.m_Seed != first.m_Seed);
    Check(runner.Reset().m_Status == ExperimentStatus::LimitReached);
    const auto last = runner.Step({{0}});
    Check(last.m_Result.m_Truncated && last.m_Result.m_DecisionTick == 1);
    Check(runner.Step({{0}}).m_Result.m_Status == ExperimentStatus::LimitReached);

    budget.m_MaxWorkingBytes = 1;
    Experiment::ExperimentRunner limited(std::make_unique<Experiment::OscillatorEnvironment>(), 42, budget);
    Check(limited.Reset().m_Status == ExperimentStatus::LimitReached);

    budget.m_MaxWorkingBytes = Experiment::RunBudget{}.m_MaxWorkingBytes;
    budget.m_Timeout = std::chrono::nanoseconds(1);
    Experiment::ExperimentRunner timed(std::make_unique<Experiment::OscillatorEnvironment>(), 42, budget);
    Check(timed.Reset().m_Status == ExperimentStatus::Success);
    Check(timed.Step({{0}}).m_Result.m_Status == ExperimentStatus::LimitReached);
    Check(timed.GetClock().m_PhysicsTick == 0);
}

void CheckTerminalAndNumericalFailure()
{
    Experiment::OscillatorConfig config;
    config.m_InitialPosition = 0;
    config.m_ResetPositionSpread = 0;
    config.m_Horizon = 1;
    Experiment::ExperimentRunner runner(std::make_unique<Experiment::OscillatorEnvironment>(config), 42);
    Check(runner.Reset().m_Status == ExperimentStatus::Success);
    const auto end = runner.Step({{0}});
    Check(end.m_Result.m_Terminal && end.m_Result.m_Truncated == false);
    Check(runner.Step({{0}}).m_Result.m_Status == ExperimentStatus::InvalidInput);

    config.m_Mass = std::numeric_limits<double>::min();
    Experiment::ExperimentRunner unstable(std::make_unique<Experiment::OscillatorEnvironment>(config), 42);
    Check(unstable.Reset().m_Status == ExperimentStatus::Success);
    Check(unstable.Step({{10}}).m_Result.m_Status == ExperimentStatus::NumericalFailure);
    Check(unstable.GetClock().m_DecisionTick == 0);
    Check(unstable.Step({{0}}).m_Result == end.m_Result);
}
}

int main()
{
    try
    {
        CheckAnalyticSolution();
        CheckSeedAndActions();
        CheckLimits();
        CheckTerminalAndNumericalFailure();
        std::cout << g_Checks << " checks passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
