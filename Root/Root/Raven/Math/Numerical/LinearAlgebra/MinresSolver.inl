#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>

namespace Raven::math
{
template<std::floating_point T>
void MinresWorkspace<T>::Reserve(std::size_t size)
{
    // resize は容量が足りていれば再割当しないため、同じか小さい寸法の再利用では割当が発生しません。
    m_First.resize(size);
    m_Second.resize(size);
    m_Lanczos.resize(size);
    m_Vector.resize(size);
    m_Update.resize(size);
    m_Previous.resize(size);
}

template<std::floating_point T>
std::size_t MinresWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_First.capacity() + m_Second.capacity() + m_Lanczos.capacity() +
        m_Vector.capacity() + m_Update.capacity() + m_Previous.capacity();
    return count * sizeof(T);
}

namespace detail
{
template<std::floating_point T>
T MinresDot(std::span<const T> left, std::span<const T> right)
{
    T sum{};
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        sum = std::fma(left[i], right[i], sum);
    }
    return sum;
}

template<std::floating_point T>
struct MinresAccess
{
    // 前処理付き Lanczos と、三重対角 T_k の QR 分解を Givens 回転で逐次更新する Paige & Saunders (1975) の MINRES です。
    // 変数名は Paige & Saunders の SYMMLQ/MINRES 論文と、その参照実装（Stanford SOL の minres.m）の記法に合わせています。
    template<MatrixFreeOperator<T> TOperator, class TPreconditioner>
    static MatrixFreeResult<T> Solve(
        const TOperator& op, std::span<const T> rhs, std::span<T> solution,
        const TPreconditioner& preconditioner, MinresWorkspace<T>& workspace, const IterativeSolveOptions<T>& options)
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
        // r₁・r₂・y と w の 2 世代は反復ごとに役割を入れ替えるため、配列を複製せずに span を交換します。
        std::span<T> first(workspace.m_First);
        std::span<T> second(workspace.m_Second);
        std::span<T> lanczos(workspace.m_Lanczos);
        const std::span<T> vector(workspace.m_Vector);
        std::span<T> update(workspace.m_Update);
        std::span<T> previous(workspace.m_Previous);

