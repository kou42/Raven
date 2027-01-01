#include "Raven/Experiment/Recording/ReplayVerifier.h"

#include "Raven/Experiment/Core/SeedSequence.h"
#include "Raven/Experiment/Recording/EpisodeReader.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace Raven::experiment
{
namespace
{
std::uint64_t StateSummary(const StepResult& result)
{
    // デバッグ用のFNV-1a要約。固定byte順で、同じ実行条件のbitwise検証にだけ用いる。
    std::uint64_t hash = 14695981039346656037ull;
    const auto append = [&hash](std::uint64_t bits)
    {
        for (int byte = 0; byte < 8; ++byte)
        {
            hash ^= bits & 255u;
            hash *= 1099511628211ull;
            bits >>= 8;
        }
    };
    append(result.m_PhysicsTick);
    for (const double value : result.m_Observation.m_Values)
    {
        append(std::bit_cast<std::uint64_t>(value));
    }
    return hash;
}

EpisodeRecord MakeRecord(const ExperimentId& run, const ExperimentId& episode, std::uint64_t index,
    std::uint64_t seed, Observation before, EnvironmentStep step)
{
    EpisodeRecord record;
    record.m_RunId = run;
    record.m_EpisodeId = episode;
    record.m_BranchId = {"root"};
    record.m_Index = index;
    const auto summary = StateSummary(step.m_Result);
    record.m_Replay = ReplayStep{std::move(before), std::move(step.m_RequestedAction), seed, summary};
    record.m_Action = std::move(step.m_AppliedAction);
    record.m_Result = std::move(step.m_Result);
    return record;
}

bool IsCompatible(const RunManifest& manifest, const Environment* pEnvironment)
{
    return pEnvironment != nullptr && pEnvironment->GetSchema() == manifest.m_Schema
        && pEnvironment->GetFixedDeltaSeconds() == manifest.m_FixedDeltaSeconds;
}

void Mismatch(ReplayReport& report, std::uint64_t tick, std::string field)
{
    if (report.m_Status == ExperimentStatus::Success)
    {
        report.m_Status = ExperimentStatus::StaleResult;
        report.m_FirstMismatchTick = tick;
        report.m_FirstMismatchField = std::move(field);
    }
}

void CompareNumber(double expected, double actual, const ReplayTolerance& tolerance,
    ReplayReport& report, std::uint64_t tick, const std::string& field)
{
    if (std::isfinite(actual) == false)
    {
        Mismatch(report, tick, field);
        return;
    }

    const double scale = std::max({tolerance.m_Scale, std::abs(expected), std::abs(actual)});
    const double difference = std::abs(expected - actual);
    report.m_MaxAbsoluteError = std::max(report.m_MaxAbsoluteError,
        std::min(difference, std::numeric_limits<double>::max()));
    // 正規化してから差を取ることで、有限値同士でも差や許容幅がoverflowする場合に比較できる。
    const double normalizedError = std::isfinite(difference) ? difference / scale
        : std::abs(expected / scale - actual / scale);
    const bool matches = tolerance.m_Bitwise
        ? std::bit_cast<std::uint64_t>(expected) == std::bit_cast<std::uint64_t>(actual)
        : normalizedError <= tolerance.m_Absolute / scale + tolerance.m_Relative;
    if (matches == false)
    {
        Mismatch(report, tick, field);
    }
}

void CompareValues(std::span<const double> expected, std::span<const double> actual, const std::string& field,
    const ReplayTolerance& tolerance, ReplayReport& report, std::uint64_t tick)
{
    if (expected.size() != actual.size())
    {
        Mismatch(report, tick, field);
        return;
    }
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        CompareNumber(expected[index], actual[index], tolerance, report, tick,
            field + "[" + std::to_string(index) + "]");
    }
}

ExperimentStatus PersistReplay(const std::filesystem::path& destination, const RunManifest& manifest,
    const ExperimentId& episodeId, const Episode& actual)
{
    std::unique_ptr<RunStore> output;
    auto status = RunStore::Create(destination, manifest, output);
    if (status != ExperimentStatus::Success || actual.empty())
    {
        return status;
    }
    const auto& last = actual.back().m_Result;
    if (last.m_Terminal == false && last.m_Truncated == false)
    {
        return status;
    }
    std::unique_ptr<EpisodeWriter> writer;
    status = output->BeginEpisode(episodeId, writer);
    for (const auto& row : actual)
    {
        if (status != ExperimentStatus::Success)
        {
            break;
        }
        status = writer->Append(row);
    }
    return status == ExperimentStatus::Success ? writer->Finalize() : status;
}
}

