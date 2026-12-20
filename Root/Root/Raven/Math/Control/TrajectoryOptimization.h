#pragma once
#include "Raven/Math/Control/StateSpace.h"
#include <vector>
#include <new>

namespace Raven::math::control
{
enum class TrajectoryMethod { ILQR, DDP };
template <std::floating_point T, std::size_t N, std::size_t M>
struct TrajectoryDerivatives
{
    DenseMatrixRect<T, N, N> Fx{};
    DenseMatrixRect<T, N, M> Fu{};
    DenseVector<T, N> Lx{};
    DenseVector<T, M> Lu{};
    DenseMatrix<T, N> Lxx{};
    DenseMatrix<T, M> Luu{};
    DenseMatrixRect<T, M, N> Lux{};
    std::array<DenseMatrix<T, N>, N> Fxx{};
    std::array<DenseMatrix<T, M>, N> Fuu{};
    std::array<DenseMatrixRect<T, M, N>, N> Fux{};
};

template <std::floating_point T>
struct TrajectoryOptimizationResult
{
    ControlStatus Status = ControlStatus::InvalidInput;
    T Cost = 0;
    T GradientNorm = 0;
    std::size_t Iterations = 0;
    std::size_t AcceptedSteps = 0;
    std::size_t RolloutEvaluations = 0;
    std::size_t DerivativeEvaluations = 0;
    T Regularization = 0;
};

template <std::floating_point T, std::size_t N, std::size_t M>
struct TrajectoryOptimizationWorkspace
{
    std::vector<DenseVector<T, N>> States;
    std::vector<DenseVector<T, M>> Controls;
    std::vector<DenseVector<T, N>> TrialStates;
    std::vector<DenseVector<T, M>> TrialControls;
    std::vector<TrajectoryDerivatives<T, N, M>> Derivatives;
    std::vector<DenseVector<T, M>> Feedforward;
    std::vector<DenseMatrixRect<T, M, N>> Feedback;
};

// Model は Step、StageCost、TerminalCost、Derivatives、TerminalDerivatives を同期評価します。
// workspace の Controls に初期入力列を渡し、受理された軌道だけを確定します。
template <TrajectoryMethod Method, typename Model, std::floating_point T, std::size_t N, std::size_t M>
[[nodiscard]] TrajectoryOptimizationResult<T> OptimizeTrajectory(const Model& model, const DenseVector<T, N>& initial,
    TrajectoryOptimizationWorkspace<T, N, M>& workspace, std::size_t maximumIterations = 100, T tolerance = T(1e-6));
}
#include "Raven/Math/Control/TrajectoryOptimization.inl"
