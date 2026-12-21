#pragma once
namespace Raven::math::stochastic
{
template <std::floating_point T, std::size_t M>
StochasticResult<BrownianBridgeChildren<T, M>> BrownianBridgeSplit(const WienerIncrement<T, M>& parent, T leftTime,
                                                                   const DenseVector<T, M>& standardNormal)
{
    const T h = parent.m_DeltaTime;
    if (detail::IsValidIncrement(parent) == false || std::isfinite(leftTime) == false || leftTime < 0 || leftTime > h)
    {
        return {};
    }
    if (leftTime == 0)
    {
        return {StochasticStatus::Success, {{}, parent}};
    }
    if (leftTime == h)
    {
        return {StochasticStatus::Success, {parent, {}}};
    }
    if (detail::IsFinite(standardNormal) == false)
    {
        return {};
    }
    BrownianBridgeChildren<T, M> result{{leftTime, {}}, {h - leftTime, {}}};
    const T ratio = leftTime / h;
    const T deviation = std::sqrt(leftTime) * std::sqrt(result.m_Right.m_DeltaTime / h);
    for (std::size_t i = 0; i < M; ++i)
    {
        // 右側は親から引いて求め、棄却後も同じ Brownian path を維持します。
        result.m_Left.m_DeltaW[i] = ratio * parent.m_DeltaW[i] + deviation * standardNormal[i];
        result.m_Right.m_DeltaW[i] = parent.m_DeltaW[i] - result.m_Left.m_DeltaW[i];
    }
    if (detail::IsFinite(result.m_Left.m_DeltaW) == false || detail::IsFinite(result.m_Right.m_DeltaW) == false)
    {
        return {StochasticStatus::NonFiniteResult};
    }
    return {StochasticStatus::Success, result};
}

template <std::floating_point T, std::size_t M, RandomEngine E>
StochasticResult<BrownianBridgeChildren<T, M>> SampleBrownianBridge(E& engine, const WienerIncrement<T, M>& parent,
                                                                    T leftTime)
{
    if (detail::IsValidIncrement(parent) == false || std::isfinite(leftTime) == false || leftTime < 0 ||
        leftTime > parent.m_DeltaTime)
    {
        return {};
    }
    DenseVector<T, M> z{};
    if (leftTime > 0 && leftTime < parent.m_DeltaTime)
    {
        for (T& value : z)
        {
            value = SampleNormal<T>(engine);
        }
    }
    return BrownianBridgeSplit(parent, leftTime, z);
}
} // namespace Raven::math::stochastic
