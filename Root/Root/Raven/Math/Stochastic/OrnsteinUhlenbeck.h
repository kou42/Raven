#pragma once
#include "Raven/Math/Stochastic/WienerProcess.h"

namespace Raven::math::stochastic
{
template <std::floating_point T>
struct OrnsteinUhlenbeckConfig
{
    T m_Theta = 0;
    T m_Mean = 0;
    T m_Sigma = 0;
};

template <std::floating_point T>
struct OUTransition
{
    T m_Decay = 1;
    T m_OneMinusDecay = 0;
    T m_StandardDeviation = 0;
};

template <std::floating_point T>
[[nodiscard]] StochasticResult<OUTransition<T>> EvaluateOUTransition(const OrnsteinUhlenbeckConfig<T>& config, T deltaTime);

// 厳密 OU の積分 noise は標準正規変数 Z を使います。ΔW と直接同一視しません。
template <std::floating_point T>
[[nodiscard]] StochasticResult<T> StepOrnsteinUhlenbeckExact(const OrnsteinUhlenbeckConfig<T>& config, T current, T deltaTime, T standardNormal);

template <std::floating_point T, RandomEngine E>
[[nodiscard]] StochasticResult<T> SampleOrnsteinUhlenbeckExact(E& engine, const OrnsteinUhlenbeckConfig<T>& config, T current, T deltaTime);

template <std::floating_point T, std::size_t N>
[[nodiscard]] StochasticResult<DenseVector<T, N>> StepOrnsteinUhlenbeckExact(const OrnsteinUhlenbeckConfig<T>& config,
    const DenseVector<T, N>& current, T deltaTime, const DenseVector<T, N>& standardNormal);
}

#include "Raven/Math/Stochastic/OrnsteinUhlenbeck.inl"
