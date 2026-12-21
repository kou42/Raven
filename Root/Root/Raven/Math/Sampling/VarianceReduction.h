#pragma once
#include "Raven/Math/Random/RandomDistribution.h"
#include <numeric>
#include "Raven/Math/Stochastic/WienerProcess.h"
#include "Raven/Math/Statistics/RunningStatistics.h"
namespace Raven::math
{
template <std::floating_point T> struct VarianceReductionResult
{
    T m_Value = 0;
    std::optional<T> m_StandardError;
    T m_EffectiveSampleSize = 0;
    T m_MaxRelativeWeight = 0;
    T m_ControlCoefficient = 0;
    std::size_t m_EvaluationCount = 0;
};
template <std::floating_point T> struct WeightedSample
{
    T m_Integrand = 0;
    T m_LogTarget = 0;
    T m_LogProposal = 0;
};
template <std::floating_point T, RandomEngine E, typename TSample>
[[nodiscard]] stochastic::StochasticResult<VarianceReductionResult<T>> StrictImportanceSampling(E& engine,
                                                                                                std::size_t count,
                                                                                                TSample&& sample);
template <std::floating_point T, RandomEngine E, typename TFunction>
[[nodiscard]] stochastic::StochasticResult<VarianceReductionResult<T>> AntitheticUniform(E& engine, std::size_t pairs,
                                                                                         TFunction&& function);
template <std::floating_point T, RandomEngine E, RandomEngine EMain, typename TFunction, typename TControl>
[[nodiscard]] stochastic::StochasticResult<VarianceReductionResult<T>> ControlVariateUniform(
    E& pilotEngine, EMain& mainEngine, std::size_t pilotCount, std::size_t count, T expectedControl,
    TFunction&& function, TControl&& control);
} // namespace Raven::math
#include "Raven/Math/Sampling/VarianceReduction.inl"