ExperimentStatus RecordCpuEpisode(const RunStore& store, const ExperimentId& episodeId,
    std::unique_ptr<Environment> environment, std::span<const Action> actions, std::uint64_t episodeIndex, std::stop_token stop)
{
    const auto& manifest = store.GetManifest();
    if (actions.empty() || IsCompatible(manifest, environment.get()) == false || manifest.m_ReplayIdentity.has_value() == false)
    {
        return ExperimentStatus::InvalidInput;
    }
    if (actions.size() > manifest.m_MaxSteps)
    {
        return ExperimentStatus::LimitReached;
    }
    RunBudget budget;
    budget.m_MaxSteps = actions.size();
    ExperimentRunner runner(std::move(environment), manifest.m_Seed, budget);
    std::unique_ptr<EpisodeWriter> writer;
    auto status = store.BeginEpisode(episodeId, writer);
    if (status != ExperimentStatus::Success)
    {
        return status;
    }
    const auto abort = [&writer](ExperimentStatus reason)
    {
        const auto outcome = writer->Abort(reason);
        // Append自体のIOエラーでWriterが閉じている場合は元のエラーを維持する。
        return outcome == ExperimentStatus::Success || outcome == ExperimentStatus::StaleResult ? reason : outcome;
    };
    auto reset = runner.ResetWithSeed(SeedSequence::Episode(manifest.m_Seed, episodeIndex), stop);
    if (reset.m_Status != ExperimentStatus::Success)
    {
        return abort(reset.m_Status);
    }
    Observation before = std::move(reset.m_Initial);
    for (std::size_t index = 0; index < actions.size(); ++index)
    {
        auto step = runner.Step(actions[index], stop);
        if (step.m_Result.m_Status != ExperimentStatus::Success)
        {
            return abort(step.m_Result.m_Status);
        }
        auto record = MakeRecord(manifest.m_RunId, episodeId, index, reset.m_Seed, std::move(before), std::move(step));
        status = writer->Append(record);
        if (status != ExperimentStatus::Success)
        {
            return abort(status);
        }
        if (record.m_Result.m_Terminal || record.m_Result.m_Truncated)
        {
            return writer->Finalize();
        }
        before = std::move(record.m_Result.m_Observation);
    }
    return ExperimentStatus::InvalidInput;
}

