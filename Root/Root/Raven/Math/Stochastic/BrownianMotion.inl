#pragma once

namespace Raven::math::stochastic
{
template <std::floating_point T, std::size_t N>
StochasticResult<DenseVector<T, N>> StepBrownianMotion(const DenseVector<T, N>& state,
    const WienerIncrement<T, N>& increment, const BrownianMotionConfig<T>& config)
{
    if (std::isfinite(config.m_Sigma) == false || config.m_Sigma < 0 ||
        detail::IsFinite(state) == false || detail::IsValidIncrement(increment) == false)
    {
        return {};
    }
    if (increment.m_DeltaTime == 0 || config.m_Sigma == 0)
    {
        return {StochasticStatus::Success, state};
    }
    DenseVector<T, N> next{};
    for (std::size_t i = 0; i < N; ++i)
    {
        next[i] = state[i] + config.m_Sigma * increment.m_DeltaW[i];
    }
    if (detail::IsFinite(next) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, next};
}
}
