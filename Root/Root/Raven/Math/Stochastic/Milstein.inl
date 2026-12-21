#pragma once
namespace Raven::math::stochastic
{
template <typename TModel, std::floating_point T>
    requires ItoModel<TModel, T, 1, 1> &&
             requires(const TModel& model, T time, const DenseVector<T, 1>& state, T& derivative) {
                 { model.EvaluateDiffusionDerivative(time, state, derivative) } -> std::same_as<bool>;
             }
StochasticResult<StochasticState<T, 1>> ScalarMilsteinStep(const TModel& model, T time, const DenseVector<T, 1>& state,
                                                           const WienerIncrement<T, 1>& increment)
{
    if (std::isfinite(time) == false || detail::IsFinite(state) == false ||
        detail::IsValidIncrement(increment) == false)
    {
        return {};
    }
    const T h = increment.m_DeltaTime;
    if (h == 0)
    {
        return {StochasticStatus::Success, {time, state}};
    }
    const T nextTime = time + h;
    if (std::isfinite(nextTime) == false || nextTime <= time)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    DenseVector<T, 1> drift{};
    DenseMatrix<T, 1> diffusion{};
    T derivative = 0;
    if (model.EvaluateDrift(time, state, drift) == false || model.EvaluateDiffusion(time, state, diffusion) == false ||
        model.EvaluateDiffusionDerivative(time, state, derivative) == false)
    {
        return {StochasticStatus::EvaluationFailure};
    }
    if (detail::IsFinite(drift) == false || detail::IsFinite(diffusion) == false || std::isfinite(derivative) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    const T dw = increment.m_DeltaW[0];
    const T b = diffusion[0][0];
    // 加法 noise の場合は不要な二乗を避け、EM と同じ更新を使用します。
    const T correction = b == 0 || derivative == 0 ? T(0) : T(.5) * b * derivative * (dw * dw - h);
    const T value = state[0] + h * drift[0] + b * dw + correction;
    if (std::isfinite(value) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, {nextTime, {value}}};
}
} // namespace Raven::math::stochastic
