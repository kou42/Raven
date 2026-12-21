#pragma once
#include "Raven/Math/Stochastic/CorrelatedNoise.h"
#include "Raven/Math/Stochastic/EulerMaruyama.h"
namespace Raven::math::stochastic
{
template <typename TModel, std::floating_point T, std::size_t N, std::size_t M>
    requires ItoModel<TModel, T, N, M>
[[nodiscard]] StochasticResult<StochasticState<T, N>> CorrelatedEulerMaruyamaStep(
    const TModel& model, T time, const DenseVector<T, N>& state, const CovarianceFactor<T, M>& factor,
    const WienerIncrement<T, M>& independent);
}
#include "Raven/Math/Stochastic/CorrelatedEulerMaruyama.inl"
