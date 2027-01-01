#include "Raven/Experiment/Core/SeedSequence.h"
#include "Raven/Math/Random/RandomEngine.h"

namespace Raven::experiment
{
std::uint64_t SeedSequence::Episode(std::uint64_t runSeed, std::uint64_t episodeIndex) noexcept
{
    math::SplitMix64 run(runSeed);
    math::SplitMix64 episode(run.NextUInt64() ^ episodeIndex);
    return episode.NextUInt64();
}

std::uint64_t SeedSequence::Worker(std::uint64_t episodeSeed, std::uint64_t workerIndex) noexcept
{
    // エピソード本体とは別の乱数列。worker番号は完了順に依存しない。
    math::SplitMix64 worker(~episodeSeed ^ workerIndex);
    return worker.NextUInt64();
}
}
