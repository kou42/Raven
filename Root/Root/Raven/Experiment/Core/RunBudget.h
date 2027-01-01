#pragma once

#include "Raven/Experiment/Contracts/RunManifest.h"

#include <chrono>
#include <limits>

namespace Raven::experiment
{
struct RunBudget
{
    std::uint64_t m_MaxSteps = RunManifest::s_MaxSteps;
    std::uint64_t m_MaxEpisodes = 1;
    std::size_t m_MaxWorkingBytes = std::numeric_limits<std::size_t>::max();
    // 0は時間制限なし。正の値は最初の成功resetからの実時間。
    std::chrono::steady_clock::duration m_Timeout{};
};
}
