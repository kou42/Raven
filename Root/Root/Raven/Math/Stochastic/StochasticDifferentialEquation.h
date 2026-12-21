#pragma once

#include "Raven/Math/Stochastic/WienerProcess.h"

namespace Raven::math::stochastic
{
// Itô 型 dX = a(t,X)dt + B(t,X)dW。B の行は状態、列は独立 noise 成分です。
template <typename TModel, typename T, std::size_t N, std::size_t M>
concept ItoModel = std::floating_point<T> && N > 0 && M > 0 &&
    requires(const TModel& model, T time, const DenseVector<T, N>& state,
        DenseVector<T, N>& drift, DenseMatrixRect<T, N, M>& diffusion)
{
    { model.EvaluateDrift(time, state, drift) } -> std::same_as<bool>;
    { model.EvaluateDiffusion(time, state, diffusion) } -> std::same_as<bool>;
};

template <std::floating_point T, std::size_t N>
struct StochasticState
{
    T m_Time = 0;
    DenseVector<T, N> m_State{};
};
}
