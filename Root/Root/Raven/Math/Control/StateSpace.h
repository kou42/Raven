#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseEigen.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseSVD.h"

namespace Raven::math::control
{
enum class ControlStatus { Success, InvalidInput, NumericalFailure, IterationLimit, EvaluationFailure, LineSearchFailed, MissingMeasurement };
enum class StabilityStatus { Stable, NotSchurStable, Indeterminate };

template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
struct ContinuousStateSpace
{
    static_assert(N > 0 && M > 0 && P > 0);
    DenseMatrix<T, N> A{};
    DenseMatrixRect<T, N, M> B{};
    DenseMatrixRect<T, P, N> C{};
    DenseMatrixRect<T, P, M> D{};
};

template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
struct DiscreteStateSpace
{
    static_assert(N > 0 && M > 0 && P > 0);
    DenseMatrix<T, N> A{};
    DenseMatrixRect<T, N, M> B{};
    DenseMatrixRect<T, P, N> C{};
    DenseMatrixRect<T, P, M> D{};
};

template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
[[nodiscard]] std::optional<DiscreteStateSpace<T, N, M, P>> DiscretizeEuler(const ContinuousStateSpace<T, N, M, P>& model, T h);
template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
[[nodiscard]] std::optional<DiscreteStateSpace<T, N, M, P>> DiscretizeZOH(const ContinuousStateSpace<T, N, M, P>& model, T h);
template <typename Model, std::floating_point T, std::size_t N, std::size_t M>
[[nodiscard]] std::optional<DenseVector<T, N>> EvaluateState(const Model& model, const DenseVector<T, N>& state, const DenseVector<T, M>& input);
template <typename Model, std::floating_point T, std::size_t N, std::size_t M>
[[nodiscard]] auto Observe(const Model& model, const DenseVector<T, N>& state, const DenseVector<T, M>& input);

template <std::floating_point T>
struct ControlRankResult
{
    std::size_t Rank = 0;
    T MaximumSingularValue = 0;
    T Threshold = 0;
};
template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
[[nodiscard]] std::optional<ControlRankResult<T>> Controllability(const DiscreteStateSpace<T, N, M, P>& model, T threshold = -1);
template <std::floating_point T, std::size_t N, std::size_t M, std::size_t P>
[[nodiscard]] std::optional<ControlRankResult<T>> Observability(const DiscreteStateSpace<T, N, M, P>& model, T threshold = -1);
template <std::floating_point T, std::size_t N>
[[nodiscard]] StabilityStatus CheckSchurStability(const DenseMatrix<T, N>& a);

namespace detail
{
template <std::floating_point T, std::size_t N> bool IsFinite(const DenseVector<T, N>& a);
template <std::floating_point T, std::size_t R, std::size_t C> bool IsFinite(const DenseMatrixRect<T, R, C>& a);
template <typename TArray> TArray Add(const TArray& a, const TArray& b);
template <typename TArray> TArray Subtract(const TArray& a, const TArray& b);
template <typename TArray, std::floating_point T> TArray Scale(const TArray& a, T factor);
template <std::floating_point T, std::size_t N> DenseMatrix<T, N> Symmetric(const DenseMatrix<T, N>& a);
template <std::floating_point T, std::size_t N> bool ValidateSymmetric(const DenseMatrix<T, N>& a, bool positiveDefinite);
template <std::floating_point T, std::size_t N, std::size_t C> std::optional<DenseMatrixRect<T, N, C>> SolveSPD(const DenseMatrix<T, N>& a, const DenseMatrixRect<T, N, C>& b);
}
}

#include "Raven/Math/Control/StateSpace.inl"