        // 真残差 r = b − A·x を first に計算します（first は再始動時に r₁ として使い直します）。
        const auto measureResidual = [&]()
        {
            if (op.Apply(std::span<const T>(solution), first) == false || detail::MatrixFreeFinite<T>(first) == false)
            {
                result.m_Status = MatrixFreeStatus::OperatorFailure;
                result.m_RelativeResidual = std::numeric_limits<T>::infinity();
                return false;
            }
            for (std::size_t i = 0; i < size; ++i)
            {
                first[i] = rhs[i] - first[i];
            }
            if (detail::MatrixFreeFinite<T>(first) == false)
            {
                result.m_Status = MatrixFreeStatus::Breakdown;
                result.m_RelativeResidual = std::numeric_limits<T>::infinity();
                return false;
            }
            result.m_RelativeResidual = detail::MatrixFreeNorm<T>(first) / scale;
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
        // y = M⁻¹·r を求め、β = √(rᵀ·y) を返します。前処理の失敗は PreconditionerFailure、
        // rᵀ·y < 0、または r ≠ 0 で rᵀ·y = 0 は M が正定値でないとして Breakdown にします（β = 0 は r = 0 のときだけ）。
        MatrixFreeStatus failure = MatrixFreeStatus::Converged;
        const auto preconditionedNorm = [&](std::span<const T> residual, std::span<T> output, T& beta)
        {
            if (preconditioner(residual, output) == false || detail::MatrixFreeFinite<T>(output) == false)
            {
                failure = MatrixFreeStatus::PreconditionerFailure;
                return false;
            }
            const T squared = MinresDot<T>(residual, std::span<const T>(output));
            const bool isZeroResidual = std::ranges::all_of(residual, [](T value) { return value == T{}; });
            if (std::isfinite(squared) == false || squared < T{} || (squared == T{} && isZeroResidual == false))
            {
                failure = MatrixFreeStatus::Breakdown;
                return false;
            }
            beta = std::sqrt(squared);
            return true;
        };

        if (measureResidual() == false)
        {
            return result;
        }
        while (true)
        {
            if (result.m_RelativeResidual <= options.m_Tolerance)
            {
                result.m_Status = MatrixFreeStatus::Converged;
                return result;
            }
            if (result.m_Iterations >= options.m_MaxIterations)
            {
                result.m_Status = MatrixFreeStatus::IterationLimit;
                return result;
            }
            // (再)始動: r₁ = r₂ = b − A·x、y = M⁻¹·r₁、β₁ = √(r₁ᵀ·y)。
            T beta{};
            if (preconditionedNorm(std::span<const T>(first), lanczos, beta) == false)
            {
                return finishWithFailure(failure);
            }
            std::ranges::copy(first, second.begin());
            std::ranges::fill(update, T{});
            std::ranges::fill(previous, T{});
            const T initialBeta = beta;
            // 2 ノルムの初期残差に対する M⁻¹ ノルムの比で推定を換算します（前処理なしでは推定は 2 ノルムの残差そのもの）。
            const T initialResidual = result.m_RelativeResidual;
            T previousBeta{};
            T delta{};
            T previousEpsilon{};
            T epsilon{};
            T deltaBar{};
            T phiBar = initialBeta;
            T cosine = T(-1);
            T sine{};
            while (result.m_Iterations < options.m_MaxIterations)
            {
                // Lanczos: v = y / β、y = A·v − (β/β_old)·r₁ − (α/β)·r₂。
                const T inverseBeta = T(1) / beta;
                for (std::size_t k = 0; k < size; ++k)
                {
                    vector[k] = lanczos[k] * inverseBeta;
                }
                if (op.Apply(std::span<const T>(vector), lanczos) == false || detail::MatrixFreeFinite<T>(lanczos) == false)
                {
                    result.m_Status = MatrixFreeStatus::OperatorFailure;
                    result.m_RelativeResidual = std::numeric_limits<T>::infinity();
                    return result;
                }
                if (previousBeta != T{})
                {
                    const T ratio = beta / previousBeta;
                    for (std::size_t k = 0; k < size; ++k)
                    {
                        lanczos[k] = std::fma(-ratio, first[k], lanczos[k]);
                    }
                }
                const T alpha = MinresDot<T>(std::span<const T>(vector), std::span<const T>(lanczos));
                const T alphaRatio = alpha / beta;
                for (std::size_t k = 0; k < size; ++k)
                {
                    lanczos[k] = std::fma(-alphaRatio, second[k], lanczos[k]);
                }
                if (std::isfinite(alpha) == false || detail::MatrixFreeFinite<T>(lanczos) == false)
                {
                    return finishWithFailure(MatrixFreeStatus::Breakdown);
                }
                // r₁ ← r₂、r₂ ← y、y ← M⁻¹·r₂（配列は交換するだけで複製しません）。
                std::swap(first, second);
                std::swap(second, lanczos);
                previousBeta = beta;
                if (preconditionedNorm(std::span<const T>(second), lanczos, beta) == false)
                {
                    return finishWithFailure(failure);
                }
                // 前の Givens 回転を T_k の新しい列に適用し、新しい回転で β を消します。
                previousEpsilon = epsilon;
                delta = cosine * deltaBar + sine * alpha;
                const T gammaBar = sine * deltaBar - cosine * alpha;
                epsilon = sine * beta;
                deltaBar = -cosine * beta;
                const T gamma = std::hypot(gammaBar, beta);
                if (std::isfinite(gamma) == false || gamma == T{})
                {
                    // A（前処理付きでは M⁻¹ᐟ²·A·M⁻¹ᐟ²）が Krylov 空間上で特異です。
                    return finishWithFailure(MatrixFreeStatus::Breakdown);
                }
                cosine = gammaBar / gamma;
                sine = beta / gamma;
                const T phi = cosine * phiBar;
                phiBar = sine * phiBar;
                // w_new = (v − ε_old·w₂ − δ·w₁) / γ。最も古い世代の配列に書き、世代を交換します。
                for (std::size_t k = 0; k < size; ++k)
                {
                    previous[k] = (vector[k] - previousEpsilon * previous[k] - delta * update[k]) / gamma;
                }
                std::swap(previous, update);
                // x ← x + φ·w。更新後が非有限なら solution を書き換えず、最後の有限な反復値を残します。
                for (std::size_t k = 0; k < size; ++k)
                {
                    vector[k] = std::fma(phi, update[k], solution[k]);
                }
                ++result.m_Iterations;
                if (detail::MatrixFreeFinite<T>(std::span<const T>(vector)) == false)
                {
                    return finishWithFailure(MatrixFreeStatus::Breakdown);
                }
                std::ranges::copy(vector, solution.begin());
                // |φ̄| は M⁻¹ ノルムの残差です。β = 0 では Krylov 空間が不変になり、厳密算術では解に達しています。
                const T estimate = initialBeta == T{} ? T{} : initialResidual * (std::abs(phiBar) / initialBeta);
                if (estimate <= options.m_Tolerance || beta == T{})
                {
                    break;
                }
            }
            // 推定の到達・β = 0・反復上限のいずれでも真残差を測り直し、外側のループで判定します。
            // 推定だけで収束とせず、ずれが残る場合は現在の x から再始動します。
            if (measureResidual() == false)
            {
                return result;
            }
        }
    }
};
}

template<std::floating_point T, MatrixFreeOperator<T> TOperator>
MatrixFreeResult<T> SolveMatrixFreeMINRES(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    MinresWorkspace<T>& workspace, const IterativeSolveOptions<T>& options)
{
    return detail::MinresAccess<T>::Solve(op, rhs, solution,
        [](std::span<const T> input, std::span<T> output)
        {
            std::ranges::copy(input, output.begin());
            return true;
        }, workspace, options);
}

template<std::floating_point T, MatrixFreeOperator<T> TOperator, class TPreconditioner>
MatrixFreeResult<T> SolveMatrixFreePreconditionedMINRES(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const TPreconditioner& preconditioner,
    MinresWorkspace<T>& workspace, const IterativeSolveOptions<T>& options)
{
    return detail::MinresAccess<T>::Solve(op, rhs, solution, preconditioner, workspace, options);
}
}
