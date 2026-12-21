#pragma once

namespace Raven::math::stochastic
{
namespace detail
{
template <std::floating_point T>
StochasticResult<T> ApplyOUTransition(const OUTransition<T>& transition, T targetMean, T current, T standardNormal)
{
    if (std::isfinite(current) == false || std::isfinite(standardNormal) == false)
    {
        return {};
    }
    if (transition.m_OneMinusDecay == 0 && transition.m_StandardDeviation == 0)
    {
        return {StochasticStatus::Success, current};
    }
    // 1-a または a が 1 に丸められる側を避け、小さい寄与を保持します。
    const T mean = transition.m_Decay > T(.5)
        ? std::lerp(current, targetMean, transition.m_OneMinusDecay) : std::lerp(targetMean, current, transition.m_Decay);
    const T next = mean + transition.m_StandardDeviation * standardNormal;
    if (std::isfinite(next) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, next};
}
}

template <std::floating_point T>
StochasticResult<OUTransition<T>> EvaluateOUTransition(const OrnsteinUhlenbeckConfig<T>& config, T deltaTime)
{
    if (std::isfinite(deltaTime) == false || deltaTime < 0 || std::isfinite(config.m_Theta) == false ||
        config.m_Theta < 0 || std::isfinite(config.m_Mean) == false || std::isfinite(config.m_Sigma) == false || config.m_Sigma < 0)
    {
        return {};
    }
    const T scaledTime = config.m_Theta * deltaTime;
    const T decay = std::exp(-scaledTime);
    const T oneMinusDecay = -std::expm1(-scaledTime);
    T integratedVariance = deltaTime;
    if (scaledTime > 0)
    {
        // 小さな θh で 1-exp(-2θh) の桁落ちを防ぎ、極大 θh の積の overflow も避けます。
        if (scaledTime > T(1))
        {
            integratedVariance = (T(.5) / config.m_Theta) * -std::expm1(-T(2) * scaledTime);
        }
        else
        {
            integratedVariance = deltaTime * (-std::expm1(-T(2) * scaledTime) / (T(2) * scaledTime));
        }
    }
    const T deviation = config.m_Sigma * std::sqrt(integratedVariance);
    if (std::isfinite(deviation) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, {decay, oneMinusDecay, deviation}};
}

template <std::floating_point T>
StochasticResult<T> StepOrnsteinUhlenbeckExact(const OrnsteinUhlenbeckConfig<T>& config, T current, T deltaTime, T standardNormal)
{
    if (std::isfinite(current) == false || std::isfinite(standardNormal) == false)
    {
        return {};
    }
    const auto transition = EvaluateOUTransition(config, deltaTime);
    if (transition.m_Status != StochasticStatus::Success)
    {
        return {transition.m_Status};
    }
    return detail::ApplyOUTransition(transition.m_Value, config.m_Mean, current, standardNormal);
}

template <std::floating_point T, RandomEngine E>
StochasticResult<T> SampleOrnsteinUhlenbeckExact(E& engine, const OrnsteinUhlenbeckConfig<T>& config, T current, T deltaTime)
{
    if (std::isfinite(current) == false)
    {
        return {};
    }
    const auto transition = EvaluateOUTransition(config, deltaTime);
    if (transition.m_Status != StochasticStatus::Success)
    {
        return {transition.m_Status};
    }
    T normal = 0;
    if (deltaTime > 0 && config.m_Sigma > 0)
    {
        normal = SampleNormal<T>(engine, T(0), T(1));
    }
    return detail::ApplyOUTransition(transition.m_Value, config.m_Mean, current, normal);
}

template <std::floating_point T, std::size_t N>
StochasticResult<DenseVector<T, N>> StepOrnsteinUhlenbeckExact(const OrnsteinUhlenbeckConfig<T>& config,
    const DenseVector<T, N>& current, T deltaTime, const DenseVector<T, N>& standardNormal)
{
    static_assert(N > 0);
    const auto transition = EvaluateOUTransition(config, deltaTime);
    if (transition.m_Status != StochasticStatus::Success)
    {
        return {transition.m_Status};
    }
    DenseVector<T, N> next{};
    for (std::size_t i = 0; i < N; ++i)
    {
        const auto result = detail::ApplyOUTransition(transition.m_Value, config.m_Mean, current[i], standardNormal[i]);
        if (result.m_Status != StochasticStatus::Success)
        {
            return {result.m_Status};
        }
        next[i] = result.m_Value;
    }
    return {StochasticStatus::Success, next};
}
}
