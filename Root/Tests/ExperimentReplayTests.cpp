#include "Raven/Experiment/Environments/OscillatorEnvironment.h"
#include "Raven/Experiment/Recording/ReplayVerifier.h"

#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <source_location>
#include <stdexcept>

namespace
{
namespace Experiment = Raven::experiment;
namespace Fs = std::filesystem;
using Status = Experiment::ExperimentStatus;

int g_Checks = 0;
void Check(bool condition, std::source_location location = std::source_location::current())
{
    ++g_Checks;
    if (condition == false)
    {
        throw std::runtime_error("ExperimentReplayTests.cpp:" + std::to_string(location.line()));
    }
}

struct TestDirectory
{
    Fs::path m_Path = Fs::temp_directory_path() / ("raven-replay-"
        + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestDirectory() { Check(Fs::create_directory(m_Path)); }
    ~TestDirectory()
    {
        std::error_code error;
        Fs::remove_all(m_Path, error);
    }
};

void TestReplay(const Fs::path& directory)
{
    Experiment::OscillatorConfig params;
    params.m_PositionTolerance = 0;
    params.m_VelocityTolerance = 0;
    auto environment = std::make_unique<Experiment::OscillatorEnvironment>(params);
    Experiment::RunManifest manifest;
    manifest.m_RunId = {"source"};
    manifest.m_Environment = "oscillator";
    manifest.m_RandomEngine = "xoshiro256ss";
    manifest.m_Seed = 7;
    manifest.m_FixedDeltaSeconds = environment->GetFixedDeltaSeconds();
    manifest.m_Schema = environment->GetSchema();
    manifest.m_ReplayIdentity = Experiment::ReplayIdentity{"rk4-v1", "none", "test-actions-v1", "cpu-test"};
    std::unique_ptr<Experiment::RunStore> store;
    Check(Experiment::RunStore::Create(directory / "source", manifest, store) == Status::Success);
    const Experiment::ExperimentId episode{"episode"};
    std::vector<Experiment::Action> actions(1000, {{20}});
    Check(Experiment::RecordCpuEpisode(*store, episode, std::move(environment), actions) == Status::Success);
    Experiment::Episode rows;
    Check(store->ReadEpisode(episode, rows) == Status::Success && rows.size() == 1000);
    Check(rows.front().m_Replay->m_RequestedAction.m_Values.front() == 20);
    Check(rows.front().m_Action.m_Values.front() == 10);
    Check(rows.back().m_Result.m_DecisionTick == 1000 && rows.back().m_Result.m_Truncated);

    const Experiment::ExperimentId nextEpisode{"episode_2"};
    const std::span<const Experiment::Action> shortRun(actions.data(), 1);
    Check(Experiment::RecordCpuEpisode(*store, nextEpisode, std::make_unique<Experiment::OscillatorEnvironment>(params),
        shortRun, 1) == Status::Success);
    Experiment::Episode nextRows;
    Check(store->ReadEpisode(nextEpisode, nextRows) == Status::Success && nextRows.size() == 1);
    Check(nextRows.front().m_Replay->m_Seed != rows.front().m_Replay->m_Seed);

    Experiment::ReplayReport report;
    const auto verify = [&](const char* pName, Experiment::OscillatorConfig config,
        const Experiment::ReplayIdentity& identity, Experiment::ReplayTolerance tolerance = {})
    {
        Check(Experiment::VerifyReplay(*store, episode, directory / pName, {pName}, identity,
            std::make_unique<Experiment::OscillatorEnvironment>(config), tolerance, report) == Status::Success);
        std::unique_ptr<Experiment::RunStore> replay;
        Check(Experiment::RunStore::Open(directory / pName, replay) == Status::Success);
        Check(replay->GetManifest().m_ReplayReport == report);
        if (report.m_ComparedSteps == 1000)
        {
            Experiment::Episode actual;
            Check(replay->ReadEpisode(episode, actual) == Status::Success && actual.size() == 1000);
        }
    };
    verify("exact", params, *manifest.m_ReplayIdentity);
    Check(report.m_Status == Status::Success && report.m_ComparedSteps == 1000 && report.m_MaxAbsoluteError == 0);

    auto modified = params;
    modified.m_InitialPosition += 1e-10;
    Experiment::ReplayTolerance tolerance{1e-8, 1e-8, 1, false};
    verify("approx", modified, *manifest.m_ReplayIdentity, tolerance);
    Check(report.m_Status == Status::Success && report.m_MaxAbsoluteError > 0);
    verify("mismatch", modified, *manifest.m_ReplayIdentity);
    Check(report.m_Status == Status::StaleResult && report.m_FirstMismatchTick == 1
        && report.m_FirstMismatchField == "before[0]" && report.m_ComparedSteps == 1000);

    auto identity = *manifest.m_ReplayIdentity;
    identity.m_Asset = "changed";
    verify("asset", params, identity);
    Check(report.m_Status == Status::StaleResult && report.m_FirstMismatchField == "identity");
    identity = *manifest.m_ReplayIdentity;
    identity.m_Model = "changed";
    verify("model", params, identity);
    Check(report.m_Status == Status::StaleResult && report.m_ComparedSteps == 0);
    identity = *manifest.m_ReplayIdentity;
    identity.m_Execution = "other-cpu";
    verify("othercpu", params, identity, tolerance);
    Check(report.m_Status == Status::Success && report.m_ComparedSteps == 1000);

    std::stop_source stop;
    stop.request_stop();
    Check(Experiment::VerifyReplay(*store, episode, directory / "cancel", {"cancel"}, *manifest.m_ReplayIdentity,
        std::make_unique<Experiment::OscillatorEnvironment>(params), {}, report, stop.get_token()) == Status::Success);
    Check(report.m_Status == Status::Cancelled && report.m_ComparedSteps == 0);
    Check(Experiment::RecordCpuEpisode(*store, {"budget"}, std::make_unique<Experiment::OscillatorEnvironment>(params),
        std::vector<Experiment::Action>(4097, {{0}})) == Status::LimitReached);

    const Experiment::ExperimentId failedEpisode{"failed"};
    const std::vector<Experiment::Action> badActions{{{1}}, {{std::numeric_limits<double>::quiet_NaN()}}};
    Check(Experiment::RecordCpuEpisode(*store, failedEpisode, std::make_unique<Experiment::OscillatorEnvironment>(params),
        badActions) == Status::NumericalFailure);
    Experiment::EpisodeFailure failure;
    Check(store->ReadEpisodeFailure(failedEpisode, failure) == Status::Success);
    Check(failure.m_Status == Status::NumericalFailure && failure.m_NextIndex == 1);
    Check(Experiment::VerifyReplay(*store, failedEpisode, directory / "failed", {"failed"}, *manifest.m_ReplayIdentity,
        std::make_unique<Experiment::OscillatorEnvironment>(params), {}, report) == Status::Success);
    Check(report.m_Status == Status::NumericalFailure && report.m_FirstMismatchTick == 2);

    auto oldManifest = manifest;
    oldManifest.m_RunId = {"legacy"};
    oldManifest.m_ReplayIdentity.reset();
    std::unique_ptr<Experiment::RunStore> legacy;
    Check(Experiment::RunStore::Create(directory / "legacy", oldManifest, legacy) == Status::Success);
    std::unique_ptr<Experiment::EpisodeWriter> legacyWriter;
    Check(legacy->BeginEpisode(episode, legacyWriter) == Status::Success);
    auto oldRow = rows.front();
    oldRow.m_Replay.reset();
    oldRow.m_RunId = oldManifest.m_RunId;
    oldRow.m_Result.m_Truncated = true;
    Check(legacyWriter->Append(oldRow) == Status::Success && legacyWriter->Finalize() == Status::Success);
    Check(Experiment::VerifyReplay(*legacy, episode, directory / "oldreplay", {"oldreplay"}, *manifest.m_ReplayIdentity,
        std::make_unique<Experiment::OscillatorEnvironment>(params), {}, report) == Status::Success);
    Check(report.m_Status == Status::Unsupported && report.m_ComparedSteps == 0);

    const auto file = directory / "source" / "episode-episode.jsonl";
    std::ifstream input(file, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(input), {}};
    Check(bytes.empty() == false);
    input.close();
    const auto firstLineEnd = bytes.find('\n') + 1;
    const auto secondLineEnd = bytes.find('\n', firstLineEnd) + 1;
    std::ofstream(file, std::ios::binary | std::ios::trunc) << bytes.substr(0, firstLineEnd) << bytes.substr(secondLineEnd);
    Check(store->ReadEpisode(episode, rows) == Status::InvalidInput);
    std::ofstream(file, std::ios::binary | std::ios::trunc) << bytes.substr(firstLineEnd, secondLineEnd - firstLineEnd)
        << bytes.substr(0, firstLineEnd) << bytes.substr(secondLineEnd);
    Check(store->ReadEpisode(episode, rows) == Status::InvalidInput);
}
}

int main()
{
    try
    {
        TestDirectory directory;
        TestReplay(directory.m_Path);
        std::cout << "ExperimentReplayTests: " << g_Checks << " checks passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