ExperimentStatus VerifyReplay(const RunStore& source, const ExperimentId& episodeId,
    const std::filesystem::path& destination, const ExperimentId& replayRunId,
    const ReplayIdentity& identity, std::unique_ptr<Environment> environment,
    const ReplayTolerance& tolerance, ReplayReport& report, std::stop_token stop)
{
    const auto& manifest = source.GetManifest();
    RunManifest output = manifest;
    output.m_RunId = replayRunId;
    output.m_ReplayIdentity = identity;
    auto& result = output.m_ReplayReport.emplace();
    result.m_SourceRun = manifest.m_RunId;
    result.m_SourceEpisode = episodeId;
    result.m_Tolerance = tolerance;
    const auto valid = output.Validate();
    if (valid != ExperimentStatus::Success)
    {
        return valid;
    }

    Episode expected;
    Episode actual;
    result.m_Status = source.ReadEpisode(episodeId, expected);
    if (result.m_Status == ExperimentStatus::IOFailure)
    {
        EpisodeFailure failure;
        if (source.ReadEpisodeFailure(episodeId, failure) == ExperimentStatus::Success)
        {
            result.m_Status = failure.m_Status;
            result.m_FirstMismatchTick = std::min(failure.m_NextIndex + 1, manifest.m_MaxSteps);
            result.m_FirstMismatchField = "sourceStatus";
        }
    }
    if (result.m_Status == ExperimentStatus::Success &&
        (manifest.m_ReplayIdentity.has_value() == false || expected.front().m_Replay.has_value() == false))
    {
        result.m_Status = ExperimentStatus::Unsupported;
    }
    if (result.m_Status == ExperimentStatus::Success)
    {
        const auto& original = *manifest.m_ReplayIdentity;
        if (identity.m_Implementation != original.m_Implementation || identity.m_Asset != original.m_Asset
            || identity.m_Model != original.m_Model || IsCompatible(manifest, environment.get()) == false
            || (tolerance.m_Bitwise && identity.m_Execution != original.m_Execution))
        {
            Mismatch(result, 0, "identity");
        }
    }
    if (result.m_Status == ExperimentStatus::Success)
    {
        RunBudget budget;
        budget.m_MaxSteps = expected.size();
        ExperimentRunner runner(std::move(environment), manifest.m_Seed, budget);
        auto reset = runner.ResetWithSeed(expected.front().m_Replay->m_Seed, stop);
        result.m_Status = reset.m_Status;
        Observation before = std::move(reset.m_Initial);
        std::size_t bytes = 0;
        for (const auto& row : expected)
        {
            if (reset.m_Status != ExperimentStatus::Success)
            {
                break;
            }
            const auto tick = row.m_Index + 1;
            auto step = runner.Step(row.m_Replay->m_RequestedAction, stop);
            if (step.m_Result.m_Status != ExperimentStatus::Success)
            {
                Mismatch(result, tick, "status");
                result.m_Status = step.m_Result.m_Status;
                break;
            }
            auto record = MakeRecord(replayRunId, episodeId, row.m_Index, reset.m_Seed, std::move(before), std::move(step));
            const auto& expectedStep = row.m_Result;
            const auto& actualStep = record.m_Result;
            if (expectedStep.m_DecisionTick != tick || actualStep.m_DecisionTick != tick
                || expectedStep.m_PhysicsTick != actualStep.m_PhysicsTick)
            {
                Mismatch(result, tick, "tick");
            }
            if (expectedStep.m_Terminal != actualStep.m_Terminal || expectedStep.m_Truncated != actualStep.m_Truncated)
            {
                Mismatch(result, tick, "termination");
            }
            CompareValues(row.m_Replay->m_Before.m_Values, record.m_Replay->m_Before.m_Values, "before", tolerance, result, tick);
            CompareValues(row.m_Action.m_Values, record.m_Action.m_Values, "action", tolerance, result, tick);
            CompareValues(expectedStep.m_Observation.m_Values, actualStep.m_Observation.m_Values, "observation", tolerance, result, tick);
            CompareNumber(expectedStep.m_Reward, actualStep.m_Reward, tolerance, result, tick, "reward");
            if (tolerance.m_Bitwise && row.m_Replay->m_StateSummary != record.m_Replay->m_StateSummary)
            {
                Mismatch(result, tick, "stateSummary");
            }
            ++result.m_ComparedSteps;
            const auto recordStatus = detail::ValidateRecord(output, episodeId,
                actual.empty() ? nullptr : &actual.back(), record);
            if (recordStatus != ExperimentStatus::Success)
            {
                result.m_Status = recordStatus;
                break;
            }
            std::string encoded;
            const auto encodedStatus = detail::EncodeRecord(record, encoded);
            if (encodedStatus != ExperimentStatus::Success || encoded.size() > manifest.m_MaxEpisodeBytes - bytes)
            {
                result.m_Status = encodedStatus == ExperimentStatus::Success ? ExperimentStatus::LimitReached : encodedStatus;
                break;
            }
            bytes += encoded.size();
            before = actualStep.m_Observation;
            const bool ended = actualStep.m_Terminal || actualStep.m_Truncated;
            actual.push_back(std::move(record));
            if (ended)
            {
                break;
            }
        }
    }
    report = result;
    return PersistReplay(destination, output, episodeId, actual);
}
}
