#pragma once

#include "Raven/Experiment/Core/ExperimentRunner.h"
#include "Raven/Experiment/Recording/RunStore.h"

#include <span>

namespace Raven::experiment
{
// 完全なエピソードだけを公開する。要求actionは固定tick順、seedはrun seedとepisodeIndexから派生する。
ExperimentStatus RecordCpuEpisode(const RunStore& store, const ExperimentId& episodeId,
    std::unique_ptr<Environment> environment, std::span<const Action> actions, std::uint64_t episodeIndex = 0, std::stop_token stop = {});

// sourceの確定済みエピソードを別のrunディレクトリで検証する。
// 戻り値は処理・保存の成否。比較結果はreportと新しいrunのmanifestに記録する。
ExperimentStatus VerifyReplay(const RunStore& source, const ExperimentId& episodeId,
    const std::filesystem::path& destination, const ExperimentId& replayRunId,
    const ReplayIdentity& identity, std::unique_ptr<Environment> environment,
    const ReplayTolerance& tolerance, ReplayReport& report, std::stop_token stop = {});
}
