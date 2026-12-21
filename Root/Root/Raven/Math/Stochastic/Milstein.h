#pragma once
#include "Raven/Math/Stochastic/StochasticDifferentialEquation.h"

namespace Raven::math::stochastic
{
template <typename TModel, std::floating_point T>
    requires ItoModel<TModel, T, 1, 1> &&
             requires(const TModel& model, T time, const DenseVector<T, 1>& state, T& derivative) {
                 { model.EvaluateDiffusionDerivative(time, state, derivative) } -> std::same_as<bool>;
             }
[[nodiscard]] StochasticResult<StochasticState<T, 1>> ScalarMilsteinStep(const TModel& model, T time,
                                                                         const DenseVector<T, 1>& state,
                                                                         const WienerIncrement<T, 1>& increment);
} // namespace Raven::math::stochastic

#include "Raven/Math/Stochastic/Milstein.inl"
