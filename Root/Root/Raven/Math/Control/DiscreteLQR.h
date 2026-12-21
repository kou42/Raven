#pragma once

#include "Raven/Math/Control/StateSpace.h"
#include <vector>
#include <new>

namespace Raven::math::control
{
template <std::floating_point T, std::size_t N, std::size_t M>
struct LQRResult
{
    ControlStatus Status = ControlStatus::InvalidInput;
    DenseMatrix<T, N> CostMatrix{};
    DenseMatrixRect<T, M, N> Gain{};
    T Residual = 0;
    std::size_t Iterations = 0;
};

template <std::floating_point T, std::size_t N, std::size_t M>
struct FiniteLQRResult
{
    ControlStatus Status = ControlStatus::InvalidInput;
    std::vector<DenseMatrix<T, N>> CostMatrices;
    std::vector<DenseMatrixRect<T, M, N>> Gains;
};

template <std::floating_point T, std::size_t N, std::size_t M>
[[nodiscard]] FiniteLQRResult<T, N, M> FiniteHorizonLQR(const DenseMatrix<T, N>& a, const DenseMatrixRect<T, N, M>& b,
    const DenseMatrix<T, N>& q, const DenseMatrix<T, M>& r, const DenseMatrix<T, N>& terminal, std::size_t horizon);

template <std::floating_point T, std::size_t N, std::size_t M>
[[nodiscard]] LQRResult<T, N, M> InfiniteHorizonLQR(const DenseMatrix<T, N>& a, const DenseMatrixRect<T, N, M>& b,
    const DenseMatrix<T, N>& q, const DenseMatrix<T, M>& r, std::size_t limit = 10000);

template <std::floating_point T, std::size_t N, std::size_t M>
[[nodiscard]] DenseVector<T, M> EvaluateLQRFeedback(const DenseMatrixRect<T, M, N>& gain, const DenseVector<T, N>& error);
}

#include "Raven/Math/Control/DiscreteLQR.inl"
