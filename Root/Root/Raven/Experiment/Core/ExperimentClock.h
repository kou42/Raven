#pragma once

#include <cstdint>

namespace Raven::experiment
{
// 純CPU環境では1 decisionにつき1 physics tickを確定する。
struct ExperimentClock
{
    std::uint64_t m_DecisionTick = 0;
    std::uint64_t m_PhysicsTick = 0;
};
}
