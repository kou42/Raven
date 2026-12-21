#pragma once
#include "Raven/Math/Stochastic/WienerProcess.h"

namespace Raven::math::stochastic
{
template <std::floating_point T>
struct BrownianMotionConfig
{
    T m_Sigma = 0;
};

template <std::floating_point T, std::size_t N>
[[nodiscard]] StochasticResult<DenseVector<T, N>> StepBrownianMotion(const DenseVector<T, N>& state,
    const WienerIncrement<T, N>& increment, const BrownianMotionConfig<T>& config);
}

#include "Raven/Math/Stochastic/BrownianMotion.inl"
