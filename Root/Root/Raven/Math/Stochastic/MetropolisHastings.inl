#pragma once
namespace Raven::math::stochastic
{
template <std::floating_point T, std::size_t N>
StochasticResult<MetropolisState<T, N>> MetropolisHastingsStep(const MetropolisState<T, N>& current,
                                                               const MetropolisProposal<T, N>& proposal,
                                                               T candidateLogTarget, T uniform)
{
    if (detail::IsFinite(current.m_State) == false || detail::IsFinite(proposal.m_State) == false ||
        std::isfinite(current.m_LogTarget) == false || std::isfinite(uniform) == false || uniform < 0 || uniform >= 1)
    {
        return {};
    }
    if (std::isfinite(proposal.m_LogForward) == false || std::isnan(proposal.m_LogReverse) ||
        proposal.m_LogReverse == std::numeric_limits<T>::infinity() || std::isnan(candidateLogTarget) ||
        candidateLogTarget == std::numeric_limits<T>::infinity())
    {
        return {StochasticStatus::EvaluationFailure};
    }
    auto next = current;
    next.m_IsAccepted = false;
    // support 外の候補は U=0 でも棄却します。
    if (candidateLogTarget == -std::numeric_limits<T>::infinity() ||
        proposal.m_LogReverse == -std::numeric_limits<T>::infinity())
    {
        return {StochasticStatus::Success, next};
    }
    const long double logRatio = (static_cast<long double>(candidateLogTarget) - current.m_LogTarget) +
                                 (static_cast<long double>(proposal.m_LogReverse) - proposal.m_LogForward);
    if (std::isnan(logRatio))
    {
        return {StochasticStatus::NonFiniteResult};
    }
    if (uniform == 0 || std::log(static_cast<long double>(uniform)) < std::min(0.0L, logRatio))
    {
        next = {proposal.m_State, candidateLogTarget, true};
    }
    return {StochasticStatus::Success, next};
}

template <std::floating_point T, std::size_t N, RandomEngine E, typename TTarget, typename TProposal>
StochasticResult<MetropolisState<T, N>> SampleMetropolisHastings(E& engine, const MetropolisState<T, N>& current,
                                                                 TTarget&& target, TProposal&& propose)
{
    if (detail::IsFinite(current.m_State) == false || std::isfinite(current.m_LogTarget) == false)
    {
        return {};
    }
    const auto candidate = propose(engine, current.m_State);
    if (detail::IsFinite(candidate.m_State) == false)
    {
        return {StochasticStatus::EvaluationFailure};
    }
    const T logTarget = target(candidate.m_State);
    return MetropolisHastingsStep(current, candidate, logTarget, Random01<T>(engine));
}
template <std::floating_point T, std::size_t N, RandomEngine E>
MetropolisProposal<T, N> GaussianRandomWalk(E& engine, const DenseVector<T, N>& current, T deviation)
{
    MetropolisProposal<T, N> result{current, 0, 0};
    if (std::isfinite(deviation) == false || deviation <= 0 || detail::IsFinite(current) == false)
    {
        result.m_LogForward = std::numeric_limits<T>::quiet_NaN();
        return result;
    }
    for (T& x : result.m_State)
    {
        x += SampleNormal<T>(engine, T(0), deviation);
    }
    return result;
}
} // namespace Raven::math::stochastic
