// 独立した物理ライブラリを、Ravenの実験の契約（Runner、記録、再生、一括実行）から使えることを確認する。
#include "RigidBodyPushEnvironment.h"

#include "Raven/Core/Jobs/JobSystem.h"
#include "Raven/Experiment/Batch/ExperimentBatchRunner.h"
#include "Raven/Experiment/Recording/ReplayVerifier.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>
#include <string>

namespace
{
namespace Experiment = Raven::experiment;
namespace Fs = std::filesystem;
using RavenExample::RigidBodyPushConfig;
using RavenExample::RigidBodyPushEnvironment;
using Status = Experiment::ExperimentStatus;

int g_Checks = 0;
void Check(bool condition, std::source_location location = std::source_location::current())
{
    ++g_Checks;
    if (condition == false)
    {
        throw std::runtime_error("ExperimentPhysicsTests.cpp:" + std::to_string(location.line()));
    }
}

struct TestDirectory
{
    Fs::path m_Path = Fs::temp_directory_path() / ("raven-experiment-physics-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestDirectory()
    {
        Check(Fs::create_directory(m_Path));
    }
    ~TestDirectory()
    {
        std::error_code error;
        Fs::remove_all(m_Path, error);
    }
};

// 途中で目標へ着いて終わらないように、許容値を0にした設定。
RigidBodyPushConfig OpenEnded(std::uint32_t obstacles = 6)
{
    RigidBodyPushConfig config;
    config.m_PositionTolerance = 0;
    config.m_VelocityTolerance = 0;
    config.m_ObstacleCount = obstacles;
    return config;
}

std::vector<Experiment::Action> MakeActions(std::size_t count, double phase = 0)
{
    std::vector<Experiment::Action> actions(count);
    for (std::size_t index = 0; index < count; ++index)
    {
        const double time = static_cast<double>(index) / 60.0;
        actions[index].m_Values = {14, 6 * std::sin(3 * time + phase)};
    }
    return actions;
}

using Trace = std::vector<Experiment::StepResult>;

Trace Run(RigidBodyPushEnvironment& environment, std::uint64_t seed, std::span<const Experiment::Action> actions)
{
    Experiment::Observation initial;
    Check(environment.Reset(seed, initial) == Status::Success);
    Trace trace;
    for (const auto& action : actions)
    {
        trace.push_back(environment.Step(action).m_Result);
        Check(trace.back().Validate(environment.GetSchema()) == Status::Success);
    }
    return trace;
}

void TestContract()
{
    RigidBodyPushEnvironment environment;
    Check(environment.GetSchema().Validate() == Status::Success);
    Experiment::Observation initial;
    Check(environment.Step({{0, 0}}).m_Result.m_Status == Status::InvalidInput);
    Check(environment.Reset(1, initial) == Status::Success);
    Check(initial.Validate(environment.GetSchema()) == Status::Success);
    Check(std::abs(initial.m_Values[0]) <= 0.1 && initial.m_Values[1] == 0.5 && std::abs(initial.m_Values[2]) <= 0.1);
    Experiment::Observation other;
    RigidBodyPushEnvironment second;
    Check(second.Reset(2, other) == Status::Success && (other == initial) == false);

    // 無効なactionは物理を進めない。範囲を超えた力は、適用した値を記録する。
    Check(environment.Step({{1}}).m_Result.m_Status == Status::InvalidInput);
    Check(environment.Step({{std::numeric_limits<double>::infinity(), 0}}).m_Result.m_Status == Status::NumericalFailure);
    const auto step = environment.Step({{1000, -1000}});
    Check(step.m_Result.m_Status == Status::Success && step.m_Result.m_PhysicsTick == 1);
    Check(step.m_AppliedAction == Experiment::Action{{20, -20}} && step.m_RequestedAction == Experiment::Action{{1000, -1000}});

    for (const auto change : {0, 1, 2, 3, 4})
    {
        RigidBodyPushConfig config;
        config.m_Mass = change == 0 ? 0.0f : 1.0f;
        config.m_FixedDeltaSeconds = change == 1 ? -1.0f : 0.01f;
        config.m_Horizon = change == 2 ? 0 : 10;
        config.m_ObstacleCount = change == 3 ? RigidBodyPushEnvironment::s_MaxObstacles + 1 : 0;
        config.m_TargetX = change == 4 ? std::numeric_limits<float>::quiet_NaN() : 1.0f;
        const auto expected = change == 3 ? Status::LimitReached
            : (change == 4 ? Status::NumericalFailure : Status::InvalidInput);
        RigidBodyPushEnvironment invalid(config);
        Experiment::Observation untouched{{7}, {}};
        Check(invalid.Reset(1, untouched) == expected && untouched.m_Values == std::vector<double>{7});
    }
}

// 環境を通した結果が、同じ剛体Worldを直接進めた結果と変わらないことを確認する。
void TestMatchesDirectWorld()
{
    RigidBodyPushConfig config = OpenEnded(0);
    config.m_ResetPositionSpread = 0;
    RigidBodyPushEnvironment environment(config);
    const auto actions = MakeActions(240);
    const auto trace = Run(environment, 1, actions);

    Raven::ph::RigidBodyWorld world;
    Raven::ph::RigidBodyDescription floor;
    floor.Shape.Type = Raven::ColliderType::Plane;
    floor.Type = Raven::BodyType::Static;
    Check(world.CreateBody(floor).IsValid());
    Raven::ph::RigidBodyDescription box;
    box.Pose.Position = {0, 0.5f, 0};
    box.AllowSleep = false;
    const auto id = world.CreateBody(box);
    for (std::size_t index = 0; index < actions.size(); ++index)
    {
        const auto& force = actions[index].m_Values;
        Check(world.AddForce(id, {static_cast<float>(force[0]), 0, static_cast<float>(force[1])}));
        Check(world.Step(config.m_FixedDeltaSeconds) == Raven::ph::RigidBodyStepResult::Completed);
        Raven::ph::ShapePose pose;
        Raven::ph::RigidBodyState state;
        Check(world.TryGetPose(id, pose) && world.TryGetState(id, state));
        const auto& values = trace[index].m_Observation.m_Values;
        Check(values[0] == pose.Position.x && values[1] == pose.Position.y && values[2] == pose.Position.z);
        Check(values[6] == state.LinearVelocity.x && values[8] == state.LinearVelocity.z);
    }
    // 摩擦に勝って+Xへ進み、床を抜けない。
    Check(trace.back().m_Observation.m_Values[0] > 1 && trace.back().m_Observation.m_Values[1] > 0.4);
}

// 位置と速度から力を決める制御で、目標に着いて正常に終わる。
void TestReachesTarget()
{
    Experiment::ExperimentRunner runner(std::make_unique<RigidBodyPushEnvironment>(), 3);
    auto reset = runner.Reset();
    Check(reset.m_Status == Status::Success);
    auto observation = std::move(reset.m_Initial);
    Experiment::StepResult result;
    while (result.m_Terminal == false && result.m_Truncated == false)
    {
        const auto& values = observation.m_Values;
        Experiment::Action action;
        for (const std::size_t axis : {0u, 2u})
        {
            const double error = values[axis == 0 ? 12 : 13] - values[axis];
            // 止まりかけの箱が静止摩擦で残らないように、誤差の向きへ一定の力を足す。
            action.m_Values.push_back(12 * error - 6 * values[6 + axis] + std::copysign(std::abs(error) > 0.02 ? 5.0 : 0.0, error));
        }
        result = runner.Step(action).m_Result;
        Check(result.m_Status == Status::Success);
        observation = result.m_Observation;
    }
    Check(result.m_Terminal && runner.GetClock().m_PhysicsTick == result.m_PhysicsTick);
    Check(runner.Step({{0, 0}}).m_Result.m_Status == Status::InvalidInput
        || runner.Step({{0, 0}}).m_Result.m_Status == Status::LimitReached);
}

// Stepを交互に進めても、他のWorldの作成と破棄を挟んでも、単独で進めた結果とbit単位で一致する。
void TestWorldIsolation()
{
    constexpr std::size_t worlds = 4;
    std::vector<std::vector<Experiment::Action>> actions;
    std::vector<Trace> expected;
    for (std::size_t index = 0; index < worlds; ++index)
    {
        actions.push_back(MakeActions(240, static_cast<double>(index)));
        RigidBodyPushEnvironment environment(OpenEnded());
        expected.push_back(Run(environment, index, actions.back()));
        // 同じ環境をResetしても、新しい環境と同じ結果になる。
        Check(Run(environment, index, actions.back()) == expected.back());
    }
    Check((expected[0] == expected[1]) == false);
    // 障害物との接触で、操作する箱の軌道が変わる構成であること。
    RigidBodyPushEnvironment empty(OpenEnded(0));
    Check((Run(empty, 0, actions[0]) == expected[0]) == false);

    std::vector<std::unique_ptr<RigidBodyPushEnvironment>> environments;
    Experiment::Observation initial;
    for (std::size_t index = 0; index < worlds; ++index)
    {
        environments.push_back(std::make_unique<RigidBodyPushEnvironment>(OpenEnded()));
        Check(environments.back()->Reset(index, initial) == Status::Success);
    }
    for (std::size_t tick = 0; tick < 240; ++tick)
    {
        for (std::size_t index = 0; index < worlds; ++index)
        {
            if (tick == 120 && index == 1)
            {
                environments[1].reset();
            }
            if (environments[index] != nullptr)
            {
                Check(environments[index]->Step(actions[index][tick]).m_Result == expected[index][tick]);
            }
        }
    }
}

// 物理のStepが失敗しても、状態、時刻、次のStepの力に影響を残さない。
void TestFailedStep()
{
    auto config = OpenEnded();
    config.m_Mass = 0.01f;
    config.m_MaxForce = std::numeric_limits<float>::max();
    RigidBodyPushEnvironment environment(config);
    RigidBodyPushEnvironment reference(config);
    Experiment::Observation initial;
    Check(environment.Reset(5, initial) == Status::Success && reference.Reset(5, initial) == Status::Success);
    const Experiment::Action overflow{{config.m_MaxForce, 0}};
    const Experiment::Action gentle{{0.1, 0.02}};
    for (int tick = 0; tick < 60; ++tick)
    {
        if (tick % 20 == 0)
        {
            const auto failed = environment.Step(overflow);
            Check(failed.m_Result.m_Status == Status::NumericalFailure && failed.m_Result.m_Observation.m_Values.empty());
        }
        const auto step = environment.Step(gentle).m_Result;
        Check(step.m_Status == Status::Success && step == reference.Step(gentle).m_Result);
    }
}

Experiment::RunManifest MakeManifest(const RigidBodyPushConfig& config)
{
    const RigidBodyPushEnvironment environment(config);
    Experiment::RunManifest manifest;
    manifest.m_RunId = {"source"};
    manifest.m_Environment = "rigid_body_push";
    manifest.m_RandomEngine = "xoshiro256ss";
    manifest.m_Seed = 7;
    manifest.m_FixedDeltaSeconds = environment.GetFixedDeltaSeconds();
    manifest.m_Schema = environment.GetSchema();
    manifest.m_ReplayIdentity = Experiment::ReplayIdentity{"raven-physics-0.1", "boxes-v1", "test-actions-v1", "cpu-test"};
    return manifest;
}

void TestRecordAndReplay(const Fs::path& directory)
{
    const auto config = OpenEnded();
    const auto manifest = MakeManifest(config);
    std::unique_ptr<Experiment::RunStore> store;
    Check(Experiment::RunStore::Create(directory / "source", manifest, store) == Status::Success);
    const Experiment::ExperimentId episode{"episode"};
    const auto actions = MakeActions(300);
    Check(Experiment::RecordCpuEpisode(*store, episode, std::make_unique<RigidBodyPushEnvironment>(config), actions)
        == Status::Success);
    Experiment::Episode rows;
    Check(store->ReadEpisode(episode, rows) == Status::Success && rows.size() == 300);
    Check(rows.back().m_Result.m_PhysicsTick == 300 && rows.back().m_Result.m_Truncated);

    Experiment::ReplayReport report;
    const auto verify = [&](const char* pName, const RigidBodyPushConfig& replayConfig,
        Experiment::ReplayTolerance tolerance = {}, std::stop_token stop = {})
    {
        Check(Experiment::VerifyReplay(*store, episode, directory / pName, {pName}, *manifest.m_ReplayIdentity,
            std::make_unique<RigidBodyPushEnvironment>(replayConfig), tolerance, report, stop) == Status::Success);
    };
    verify("exact", config);
    Check(report.m_Status == Status::Success && report.m_ComparedSteps == 300 && report.m_MaxAbsoluteError == 0);
    // 物理の設定が違えば、最初に食い違ったtickを報告する。
    auto changed = config;
    changed.m_Mass = 1.5f;
    verify("mass", changed);
    Check(report.m_Status == Status::StaleResult && report.m_FirstMismatchTick == 1 && report.m_MaxAbsoluteError > 0);
    // 固定時間が違う環境は、比較を始めずに拒否する。
    changed = config;
    changed.m_FixedDeltaSeconds = 1.0f / 120.0f;
    verify("dt", changed);
    Check(report.m_Status == Status::StaleResult && report.m_FirstMismatchField == "identity" && report.m_ComparedSteps == 0);
    std::stop_source stop;
    stop.request_stop();
    verify("cancel", config, {}, stop.get_token());
    Check(report.m_Status == Status::Cancelled && report.m_ComparedSteps == 0);
}

void TestFailureRecord(const Fs::path& directory)
{
    auto config = OpenEnded();
    config.m_Mass = 0.01f;
    config.m_MaxForce = std::numeric_limits<float>::max();
    const auto manifest = MakeManifest(config);
    std::unique_ptr<Experiment::RunStore> store;
    Check(Experiment::RunStore::Create(directory / "failure", manifest, store) == Status::Success);

    // 途中で物理が失敗したエピソードは公開せず、失敗した位置と理由を残す。
    std::vector<Experiment::Action> actions(5, {{0.1, 0}});
    actions[3].m_Values[0] = config.m_MaxForce;
    Check(Experiment::RecordCpuEpisode(*store, {"overflow"}, std::make_unique<RigidBodyPushEnvironment>(config), actions)
        == Status::NumericalFailure);
    Experiment::Episode rows;
    Check(store->ReadEpisode({"overflow"}, rows) != Status::Success);
    Experiment::EpisodeFailure failure;
    Check(store->ReadEpisodeFailure({"overflow"}, failure) == Status::Success);
    Check(failure.m_Status == Status::NumericalFailure && failure.m_NextIndex == 3);

    std::stop_source stop;
    stop.request_stop();
    Check(Experiment::RecordCpuEpisode(*store, {"cancelled"}, std::make_unique<RigidBodyPushEnvironment>(config), actions, 0,
        stop.get_token()) == Status::Cancelled);
    Check(store->ReadEpisodeFailure({"cancelled"}, failure) == Status::Success);
    Check(failure.m_Status == Status::Cancelled && failure.m_NextIndex == 0);
}

void TestBudget()
{
    // Worldの領域はResetで確保するため、メモリの上限は最初のStepで判定される。
    Experiment::RunBudget budget;
    budget.m_MaxWorkingBytes = sizeof(RigidBodyPushEnvironment);
    Experiment::ExperimentRunner small(std::make_unique<RigidBodyPushEnvironment>(), 1, budget);
    Check(small.Reset().m_Status == Status::Success);
    Check(small.Step({{0, 0}}).m_Result.m_Status == Status::LimitReached && small.GetClock().m_PhysicsTick == 0);

    budget = {};
    budget.m_MaxSteps = 2;
    Experiment::ExperimentRunner limited(std::make_unique<RigidBodyPushEnvironment>(OpenEnded()), 1, budget);
    Check(limited.Reset().m_Status == Status::Success);
    Check(limited.Step({{1, 0}}).m_Result.m_Truncated == false && limited.Step({{1, 0}}).m_Result.m_Truncated);

    // 途中で止めた実験は、確定したtickを保つ。
    std::stop_source stop;
    Experiment::ExperimentRunner stopped(std::make_unique<RigidBodyPushEnvironment>(OpenEnded()), 1);
    Check(stopped.Reset().m_Status == Status::Success);
    Check(stopped.Step({{1, 0}}, stop.get_token()).m_Result.m_Status == Status::Success);
    stop.request_stop();
    Check(stopped.Step({{1, 0}}, stop.get_token()).m_Result.m_Status == Status::Cancelled);
    Check(stopped.GetClock().m_PhysicsTick == 1);
}

void TestBatch()
{
    std::vector<Experiment::EnvironmentBatchRun> runs(12);
    for (std::size_t index = 0; index < runs.size(); ++index)
    {
        const auto config = OpenEnded(static_cast<std::uint32_t>(index));
        runs[index].m_RunId = {"run_" + std::to_string(index)};
        runs[index].m_Actions = MakeActions(180, static_cast<double>(index));
        runs[index].m_CreateEnvironment = [config]()
        {
            return std::make_unique<RigidBodyPushEnvironment>(config);
        };
    }
    const auto sequential = Experiment::RunEnvironmentBatch(runs, 42);
    Check(sequential.m_Status == Status::Success && sequential.m_Runs.size() == runs.size());
    for (const auto& metrics : sequential.m_Runs)
    {
        Check(metrics.m_PhysicsSteps == 180 && metrics.m_Truncated);
    }
    for (const std::size_t workers : {1u, 2u, 4u})
    {
        Raven::JobSystem jobs(workers);
        const auto parallel = Experiment::RunEnvironmentBatch(runs, 42, {}, &jobs);
        Check(parallel.m_Status == Status::Success && parallel.m_Runs == sequential.m_Runs);
        Check(jobs.GetStatistics().m_Accepted > 0);
    }

    // 1つのrunの失敗は、他のrunの結果を変えない。
    Raven::JobSystem jobs(2);
    auto failed = runs;
    failed[1].m_Actions[50].m_Values[0] = std::numeric_limits<double>::quiet_NaN();
    failed[2].m_CreateEnvironment = []() -> std::unique_ptr<Experiment::Environment>
    {
        return nullptr;
    };
    auto result = Experiment::RunEnvironmentBatch(failed, 42, {}, &jobs);
    Check(result.m_Status == Status::NumericalFailure && result.m_WorkerFailures == 0);
    Check(result.m_Runs[1].m_Status == Status::NumericalFailure && result.m_Runs[1].m_PhysicsSteps == 50);
    Check(result.m_Runs[2].m_Status == Status::InvalidInput && result.m_Runs[2].m_PhysicsSteps == 0);
    Check(result.m_Runs[0] == sequential.m_Runs[0] && result.m_Runs.back() == sequential.m_Runs.back());

    failed = runs;
    failed[3].m_CreateEnvironment = []() -> std::unique_ptr<Experiment::Environment>
    {
        throw std::runtime_error("environment");
    };
    for (Raven::JobSystem* pJobs : {static_cast<Raven::JobSystem*>(nullptr), &jobs})
    {
        result = Experiment::RunEnvironmentBatch(failed, 42, {}, pJobs);
        Check(result.m_Status == Status::IOFailure && result.m_WorkerFailures == 1);
        Check(result.m_Runs[3].m_Status == Status::IOFailure && result.m_Runs[4] == sequential.m_Runs[4]);
    }

    failed = runs;
    failed[0].m_CreateEnvironment = nullptr;
    Check(Experiment::RunEnvironmentBatch(failed, 42).m_Status == Status::InvalidInput);
    std::stop_source stop;
    stop.request_stop();
    result = Experiment::RunEnvironmentBatch(runs, 42, {}, &jobs, stop.get_token());
    Check(result.m_Status == Status::Cancelled && result.m_Runs.back().m_PhysicsSteps == 0);
}
}

int main()
{
    try
    {
        TestDirectory directory;
        TestContract();
        TestMatchesDirectWorld();
        TestReachesTarget();
        TestWorldIsolation();
        TestFailedStep();
        TestRecordAndReplay(directory.m_Path);
        TestFailureRecord(directory.m_Path);
        TestBudget();
        TestBatch();
        std::cout << "ExperimentPhysicsTests: " << g_Checks << " checks passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
