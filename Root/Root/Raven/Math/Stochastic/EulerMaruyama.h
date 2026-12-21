#pragma once

#include "Raven/Math/Stochastic/StochasticDifferentialEquation.h"

namespace Raven::math::stochastic
{
template <typename TModel, std::floating_point T, std::size_t N, std::size_t M>
requires ItoModel<TModel, T, N, M>
[[nodiscard]] StochasticResult<StochasticState<T, N>> EulerMaruyamaStep(const TModel& model, T time,
    const DenseVector<T, N>& state, const WienerIncrement<T, M>& increment);
}

#include "Raven/Math/Stochastic/EulerMaruyama.inl"
