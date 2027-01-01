#include "Raven/Core/Jobs/JobSystem.h"
#include "Raven/Experiment/Batch/ExperimentBatchRunner.h"

#include <iostream>
#include <set>
#include <source_location>
#include <stdexcept>

namespace
{
namespace Experiment = Raven::experiment;
using Status = Experiment::ExperimentStatus;
int g_Checks = 0;

void Check(bool condition, std::source_location location = std::source_location::current())
{
    ++g_Checks;
    if (condition == false)
    {
        throw std::runtime_error("ExperimentBatchTests.cpp:" + std::to_string(location.line()));
    }
}

void TestBatch()
{
    std::vector<Experiment::ExperimentBatchRun> runs(8);
    for (std::size_t index = 0; index < runs.size(); ++index)
    {
        runs[index].m_RunId = {"run_" + std::to_string(runs.size() - index)};
        runs[index].m_Actions.assign(1000, {{static_cast<double>(index)}});
    }
    const auto sequential = Experiment::RunExperimentBatch(runs, 42);
    Check(sequential.m_Status == Status::Success && sequential.m_Runs.size() == runs.size());
    std::set<std::uint64_t> seeds;
    for (std::size_t index = 0; index < runs.size(); ++index)
    {
        Check(sequential.m_Runs[index].m_RunId == runs[index].m_RunId);
        Check(sequential.m_Runs[index].m_DecisionSteps > 0);
        Check(seeds.insert(sequential.m_Runs[index].m_EpisodeSeed).second);
    }
    for (std::size_t workers : {1u, 2u, 4u})
    {
        Raven::JobSystem jobs(workers);
        const auto parallel = Experiment::RunExperimentBatch(runs, 42, {}, &jobs);
        Check(parallel.m_Status == Status::Success && parallel.m_Runs == sequential.m_Runs);
        Check(jobs.GetStatistics().m_Accepted > 0);
    }

    Raven::JobSystem jobs(2);
    auto failed = runs;
    failed[1].m_Config.m_Mass = -1;
    const auto failure = Experiment::RunExperimentBatch(failed, 42, {}, &jobs);
    Check(failure.m_Status == Status::InvalidInput && failure.m_Runs[1].m_DecisionSteps == 0);
    Check(failure.m_Runs[0] == sequential.m_Runs[0] && failure.m_Runs.back() == sequential.m_Runs.back());

    Experiment::RunBudget budget;
    budget.m_MaxSteps = 3;
    const auto limited = Experiment::RunExperimentBatch(runs, 42, budget, &jobs);
    Check(limited.m_Status == Status::Success && limited.m_Runs.front().m_DecisionSteps == 3
        && limited.m_Runs.front().m_Truncated);

    std::stop_source stop;
    stop.request_stop();
    const auto cancelled = Experiment::RunExperimentBatch(runs, 42, {}, &jobs, stop.get_token());
    Check(cancelled.m_Status == Status::Cancelled && cancelled.m_Runs.back().m_DecisionSteps == 0);
    Check(jobs.Stop());
    const auto fallback = Experiment::RunExperimentBatch(runs, 42, {}, &jobs);
    Check(fallback.m_Status == Status::Success && fallback.m_Runs == sequential.m_Runs);
}
}

int main()
{
    try
    {
        TestBatch();
        std::cout << "ExperimentBatchTests: " << g_Checks << " checks passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
