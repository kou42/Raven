// 描画なしの実験で、独立した物理ライブラリの処理量、メモリ、記録量を測る。合否は判定しない。
#include "RigidBodyPushEnvironment.h"

#include "Raven/Core/Jobs/JobSystem.h"
#include "Raven/Experiment/Batch/ExperimentBatchRunner.h"
#include "Raven/Experiment/Recording/ReplayVerifier.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

namespace
{
namespace Experiment = Raven::experiment;
namespace Fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using RavenExample::RigidBodyPushConfig;
using RavenExample::RigidBodyPushEnvironment;
using Status = Experiment::ExperimentStatus;

double Seconds(Clock::time_point start)
{
    return std::chrono::duration<double>(Clock::now() - start).count();
}

RigidBodyPushConfig MakeConfig(std::uint32_t obstacles, std::uint64_t steps)
{
    RigidBodyPushConfig config;
    config.m_ObstacleCount = obstacles;
    config.m_PositionTolerance = 0;
    config.m_VelocityTolerance = 0;
    config.m_Horizon = steps;
    return config;
}

std::vector<Experiment::Action> MakeActions(std::size_t count)
{
    std::vector<Experiment::Action> actions(count);
    for (std::size_t index = 0; index < count; ++index)
    {
        actions[index].m_Values = {14, 6 * std::sin(0.05 * static_cast<double>(index))};
    }
    return actions;
}

double Percentile(std::vector<double> values, double ratio)
{
    std::sort(values.begin(), values.end());
    return values[static_cast<std::size_t>(ratio * static_cast<double>(values.size() - 1))];
}

bool MeasureStep(std::uint32_t obstacles, std::size_t steps)
{
    RigidBodyPushEnvironment environment(MakeConfig(obstacles, steps));
    const auto actions = MakeActions(steps);
    Experiment::Observation initial;
    const auto resetStart = Clock::now();
    if (environment.Reset(1, initial) != Status::Success)
    {
        return false;
    }
    const double reset = Seconds(resetStart) * 1e6;
    std::vector<double> times;
    times.reserve(steps);
    for (const auto& action : actions)
    {
        const auto start = Clock::now();
        const auto step = environment.Step(action);
        times.push_back(Seconds(start) * 1e6);
        if (step.m_Result.m_Status != Status::Success)
        {
            return false;
        }
    }
    std::printf("step boxes=%u reset_us=%.1f p50_us=%.2f p95_us=%.2f working_bytes=%zu\n", obstacles + 1, reset,
        Percentile(times, 0.5), Percentile(times, 0.95), environment.GetWorkingBytes());
    return true;
}

bool MeasureBatch(std::uint32_t obstacles, std::size_t runCount, std::size_t steps, std::size_t workers, int repeats)
{
    std::vector<Experiment::EnvironmentBatchRun> runs(runCount);
    for (std::size_t index = 0; index < runCount; ++index)
    {
        runs[index].m_RunId = {"run_" + std::to_string(index)};
        runs[index].m_Actions = MakeActions(steps);
        runs[index].m_CreateEnvironment = [config = MakeConfig(obstacles, steps)]()
        {
            return std::make_unique<RigidBodyPushEnvironment>(config);
        };
    }
    std::unique_ptr<Raven::JobSystem> jobs;
    if (workers > 0)
    {
        jobs = std::make_unique<Raven::JobSystem>(workers);
    }
    std::vector<double> rates;
    for (int repeat = 0; repeat < repeats; ++repeat)
    {
        const auto start = Clock::now();
        const auto result = Experiment::RunEnvironmentBatch(runs, 42, {}, jobs.get());
        const double elapsed = Seconds(start);
        if (result.m_Status != Status::Success)
        {
            return false;
        }
        rates.push_back(static_cast<double>(runCount * steps) / elapsed);
    }
    std::printf("batch boxes=%u runs=%zu steps=%zu workers=%zu steps_per_s_p50=%.0f\n", obstacles + 1, runCount, steps,
        workers, Percentile(rates, 0.5));
    return true;
}

bool MeasureRecording(std::uint32_t obstacles, std::size_t steps)
{
    const Fs::path directory = Fs::temp_directory_path()
        / ("raven-experiment-benchmark-" + std::to_string(Clock::now().time_since_epoch().count()));
    const auto config = MakeConfig(obstacles, steps);
    const RigidBodyPushEnvironment environment(config);
    Experiment::RunManifest manifest;
    manifest.m_RunId = {"source"};
    manifest.m_Environment = "rigid_body_push";
    manifest.m_RandomEngine = "xoshiro256ss";
    manifest.m_FixedDeltaSeconds = environment.GetFixedDeltaSeconds();
    manifest.m_Schema = environment.GetSchema();
    manifest.m_ReplayIdentity = Experiment::ReplayIdentity{"raven-physics-0.1", "boxes-v1", "actions-v1", "cpu"};
    std::unique_ptr<Experiment::RunStore> store;
    const auto actions = MakeActions(steps);
    bool isComplete = Fs::create_directory(directory)
        && Experiment::RunStore::Create(directory / "source", manifest, store) == Status::Success;
    if (isComplete)
    {
        auto start = Clock::now();
        isComplete = Experiment::RecordCpuEpisode(*store, {"episode"}, std::make_unique<RigidBodyPushEnvironment>(config), actions)
            == Status::Success;
        const double record = Seconds(start);
        std::uintmax_t bytes = 0;
        for (const auto& entry : Fs::directory_iterator(directory / "source"))
        {
            if (entry.path().extension() == ".jsonl")
            {
                bytes += entry.file_size();
            }
        }
        Experiment::ReplayReport report;
        start = Clock::now();
        isComplete = isComplete && Experiment::VerifyReplay(*store, {"episode"}, directory / "replay", {"replay"},
            *manifest.m_ReplayIdentity, std::make_unique<RigidBodyPushEnvironment>(config), {}, report) == Status::Success
            && report.m_Status == Status::Success;
        const double replay = Seconds(start);
        const double count = static_cast<double>(steps);
        std::printf("record boxes=%u steps=%zu bytes_per_step=%.0f record_us_per_step=%.1f replay_us_per_step=%.1f\n",
            obstacles + 1, steps, static_cast<double>(bytes) / count, record * 1e6 / count, replay * 1e6 / count);
    }
    store.reset();
    std::error_code error;
    Fs::remove_all(directory, error);
    return isComplete;
}
}

int main(int argumentCount, char** pArguments)
{
    const bool isSmoke = argumentCount > 1 && std::strcmp(pArguments[1], "--smoke") == 0;
    const std::size_t steps = isSmoke ? 30 : 300;
    const std::size_t runs = isSmoke ? 4 : 64;
    const int repeats = isSmoke ? 1 : 3;
    bool isComplete = true;
    for (const std::uint32_t obstacles : {0u, 15u, 63u})
    {
        isComplete = isComplete && MeasureStep(obstacles, steps);
    }
    for (const std::uint32_t obstacles : {0u, 15u})
    {
        for (const std::size_t workers : {0u, 1u, 2u, 4u})
        {
            isComplete = isComplete && MeasureBatch(obstacles, runs, steps, workers, repeats);
        }
    }
    isComplete = isComplete && MeasureRecording(15, steps);
    if (isComplete == false)
    {
        std::fprintf(stderr, "ExperimentPhysicsBenchmark failed\n");
        return 1;
    }
    return 0;
}
