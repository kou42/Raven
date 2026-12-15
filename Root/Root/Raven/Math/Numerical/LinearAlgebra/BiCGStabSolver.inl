#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace Raven::math
{
template<std::floating_point T>
void BiCGStabWorkspace<T>::Reserve(std::size_t size)
{
    // resize は容量が足りていれば再割当しないため、同じか小さい寸法の再利用では割当が発生しません。
    m_Residual.resize(size);
    m_Shadow.resize(size);
    m_Direction.resize(size);
    m_Product.resize(size);
    m_Stabilizer.resize(size);
    m_Conditioned.resize(size);
}

template<std::floating_point T>
std::size_t BiCGStabWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_Residual.capacity() + m_Shadow.capacity() + m_Direction.capacity() +
        m_Product.capacity() + m_Stabilizer.capacity() + m_Conditioned.capacity();
    return count * sizeof(T);
}

namespace detail
{
template<std::floating_point T>
T BiCGStabDot(std::span<const T> left, std::span<const T> right)
{
    T sum{};
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        sum = std::fma(left[i], right[i], sum);
    }
    return sum;
}

template<std::floating_point T>
struct BiCGStabAccess
{
    template<MatrixFreeOperator<T> TOperator, class TPreconditioner>
    static MatrixFreeResult<T> Solve(
        const TOperator& op, std::span<const T> rhs, std::span<T> solution,
        const TPreconditioner& preconditioner, BiCGStabWorkspace<T>& workspace, const IterativeSolveOptions<T>& options)
    {
        MatrixFreeResult<T> result;
        const std::size_t size = op.GetSize();
        const std::less<const T*> isBefore;
        if (rhs.size() != size || solution.size() != size || detail::IsValidIterativeOptions(options) == false ||
            detail::MatrixFreeFinite(rhs) == false || detail::MatrixFreeFinite<T>(solution) == false ||
            (size > 0 && isBefore(rhs.data(), solution.data() + size) &&
                isBefore(solution.data(), rhs.data() + size)))
        {
            return result;
        }
        const T rhsNorm = detail::MatrixFreeNorm(rhs);
        if (std::isfinite(rhsNorm) == false)
        {
            return result;
        }
        const T scale = rhsNorm == T{} ? T{1} : rhsNorm;
        workspace.Reserve(size);
        const std::span<T> residual(workspace.m_Residual);
        const std::span<T> shadow(workspace.m_Shadow);
        const std::span<T> direction(workspace.m_Direction);
        const std::span<T> product(workspace.m_Product);
        const std::span<T> stabilizer(workspace.m_Stabilizer);
        const std::span<T> conditioned(workspace.m_Conditioned);

        // 真残差 r = b − A·x を residual に計算します。A·x を一旦 residual に書いてから差し引きます。
        const auto measureResidual = [&]()
        {
            if (op.Apply(std::span<const T>(solution), residual) == false || detail::MatrixFreeFinite<T>(residual) == false)
            {
                result.m_Status = MatrixFreeStatus::OperatorFailure;
                result.m_RelativeResidual = std::numeric_limits<T>::infinity();
                return false;
            }
            for (std::size_t i = 0; i < size; ++i)
            {
                residual[i] = rhs[i] - residual[i];
            }
            if (detail::MatrixFreeFinite<T>(residual) == false)
            {
                result.m_Status = MatrixFreeStatus::Breakdown;
                result.m_RelativeResidual = std::numeric_limits<T>::infinity();
                return false;
            }
            result.m_RelativeResidual = detail::MatrixFreeNorm<T>(residual) / scale;
            return true;
        };
        // Breakdown・前処理失敗の後も、最後の有限な反復値の真残差を報告します（GMRES・MatrixFree PCG と同じ扱い）。
        const auto finishWithFailure = [&](MatrixFreeStatus status)
        {
            if (measureResidual() == false)
            {
                return result;
            }
            result.m_Status = result.m_RelativeResidual <= options.m_Tolerance ? MatrixFreeStatus::Converged : status;
            return result;
        };
        // solution ← solution + coefficient·conditioned。更新後が非有限なら solution を書き換えません。
        const auto updateSolution = [&](T coefficient)
        {
            for (std::size_t k = 0; k < size; ++k)
            {
                conditioned[k] = std::fma(coefficient, conditioned[k], solution[k]);
            }
            if (detail::MatrixFreeFinite<T>(conditioned) == false)
            {
                return false;
            }
            std::ranges::copy(conditioned, solution.begin());
            return true;
        };

        if (measureResidual() == false)
        {
            return result;
        }
        if (result.m_RelativeResidual <= options.m_Tolerance)
        {
            result.m_Status = MatrixFreeStatus::Converged;
            return result;
        }
        // 再始動（開始時を含む）では影の残差を現在の真残差にし、探索方向を作り直します。
        bool isRestart = true;
        T previousRho{};
        T alpha{};
        T omega{};
        while (result.m_Iterations < options.m_MaxIterations)
        {
            if (isRestart == true)
            {
                std::ranges::copy(residual, shadow.begin());
            }
            const T rho = BiCGStabDot<T>(shadow, residual);
            if (std::isfinite(rho) == false || rho == T{})
            {
                // 影の残差と残差が直交しました（Lanczos 型の破綻）。
                return finishWithFailure(MatrixFreeStatus::Breakdown);
            }
            if (isRestart == true)
            {
                std::ranges::copy(residual, direction.begin());
            }
            else
            {
                // ω = 0 の場合は前の反復で Breakdown として終了しているため、ここでは ω ≠ 0 です。
                const T beta = (rho / previousRho) * (alpha / omega);
                for (std::size_t k = 0; k < size; ++k)
                {
                    direction[k] = std::fma(beta, std::fma(-omega, product[k], direction[k]), residual[k]);
                }
                if (std::isfinite(beta) == false || detail::MatrixFreeFinite<T>(direction) == false)
                {
                    return finishWithFailure(MatrixFreeStatus::Breakdown);
                }
            }
            isRestart = false;
            // v = A·M⁻¹·p
            if (preconditioner(std::span<const T>(direction), conditioned) == false ||
                detail::MatrixFreeFinite<T>(conditioned) == false)
            {
                return finishWithFailure(MatrixFreeStatus::PreconditionerFailure);
            }
            if (op.Apply(std::span<const T>(conditioned), product) == false || detail::MatrixFreeFinite<T>(product) == false)
            {
                result.m_Status = MatrixFreeStatus::OperatorFailure;
                result.m_RelativeResidual = std::numeric_limits<T>::infinity();
                return result;
            }
            const T sigma = BiCGStabDot<T>(shadow, product);
            alpha = rho / sigma;
            if (std::isfinite(sigma) == false || sigma == T{} || std::isfinite(alpha) == false)
            {
                return finishWithFailure(MatrixFreeStatus::Breakdown);
            }
            // s = r − α·v（residual を上書き）、x ← x + α·p̂。
            for (std::size_t k = 0; k < size; ++k)
            {
                residual[k] = std::fma(-alpha, product[k], residual[k]);
            }
            if (detail::MatrixFreeFinite<T>(residual) == false || updateSolution(alpha) == false)
            {
                return finishWithFailure(MatrixFreeStatus::Breakdown);
            }
            ++result.m_Iterations;
            previousRho = rho;
            // 半ステップで漸化式の残差 s が許容値に達した場合は、安定化ステップを行わずに真残差で確認します。
            if (detail::MatrixFreeNorm<T>(residual) / scale <= options.m_Tolerance)
            {
                if (measureResidual() == false)
                {
                    return result;
                }
                if (result.m_RelativeResidual <= options.m_Tolerance)
                {
                    result.m_Status = MatrixFreeStatus::Converged;
                    return result;
                }
                // 漸化式の残差だけで収束としません。ずれが残る場合は真の残差で再始動します。
                isRestart = true;
                continue;
            }
            // t = A·M⁻¹·s、ω = (t, s) / (t, t)
            if (preconditioner(std::span<const T>(residual), conditioned) == false ||
                detail::MatrixFreeFinite<T>(conditioned) == false)
            {
                return finishWithFailure(MatrixFreeStatus::PreconditionerFailure);
            }
            if (op.Apply(std::span<const T>(conditioned), stabilizer) == false || detail::MatrixFreeFinite<T>(stabilizer) == false)
            {
                result.m_Status = MatrixFreeStatus::OperatorFailure;
                result.m_RelativeResidual = std::numeric_limits<T>::infinity();
                return result;
            }
            const T stabilizerNorm = BiCGStabDot<T>(stabilizer, stabilizer);
            omega = BiCGStabDot<T>(stabilizer, residual) / stabilizerNorm;
            if (std::isfinite(stabilizerNorm) == false || stabilizerNorm == T{} || std::isfinite(omega) == false)
            {
                // s ≠ 0 で A·M⁻¹·s = 0（A·M⁻¹ が特異）です。
                return finishWithFailure(MatrixFreeStatus::Breakdown);
            }
            if (omega == T{})
            {
                // t ⟂ s で安定化ステップが進まず、次の β が ω で割れなくなります（停滞）。x は α ステップまで更新済みです。
                return finishWithFailure(MatrixFreeStatus::Breakdown);
            }
            // x ← x + ω·ŝ、r = s − ω·t。
            if (updateSolution(omega) == false)
            {
                return finishWithFailure(MatrixFreeStatus::Breakdown);
            }
            for (std::size_t k = 0; k < size; ++k)
            {
                residual[k] = std::fma(-omega, stabilizer[k], residual[k]);
            }
            if (detail::MatrixFreeFinite<T>(residual) == false)
            {
                return finishWithFailure(MatrixFreeStatus::Breakdown);
            }
            if (detail::MatrixFreeNorm<T>(residual) / scale <= options.m_Tolerance)
            {
                if (measureResidual() == false)
                {
                    return result;
                }
                if (result.m_RelativeResidual <= options.m_Tolerance)
                {
                    result.m_Status = MatrixFreeStatus::Converged;
                    return result;
                }
                isRestart = true;
            }
        }
        if (measureResidual() == false)
        {
            return result;
        }
        result.m_Status = result.m_RelativeResidual <= options.m_Tolerance ? MatrixFreeStatus::Converged : MatrixFreeStatus::IterationLimit;
        return result;
    }
};
}

template<std::floating_point T, MatrixFreeOperator<T> TOperator>
MatrixFreeResult<T> SolveMatrixFreeBiCGSTAB(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    BiCGStabWorkspace<T>& workspace, const IterativeSolveOptions<T>& options)
{
    return detail::BiCGStabAccess<T>::Solve(op, rhs, solution,
        [](std::span<const T> input, std::span<T> output)
        {
            std::ranges::copy(input, output.begin());
            return true;
        }, workspace, options);
}

template<std::floating_point T, MatrixFreeOperator<T> TOperator, class TPreconditioner>
MatrixFreeResult<T> SolveMatrixFreePreconditionedBiCGSTAB(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const TPreconditioner& preconditioner,
    BiCGStabWorkspace<T>& workspace, const IterativeSolveOptions<T>& options)
{
    return detail::BiCGStabAccess<T>::Solve(op, rhs, solution, preconditioner, workspace, options);
}
}
