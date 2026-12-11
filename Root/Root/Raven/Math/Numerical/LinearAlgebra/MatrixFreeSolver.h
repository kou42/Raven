#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/DenseIterativeSolver.h"

#include <span>
#include <vector>

namespace Raven::math
{
// 同じ入力には同じ結果を返し、Apply の入出力は別領域です。
template<class TOperator, class T>
concept MatrixFreeOperator = std::floating_point<T> &&
    requires(const TOperator& op, std::span<const T> input, std::span<T> output)
{
    { op.GetSize() } -> std::same_as<std::size_t>;
    { op.Apply(input, output) } -> std::same_as<bool>;
};

enum class MatrixFreeStatus
{
    Converged,
    IterationLimit,
    InvalidInput,
    OperatorFailure,
    PreconditionerFailure,
    Breakdown
};

template<std::floating_point T>
struct MatrixFreeResult
{
    MatrixFreeStatus m_Status = MatrixFreeStatus::InvalidInput;
    T m_RelativeResidual = std::numeric_limits<T>::infinity();
    std::size_t m_Iterations = 0;
};

template<std::floating_point T>
class MatrixFreeJacobi
{
public:
    // SPD の対角成分と同じく、有限な正の値が必要です。
    [[nodiscard]] static std::optional<MatrixFreeJacobi> FromDiagonal(std::span<const T> diagonal);
    [[nodiscard]] bool operator()(std::span<const T> input, std::span<T> output) const;

private:
    std::vector<T> m_InverseDiagonal;
};

// solution の初期値から開始し、最後の有限な反復値を格納します。rhs と solution は別領域です。
// 対称正定値性は呼び出し側の前提です。終了時に真の残差を測り、b=0 では絶対値と比較します。
template<std::floating_point T, MatrixFreeOperator<T> TOperator>
[[nodiscard]] MatrixFreeResult<T> SolveMatrixFreeCG(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const IterativeSolveOptions<T>& options = {});

// preconditioner(r,z) は z に M⁻¹·r を書き、失敗を false で返します。
template<std::floating_point T, MatrixFreeOperator<T> TOperator, class TPreconditioner>
[[nodiscard]] MatrixFreeResult<T> SolveMatrixFreePCG(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const TPreconditioner& preconditioner, const IterativeSolveOptions<T>& options = {});
}

#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.inl"
