#pragma once
#include "Raven/Math/Stochastic/WienerProcess.h"
namespace Raven::math::stochastic
{
template <std::floating_point T, std::size_t M> struct BrownianBridgeChildren
{
    WienerIncrement<T, M> m_Left;
    WienerIncrement<T, M> m_Right;
};

template <std::floating_point T, std::size_t M>
[[nodiscard]] StochasticResult<BrownianBridgeChildren<T, M>> BrownianBridgeSplit(
    const WienerIncrement<T, M>& parent, T leftTime, const DenseVector<T, M>& standardNormal);
template <std::floating_point T, std::size_t M, RandomEngine E>
[[nodiscard]] StochasticResult<BrownianBridgeChildren<T, M>> SampleBrownianBridge(E& engine,
                                                                                  const WienerIncrement<T, M>& parent,
                                                                                  T leftTime);
} // namespace Raven::math::stochastic
#include "Raven/Math/Stochastic/BrownianBridge.inl"
