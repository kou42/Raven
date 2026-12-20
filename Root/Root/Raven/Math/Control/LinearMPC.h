#pragma once
#include "Raven/Math/Control/DiscreteLQR.h"

namespace Raven::math::control
{
template <std::floating_point T, std::size_t N, std::size_t M>
struct LinearMPCProblem
{
    DenseMatrix<T, N> A{};
    DenseMatrixRect<T, N, M> B{};
    DenseMatrix<T, N> Q{};
    DenseMatrix<T, M> R{};
    DenseMatrix<T, N> TerminalQ{};
    DenseVector<T, N> StateReference{};
    DenseVector<T, M> InputReference{};
    DenseVector<T, M> Lower{};
    DenseVector<T, M> Upper{};
    std::size_t Horizon = 1;
};

template <std::floating_point T, std::size_t N, std::size_t M>
struct LinearMPCWorkspace
{
    std::vector<DenseVector<T, M>> Controls;
    std::vector<DenseVector<T, M>> Trial;
    std::vector<DenseVector<T, M>> Candidate;
    std::vector<DenseVector<T, M>> Gradient;
    std::vector<DenseVector<T, N>> States;
    std::vector<DenseVector<T, N>> TrialStates;
    std::optional<LinearMPCProblem<T, N, M>> PreviousProblem;
};

template <std::floating_point T, std::size_t M>
struct LinearMPCResult
{
    ControlStatus Status = ControlStatus::InvalidInput;
    DenseVector<T, M> FirstControl{};
    T Cost = 0;
    T ProjectedGradientNorm = 0;
    T ConstraintViolation = 0;
    std::size_t Iterations = 0;
    bool IsFeasible = false;
};

template <std::floating_point T, std::size_t N, std::size_t M>
[[nodiscard]] LinearMPCResult<T, M> SolveLinearMPC(const LinearMPCProblem<T, N, M>& problem,
    const DenseVector<T, N>& initial, LinearMPCWorkspace<T, N, M>& workspace,
    std::size_t limit = 1000, T tolerance = std::same_as<T, float> ? T(1e-4) : T(1e-6));
}
#include "Raven/Math/Control/LinearMPC.inl"
