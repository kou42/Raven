#pragma once

#include <cstdint>

namespace Raven::experiment
{
struct SeedSequence
{
    static std::uint64_t Episode(std::uint64_t runSeed, std::uint64_t episodeIndex) noexcept;
    static std::uint64_t Worker(std::uint64_t episodeSeed, std::uint64_t workerIndex) noexcept;
};
}
