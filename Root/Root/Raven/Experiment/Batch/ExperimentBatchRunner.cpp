#include "Raven/Experiment/Batch/ExperimentBatchRunner.h"

#include "Raven/Core/Jobs/Graph/JobGraphBuilder.h"
#include "Raven/Core/Jobs/Graph/JobGraphExecutor.h"
#include "Raven/Core/Jobs/JobSystem.h"
#include "Raven/Experiment/Core/SeedSequence.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace Raven::experiment
{
namespace
{
std::unique_ptr<Environment> CreateEnvironment(const ExperimentBatchRun& run)
{
    return std::make_unique<OscillatorEnvironment>(run.m_Config);
}

std::unique_ptr<Environment> CreateEnvironment(const EnvironmentBatchRun& run)
{
    return run.m_CreateEnvironment();
}

bool HasEnvironment(const ExperimentBatchRun&)
{
    return true;
}

bool HasEnvironment(const EnvironmentBatchRun& run)
{
    return run.m_CreateEnvironment != nullptr;
}

template <typename Run>
void Evaluate(const Run& run, std::uint64_t seed, RunBudget budget, std::stop_token stop, RunMetrics& metrics)
{
    if (stop.stop_requested())
    {
        return;
    }
    budget.m_MaxSteps = std::min(budget.m_MaxSteps, static_cast<std::uint64_t>(run.m_Actions.size()));
    ExperimentRunner runner(CreateEnvironment(run), seed, budget);
    const auto reset = runner.Reset(stop);
    metrics.m_Status = reset.m_Status;
    metrics.m_EpisodeSeed = reset.m_Seed;
    if (metrics.m_Status != ExperimentStatus::Success)
    {
        return;
    }

    for (const auto& action : run.m_Actions)
    {
        const auto result = runner.Step(action, stop).m_Result;
        metrics.m_Status = result.m_Status;
        if (result.m_Status != ExperimentStatus::Success)
        {
            return;
        }
        metrics.m_DecisionSteps = result.m_DecisionTick;
        metrics.m_PhysicsSteps = result.m_PhysicsTick;
        const double reward = metrics.m_TotalReward + result.m_Reward;
        if (std::isfinite(reward) == false)
        {
            metrics.m_Status = ExperimentStatus::NumericalFailure;
            return;
        }
        metrics.m_TotalReward = reward;
        metrics.m_Terminal = result.m_Terminal;
        metrics.m_Truncated = result.m_Truncated;
        if (result.m_Terminal || result.m_Truncated)
        {
            return;
        }
    }
}

template <typename Run>
ExperimentBatchResult RunBatch(std::span<const Run> runs, std::uint64_t seed,
    RunBudget budget, JobSystem* pJobs, std::stop_token stop)
{
    ExperimentBatchResult batch;
    if (runs.size() > RunManifest::s_MaxSteps)
    {
        batch.m_Status = ExperimentStatus::LimitReached;
        return batch;
    }
    std::set<std::string_view> ids;
    for (const auto& run : runs)
    {
        if (run.m_RunId.IsValid() == false || ids.insert(run.m_RunId.m_Value).second == false || run.m_Actions.empty()
            || HasEnvironment(run) == false)
        {
            batch.m_Status = ExperimentStatus::InvalidInput;
            return batch;
        }
        if (run.m_Actions.size() > RunManifest::s_MaxSteps)
        {
            batch.m_Status = ExperimentStatus::LimitReached;
            return batch;
        }
    }

    batch.m_Runs.reserve(runs.size());
    for (const auto& run : runs)
    {
        RunMetrics metrics;
        metrics.m_RunId = run.m_RunId;
        batch.m_Runs.push_back(std::move(metrics));
    }
    const auto evaluate = [&](std::size_t index)
    {
        // runの乱数を入力位置から派生し、worker数や終了順に依存させない。
        auto& metrics = batch.m_Runs[index];
        try
        {
            Evaluate(runs[index], SeedSequence::Episode(seed, index), budget, stop, metrics);
        }
        catch (...)
        {
            metrics.m_Status = ExperimentStatus::IOFailure;
            throw;
        }
    };

    bool didRun = false;
    if (pJobs != nullptr && runs.empty() == false && pJobs->IsWorkerThread() == false && pJobs->IsStopping() == false
        && stop.stop_requested() == false)
    {
        JobGraphBuilder builder;
        bool ready = true;
        for (std::size_t index = 0; index < runs.size(); ++index)
        {
            if (builder.AddJob(runs[index].m_RunId.m_Value, [&, index] { evaluate(index); }).HasValue() == false)
            {
                ready = false;
                break;
            }
        }
        if (ready)
        {
            auto graph = std::move(builder).Compile();
            if (graph.HasValue())
            {
                JobGraphExecutor executor(*pJobs);
                auto execution = executor.Execute(std::move(graph.GetValue()));
                if (execution.HasValue())
                {
                    // 受付後は停止要求や頂点の失敗があっても、借用先を解放する前に全頂点の終端を待つ。
                    didRun = true;
                    const auto& handle = execution.GetValue();
                    const auto waited = handle.Wait();
                    const auto summary = handle.GetSummary();
                    if (waited.HasValue() == false || summary.HasValue() == false)
                    {
                        batch.m_Status = ExperimentStatus::IOFailure;
                    }
                    else
                    {
                        batch.m_WorkerFailures = summary.GetValue().m_Failed;
                        batch.m_WorkerSkips = summary.GetValue().m_Skipped;
                        if (batch.m_WorkerFailures != 0)
                        {
                            try
                            {
                                static_cast<void>(handle.RethrowIfFailed());
                            }
                            catch (...)
                            {
                                batch.m_Status = ExperimentStatus::IOFailure;
                            }
                        }
                    }
                }
            }
        }
    }
    if (didRun == false)
    {
        for (std::size_t index = 0; index < runs.size() && stop.stop_requested() == false; ++index)
        {
            try
            {
                evaluate(index);
            }
            catch (...)
            {
                ++batch.m_WorkerFailures;
                batch.m_Status = ExperimentStatus::IOFailure;
            }
        }
    }
    for (const auto& metrics : batch.m_Runs)
    {
        if (batch.m_Status == ExperimentStatus::Success && metrics.m_Status != ExperimentStatus::Success)
        {
            batch.m_Status = metrics.m_Status;
        }
    }
    return batch;
}
}

ExperimentBatchResult RunExperimentBatch(std::span<const ExperimentBatchRun> runs, std::uint64_t seed,
    RunBudget budget, JobSystem* pJobs, std::stop_token stop)
{
    return RunBatch(runs, seed, budget, pJobs, stop);
}

ExperimentBatchResult RunEnvironmentBatch(std::span<const EnvironmentBatchRun> runs, std::uint64_t seed,
    RunBudget budget, JobSystem* pJobs, std::stop_token stop)
{
    return RunBatch(runs, seed, budget, pJobs, stop);
}
}
