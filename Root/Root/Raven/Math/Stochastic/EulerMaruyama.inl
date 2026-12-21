#pragma once

namespace Raven::math::stochastic
{
template <typename TModel, std::floating_point T, std::size_t N, std::size_t M>
requires ItoModel<TModel, T, N, M>
StochasticResult<StochasticState<T, N>> EulerMaruyamaStep(const TModel& model, T time,
    const DenseVector<T, N>& state, const WienerIncrement<T, M>& increment)
{
    if (std::isfinite(time) == false || detail::IsFinite(state) == false || detail::IsValidIncrement(increment) == false)
    {
        return {};
    }
    if (increment.m_DeltaTime == 0)
    {
        return {StochasticStatus::Success, {time, state}};
    }
    const T nextTime = time + increment.m_DeltaTime;
    if (std::isfinite(nextTime) == false || nextTime <= time)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    DenseVector<T, N> drift{};
    DenseMatrixRect<T, N, M> diffusion{};
    // Itô の陽的 step なので、どちらの係数も同じ更新前の時刻・状態で評価します。
    if (model.EvaluateDrift(time, state, drift) == false || model.EvaluateDiffusion(time, state, diffusion) == false)
    {
        return {StochasticStatus::EvaluationFailure};
    }
    if (detail::IsFinite(drift) == false || detail::IsFinite(diffusion) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    const auto noise = DenseMultiply(diffusion, increment.m_DeltaW);
    StochasticState<T, N> next{nextTime, {}};
    for (std::size_t i = 0; i < N; ++i)
    {
        next.m_State[i] = state[i] + increment.m_DeltaTime * drift[i] + noise[i];
    }
    if (detail::IsFinite(next.m_State) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, next};
}
}
