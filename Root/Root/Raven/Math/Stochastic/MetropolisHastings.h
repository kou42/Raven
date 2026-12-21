#pragma once
#include "Raven/Math/Stochastic/WienerProcess.h"
namespace Raven::math::stochastic
{
template <std::floating_point T, std::size_t N> struct MetropolisProposal
{
    DenseVector<T, N> m_State{};
    T m_LogForward = 0;
    T m_LogReverse = 0;
};
template <std::floating_point T, std::size_t N> struct MetropolisState
{
    DenseVector<T, N> m_State{};
    T m_LogTarget = 0;
    bool m_IsAccepted = false;
};

template <std::floating_point T, std::size_t N>
[[nodiscard]] StochasticResult<MetropolisState<T, N>> MetropolisHastingsStep(const MetropolisState<T, N>& current,
                                                                             const MetropolisProposal<T, N>& proposal,
                                                                             T candidateLogTarget, T uniform);
template <std::floating_point T, std::size_t N, RandomEngine E, typename TTarget, typename TProposal>
[[nodiscard]] StochasticResult<MetropolisState<T, N>> SampleMetropolisHastings(E& engine,
                                                                               const MetropolisState<T, N>& current,
                                                                               TTarget&& target, TProposal&& propose);
template <std::floating_point T, std::size_t N, RandomEngine E>
[[nodiscard]] MetropolisProposal<T, N> GaussianRandomWalk(E& engine, const DenseVector<T, N>& current, T deviation);
} // namespace Raven::math::stochastic
#include "Raven/Math/Stochastic/MetropolisHastings.inl"
