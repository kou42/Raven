#pragma once

#include "Raven/AI/Core/PolicyResult.h"
#include "Raven/Experiment/Contracts/Observation.h"

#include <concepts>

namespace Raven::ai
{
// 観測から行動を決める型の要件です。Scene、Window、入力装置には依存しません。
// Evaluateは内部の作業領域や再生位置を更新することがあるため、1つの方策を複数のthreadから同時に呼べません。
template<class TPolicy>
concept Policy = requires(TPolicy& policy, const experiment::Observation& observation)
{
    { policy.Evaluate(observation) } -> std::same_as<PolicyResult>;
};
}
