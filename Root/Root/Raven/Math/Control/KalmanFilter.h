#pragma once
#include "Raven/Math/Control/StateSpace.h"

namespace Raven::math::control
{
template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
struct KalmanModel
{
    DiscreteStateSpace<T, N, M, P> Model{};
    DenseMatrix<T, N> Q{};
    DenseMatrix<T, P> R{};
};

template <std::floating_point T, std::size_t N>
struct KalmanState
{
    DenseVector<T, N> Estimate{};
    DenseMatrix<T, N> Covariance{};
};

template <std::floating_point T, std::size_t P>
struct KalmanCorrectionResult
{
    ControlStatus Status = ControlStatus::InvalidInput;
    DenseVector<T, P> Innovation{};
    DenseMatrix<T, P> InnovationCovariance{};
    T NormalizedInnovationSquared = 0;
};

template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
[[nodiscard]] ControlStatus PredictKalman(const KalmanModel<T, N, M, P>& model, KalmanState<T, N>& state, const DenseVector<T, M>& input);
template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
[[nodiscard]] KalmanCorrectionResult<T, P> CorrectKalman(const KalmanModel<T, N, M, P>& model, KalmanState<T, N>& state,
    const std::optional<DenseVector<T, P>>& measurement, const DenseVector<T, M>& input);
}
#include "Raven/Math/Control/KalmanFilter.inl"
