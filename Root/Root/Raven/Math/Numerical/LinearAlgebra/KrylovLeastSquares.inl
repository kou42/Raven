#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace Raven::math
{
template<std::floating_point T>
void LsqrWorkspace<T>::Reserve(std::size_t rows, std::size_t columns)
{
    // resize は容量が足りていれば再割当しないため、同じか小さい寸法の再利用では割当が発生しません。
    m_Left.resize(rows);
    m_RowTemporary.resize(rows);
    m_Right.resize(columns);
    m_Direction.resize(columns);
    m_Correction.resize(columns);
    m_ColumnTemporary.resize(columns);
}

template<std::floating_point T>
std::size_t LsqrWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_Left.capacity() + m_RowTemporary.capacity() + m_Right.capacity() +
        m_Direction.capacity() + m_Correction.capacity() + m_ColumnTemporary.capacity();
    return count * sizeof(T);
}

template<std::floating_point T>
void LsmrWorkspace<T>::Reserve(std::size_t rows, std::size_t columns)
{
    m_Left.resize(rows);
    m_RowTemporary.resize(rows);
    m_Right.resize(columns);
    m_Direction.resize(columns);
    m_DirectionBar.resize(columns);
    m_Correction.resize(columns);
    m_ColumnTemporary.resize(columns);
}

template<std::floating_point T>
std::size_t LsmrWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_Left.capacity() + m_RowTemporary.capacity() + m_Right.capacity() +
        m_Direction.capacity() + m_DirectionBar.capacity() + m_Correction.capacity() + m_ColumnTemporary.capacity();
    return count * sizeof(T);
}

namespace detail
{
template<std::floating_point T>
T LeastSquaresDot(std::span<const T> left, std::span<const T> right)
{
    T sum{};
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        sum = std::fma(left[i], right[i], sum);
    }
    return sum;
}

template<std::floating_point T>
T LeastSquaresNorm(std::span<const T> values)
{
    return std::sqrt(LeastSquaresDot<T>(values, values));
}

// 安定な Givens 回転（SOL の sym_ortho）: [c s; −s c]ᵀ·[a; b] = [r; 0] となる c, s, r = ±√(a² + b²) を返します。
// 大きい方の成分で割ってオーバーフローを避け、a = b = 0 では c = s = r = 0 です。
template<std::floating_point T>
struct LeastSquaresRotation
{
    T m_Cosine{};
    T m_Sine{};
    T m_Radius{};
};

template<std::floating_point T>
LeastSquaresRotation<T> SymmetricOrthogonal(T a, T b)
{
    const auto sign = [](T value)
    {
        return value > T{} ? T(1) : (value < T{} ? T(-1) : T{});
    };
    if (b == T{})
    {
        return { sign(a), T{}, std::abs(a) };
    }
    if (a == T{})
    {
        return { T{}, sign(b), std::abs(b) };
    }
    if (std::abs(b) > std::abs(a))
    {
        const T tau = a / b;
        const T sine = sign(b) / std::sqrt(T(1) + tau * tau);
        return { sine * tau, sine, b / sine };
    }
    const T tau = b / a;
    const T cosine = sign(a) / std::sqrt(T(1) + tau * tau);
    return { cosine, cosine * tau, a / cosine };
}

template<std::floating_point T>
struct LeastSquaresAccess
{
    template<class TOperator>
    static bool IsValid(const TOperator& op, std::span<const T> rhs, std::span<const T> solution, const LeastSquaresOptions<T>& options)
    {
        const std::less<const T*> isBefore;
        const auto isTolerance = [](T value)
        {
            return std::isfinite(value) && value >= T{};
        };
        if (rhs.size() != op.GetSize() || solution.size() != op.GetColumnCount() ||
            isTolerance(options.m_OperatorTolerance) == false || isTolerance(options.m_RhsTolerance) == false ||
            isTolerance(options.m_Damping) == false ||
            detail::MatrixFreeFinite(rhs) == false || detail::MatrixFreeFinite(solution) == false)
        {
            return false;
        }
        // rhs と solution が重なると、b − A·x の計算中に x を書き換えてしまうため拒否します。
        return rhs.empty() == true || solution.empty() == true ||
            (isBefore(rhs.data(), solution.data() + solution.size()) && isBefore(solution.data(), rhs.data() + rhs.size())) == false;
    }

    // LSQR / LSMR に共通の、終了時の真の値の計算と判定です。
    // x = x₀ + Δx を columnTemporary に作り、r = b − A·x を rowTemporary に、Aᵀ·r − λ²·Δx を columnTemporary に書きます。
    struct Measurement
    {
        T m_ResidualNorm{};
        T m_NormalResidualNorm{};
        T m_SolutionNorm{};
        T m_CorrectionNorm{};
    };

    template<class TOperator>
    static bool MeasureTrue(const TOperator& op, std::span<const T> rhs, std::span<const T> initial,
        std::span<const T> correction, std::span<T> rowTemporary, std::span<T> columnTemporary, T damping,
        LeastSquaresSolveResult<T>& result, Measurement& measurement)
    {
        for (std::size_t i = 0; i < initial.size(); ++i)
        {
            columnTemporary[i] = initial[i] + correction[i];
        }
        if (detail::MatrixFreeFinite<T>(columnTemporary) == false)
        {
            result.m_Status = MatrixFreeStatus::Breakdown;
            return false;
        }
        measurement.m_SolutionNorm = LeastSquaresNorm<T>(columnTemporary);
        measurement.m_CorrectionNorm = LeastSquaresNorm<T>(correction);
        if (op.Apply(std::span<const T>(columnTemporary), rowTemporary) == false || detail::MatrixFreeFinite<T>(rowTemporary) == false)
        {
            result.m_Status = MatrixFreeStatus::OperatorFailure;
            return false;
        }
        for (std::size_t i = 0; i < rhs.size(); ++i)
        {
            rowTemporary[i] = rhs[i] - rowTemporary[i];
        }
        if (op.ApplyTranspose(std::span<const T>(rowTemporary), columnTemporary) == false || detail::MatrixFreeFinite<T>(columnTemporary) == false)
        {
            result.m_Status = MatrixFreeStatus::OperatorFailure;
            return false;
        }
        const T dampingSquared = damping * damping;
        for (std::size_t i = 0; i < columnTemporary.size(); ++i)
        {
            columnTemporary[i] = std::fma(-dampingSquared, correction[i], columnTemporary[i]);
        }
        measurement.m_ResidualNorm = LeastSquaresNorm<T>(rowTemporary);
        measurement.m_NormalResidualNorm = LeastSquaresNorm<T>(columnTemporary);
        result.m_ResidualNorm = measurement.m_ResidualNorm;
        result.m_NormalResidualNorm = measurement.m_NormalResidualNorm;
        if (std::isfinite(measurement.m_ResidualNorm) == false || std::isfinite(measurement.m_NormalResidualNorm) == false)
        {
            result.m_Status = MatrixFreeStatus::Breakdown;
            return false;
        }
        return true;
    }

    // 真の値で停止条件（LeastSquaresOptions のコメント）を判定し、満たせば result を Converged にします。
    static bool IsConverged(const Measurement& measurement, T rhsScale, T operatorNorm, const LeastSquaresOptions<T>& options,
        LeastSquaresSolveResult<T>& result)
    {
        const T augmentedResidual = std::hypot(measurement.m_ResidualNorm, options.m_Damping * measurement.m_CorrectionNorm);
        const bool isCompatible = augmentedResidual <=
            options.m_RhsTolerance * rhsScale + options.m_OperatorTolerance * operatorNorm * measurement.m_SolutionNorm;
        const bool isLeastSquares = measurement.m_NormalResidualNorm <= options.m_OperatorTolerance * operatorNorm * augmentedResidual;
        if (isCompatible == true || isLeastSquares == true)
        {
            result.m_Status = MatrixFreeStatus::Converged;
            result.m_IsCompatible = isCompatible;
            return true;
        }
        return false;
    }

    // 漸化式の推定値による停止判定（SOL の test1 / test2）。真の値を計算する前の予備判定です。
    static bool IsEstimateConverged(T residualEstimate, T normalEstimate, T correctionNorm, T rhsScale, T operatorNorm,
        const LeastSquaresOptions<T>& options)
    {
        const bool isCompatible = residualEstimate <=
            options.m_RhsTolerance * rhsScale + options.m_OperatorTolerance * operatorNorm * correctionNorm;
        const T denominator = operatorNorm * residualEstimate;
        const bool isLeastSquares = denominator == T{} ? normalEstimate == T{} : normalEstimate <= options.m_OperatorTolerance * denominator;
        return isCompatible == true || isLeastSquares == true;
    }

    // 初期の Golub–Kahan ステップ: β₁·u₁ = b − A·x₀、α₁·v₁ = Aᵀ·u₁。
    template<class TOperator>
    static bool Initialize(const TOperator& op, std::span<const T> rhs, std::span<const T> solution,
        std::span<T> left, std::span<T> right, T& alpha, T& beta, LeastSquaresSolveResult<T>& result)
    {
        if (op.Apply(solution, left) == false || detail::MatrixFreeFinite<T>(left) == false)
        {
            result.m_Status = MatrixFreeStatus::OperatorFailure;
            return false;
        }
        for (std::size_t i = 0; i < rhs.size(); ++i)
        {
            left[i] = rhs[i] - left[i];
        }
        beta = LeastSquaresNorm<T>(left);
        if (std::isfinite(beta) == false)
        {
            result.m_Status = MatrixFreeStatus::Breakdown;
            return false;
        }
        if (beta > T{})
        {
            const T inverse = T(1) / beta;
            for (T& value : left)
            {
                value *= inverse;
            }
        }
        if (op.ApplyTranspose(std::span<const T>(left), right) == false || detail::MatrixFreeFinite<T>(right) == false)
        {
            result.m_Status = MatrixFreeStatus::OperatorFailure;
            return false;
        }
        alpha = LeastSquaresNorm<T>(right);
        if (alpha > T{})
        {
            const T inverse = T(1) / alpha;
            for (T& value : right)
            {
                value *= inverse;
            }
        }
        return std::isfinite(alpha);
    }

    // Golub–Kahan 二重対角化の 1 ステップ: β·u ← A·v − α·u、α·v ← Aᵀ·u − β·v。
    // β = 0（または α = 0）は Krylov 空間が不変になったことを表し、呼出側はこのステップの更新後に終了します。
    template<class TOperator>
    static bool Bidiagonalize(const TOperator& op, std::span<T> left, std::span<T> right, std::span<T> rowTemporary,
        std::span<T> columnTemporary, T& alpha, T& beta, LeastSquaresSolveResult<T>& result)
    {
        if (op.Apply(std::span<const T>(right), rowTemporary) == false || detail::MatrixFreeFinite<T>(rowTemporary) == false)
        {
            result.m_Status = MatrixFreeStatus::OperatorFailure;
            return false;
        }
        for (std::size_t i = 0; i < left.size(); ++i)
        {
            left[i] = std::fma(-alpha, left[i], rowTemporary[i]);
        }
        beta = LeastSquaresNorm<T>(left);
        if (std::isfinite(beta) == false)
        {
            result.m_Status = MatrixFreeStatus::Breakdown;
            return false;
        }
        if (beta == T{})
        {
            return true;
        }
        const T inverseBeta = T(1) / beta;
        for (T& value : left)
        {
            value *= inverseBeta;
        }
        if (op.ApplyTranspose(std::span<const T>(left), columnTemporary) == false || detail::MatrixFreeFinite<T>(columnTemporary) == false)
        {
            result.m_Status = MatrixFreeStatus::OperatorFailure;
            return false;
        }
        for (std::size_t i = 0; i < right.size(); ++i)
        {
            right[i] = std::fma(-beta, right[i], columnTemporary[i]);
        }
        alpha = LeastSquaresNorm<T>(right);
        if (std::isfinite(alpha) == false)
        {
            result.m_Status = MatrixFreeStatus::Breakdown;
            return false;
        }
        if (alpha > T{})
        {
            const T inverseAlpha = T(1) / alpha;
            for (T& value : right)
            {
                value *= inverseAlpha;
            }
        }
        return true;
    }

    // x₀ + Δx を solution に書きます。非有限（オーバーフロー）になる場合は x₀ のままにします。
    static LeastSquaresSolveResult<T> Commit(std::span<T> solution, std::span<const T> correction, const LeastSquaresSolveResult<T>& result)
    {
        for (std::size_t i = 0; i < solution.size(); ++i)
        {
            if (std::isfinite(solution[i] + correction[i]) == false)
            {
                return result;
            }
        }
        for (std::size_t i = 0; i < solution.size(); ++i)
        {
            solution[i] += correction[i];
        }
        return result;
    }

    // 演算子の失敗です。残差は測れないため +Inf を報告し、solution には最後の有限な反復値を書きます。
    static LeastSquaresSolveResult<T> FailOperator(std::span<T> solution, std::span<const T> correction, LeastSquaresSolveResult<T>& result)
    {
        result.m_Status = MatrixFreeStatus::OperatorFailure;
        result.m_ResidualNorm = std::numeric_limits<T>::infinity();
        result.m_NormalResidualNorm = std::numeric_limits<T>::infinity();
        return Commit(solution, correction, result);
    }

    // 終了処理: 真の値を測り、停止条件を満たせば Converged、満たさなければ status にして、x₀ + Δx を solution に書きます。
    template<class TOperator>
    static LeastSquaresSolveResult<T> Finish(const TOperator& op, std::span<const T> rhs, std::span<T> solution,
        std::span<const T> correction, std::span<T> rowTemporary, std::span<T> columnTemporary, T rhsScale, T operatorNorm,
        const LeastSquaresOptions<T>& options, LeastSquaresSolveResult<T>& result, MatrixFreeStatus status)
    {
        Measurement measurement;
        result.m_OperatorNormEstimate = operatorNorm;
        if (MeasureTrue(op, rhs, std::span<const T>(solution), correction, rowTemporary, columnTemporary,
            options.m_Damping, result, measurement) == false)
        {
            if (result.m_Status == MatrixFreeStatus::OperatorFailure)
            {
                return FailOperator(solution, correction, result);
            }
            return Commit(solution, correction, result);
        }
        if (IsConverged(measurement, rhsScale, operatorNorm, options, result) == false)
        {
            result.m_Status = status;
            // 初期の r₀ = 0 / Aᵀ·r₀ = 0 で Converged を指定された場合の適合判定です。
            result.m_IsCompatible = status == MatrixFreeStatus::Converged && measurement.m_ResidualNorm == T{};
        }
        return Commit(solution, correction, result);
    }

    // ---- LSQR（Paige & Saunders 1982。変数名は SOL の lsqr.m / SciPy の lsqr に合わせています）----
    template<class TOperator>
    static LeastSquaresSolveResult<T> SolveLsqr(const TOperator& op, std::span<const T> rhs, std::span<T> solution,
        LsqrWorkspace<T>& workspace, const LeastSquaresOptions<T>& options)
    {
        LeastSquaresSolveResult<T> result;
        if (IsValid(op, rhs, std::span<const T>(solution), options) == false)
        {
            return result;
        }
        const std::size_t columns = op.GetColumnCount();
        workspace.Reserve(op.GetSize(), columns);
        const std::span<T> left(workspace.m_Left);
        const std::span<T> rowTemporary(workspace.m_RowTemporary);
        const std::span<T> right(workspace.m_Right);
        const std::span<T> direction(workspace.m_Direction);
        const std::span<T> correction(workspace.m_Correction);
        const std::span<T> columnTemporary(workspace.m_ColumnTemporary);
        std::ranges::fill(correction, T{});
        const T rhsNorm = LeastSquaresNorm<T>(rhs);
        if (std::isfinite(rhsNorm) == false)
        {
            return result;
        }
        const T rhsScale = rhsNorm == T{} ? T(1) : rhsNorm;
        const T damping = options.m_Damping;
        const T dampingSquared = damping * damping;

        T alpha{};
        T beta{};
        if (Initialize(op, rhs, std::span<const T>(solution), left, right, alpha, beta, result) == false)
        {
            result.m_ResidualNorm = std::numeric_limits<T>::infinity();
            result.m_NormalResidualNorm = std::numeric_limits<T>::infinity();
            if (result.m_Status != MatrixFreeStatus::OperatorFailure)
            {
                result.m_Status = MatrixFreeStatus::Breakdown;
            }
            return result;
        }
        T operatorNorm{};
        if (beta == T{} || alpha == T{})
        {
            // r₀ = 0（x₀ が解）または Aᵀ·r₀ = 0（x₀ が最小二乗解）。反復せずに Converged とし、真の値を報告します。
            // ‖Ā‖ の推定がないため停止条件の式では判定できず、初期ステップの計算値（β = 0 / α = 0）で決めます。
            return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                rhsScale, operatorNorm, options, result, MatrixFreeStatus::Converged);
        }
        std::ranges::copy(right, direction.begin());
        T rhoBar = alpha;
        T phiBar = beta;
        T residualSquaredDamped{};
        T directionNormSquared{};
        while (result.m_Iterations < options.m_MaxIterations)
        {
            if (Bidiagonalize(op, left, right, rowTemporary, columnTemporary, alpha, beta, result) == false)
            {
                if (result.m_Status == MatrixFreeStatus::OperatorFailure)
                {
                    return FailOperator(solution, std::span<const T>(correction), result);
                }
                return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                    rhsScale, operatorNorm, options, result, MatrixFreeStatus::Breakdown);
            }
            const bool isInvariant = beta == T{} || alpha == T{};
            operatorNorm = std::sqrt(operatorNorm * operatorNorm + alpha * alpha + beta * beta + dampingSquared);
            // 減衰項を消す回転（λ = 0 では恒等）。
            T rhoBarDamped = rhoBar;
            T psi{};
            if (damping > T{})
            {
                rhoBarDamped = std::hypot(rhoBar, damping);
                const T cosineDamped = rhoBar / rhoBarDamped;
                const T sineDamped = damping / rhoBarDamped;
                psi = sineDamped * phiBar;
                phiBar = cosineDamped * phiBar;
            }
            // 下二重対角 B_k の β を消す回転。
            const T rho = std::hypot(rhoBarDamped, beta);
            if (std::isfinite(rho) == false || rho == T{})
            {
                return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                    rhsScale, operatorNorm, options, result, MatrixFreeStatus::Breakdown);
            }
            const T cosine = rhoBarDamped / rho;
            const T sine = beta / rho;
            const T theta = sine * alpha;
            rhoBar = -cosine * alpha;
            const T phi = cosine * phiBar;
            phiBar = sine * phiBar;
            const T tau = sine * phi;
            // Δx ← Δx + (φ/ρ)·w、w ← v − (θ/ρ)·w。候補を一時領域に作り、有限なら採用します。
            const T step = phi / rho;
            const T directionScale = -theta / rho;
            T directionSquared{};
            for (std::size_t i = 0; i < columns; ++i)
            {
                columnTemporary[i] = std::fma(step, direction[i], correction[i]);
                directionSquared = std::fma(direction[i], direction[i], directionSquared);
            }
            if (detail::MatrixFreeFinite<T>(columnTemporary) == false || std::isfinite(directionScale) == false)
            {
                return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                    rhsScale, operatorNorm, options, result, MatrixFreeStatus::Breakdown);
            }
            std::ranges::copy(columnTemporary, correction.begin());
            for (std::size_t i = 0; i < columns; ++i)
            {
                direction[i] = std::fma(directionScale, direction[i], right[i]);
            }
            ++result.m_Iterations;
            directionNormSquared += directionSquared / (rho * rho);
            result.m_ConditionEstimate = operatorNorm * std::sqrt(directionNormSquared);
            // ‖r̄‖ ≈ √(φ̄² + Σψ²)、‖Āᵀ·r̄‖ ≈ α·|τ|（SOL の rnorm / arnorm）。
            residualSquaredDamped += psi * psi;
            const T residualEstimate = std::sqrt(phiBar * phiBar + residualSquaredDamped);
            const T normalEstimate = alpha * std::abs(tau);
            if (isInvariant == true)
            {
                return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                    rhsScale, operatorNorm, options, result, MatrixFreeStatus::Breakdown);
            }
            if (IsEstimateConverged(residualEstimate, normalEstimate, LeastSquaresNorm<T>(std::span<const T>(correction)),
                rhsScale, operatorNorm, options) == true)
            {
                // 推定だけで収束とせず、真の値を測ります。満たさなければ、そのまま反復を続けます（Δx と漸化式は変更しません）。
                Measurement measurement;
                if (MeasureTrue(op, rhs, std::span<const T>(solution), std::span<const T>(correction), rowTemporary, columnTemporary,
                    damping, result, measurement) == false)
                {
                    if (result.m_Status == MatrixFreeStatus::OperatorFailure)
                    {
                        return FailOperator(solution, std::span<const T>(correction), result);
                    }
                    return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                        rhsScale, operatorNorm, options, result, MatrixFreeStatus::Breakdown);
                }
                if (IsConverged(measurement, rhsScale, operatorNorm, options, result) == true)
                {
                    result.m_OperatorNormEstimate = operatorNorm;
                    for (std::size_t i = 0; i < columns; ++i)
                    {
                        solution[i] += correction[i];
                    }
                    return result;
                }
            }
        }
        return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
            rhsScale, operatorNorm, options, result, MatrixFreeStatus::IterationLimit);
    }

    // ---- LSMR（Fong & Saunders 2011。変数名は SOL の lsmr.m / SciPy の lsmr に合わせています）----
    template<class TOperator>
    static LeastSquaresSolveResult<T> SolveLsmr(const TOperator& op, std::span<const T> rhs, std::span<T> solution,
        LsmrWorkspace<T>& workspace, const LeastSquaresOptions<T>& options)
    {
        LeastSquaresSolveResult<T> result;
        if (IsValid(op, rhs, std::span<const T>(solution), options) == false)
        {
            return result;
        }
        const std::size_t columns = op.GetColumnCount();
        workspace.Reserve(op.GetSize(), columns);
        const std::span<T> left(workspace.m_Left);
        const std::span<T> rowTemporary(workspace.m_RowTemporary);
        const std::span<T> right(workspace.m_Right);
        const std::span<T> direction(workspace.m_Direction);
        const std::span<T> directionBar(workspace.m_DirectionBar);
        const std::span<T> correction(workspace.m_Correction);
        const std::span<T> columnTemporary(workspace.m_ColumnTemporary);
        std::ranges::fill(correction, T{});
        std::ranges::fill(directionBar, T{});
        const T rhsNorm = LeastSquaresNorm<T>(rhs);
        if (std::isfinite(rhsNorm) == false)
        {
            return result;
        }
        const T rhsScale = rhsNorm == T{} ? T(1) : rhsNorm;
        const T damping = options.m_Damping;

        T alpha{};
        T beta{};
        if (Initialize(op, rhs, std::span<const T>(solution), left, right, alpha, beta, result) == false)
        {
            result.m_ResidualNorm = std::numeric_limits<T>::infinity();
            result.m_NormalResidualNorm = std::numeric_limits<T>::infinity();
            if (result.m_Status != MatrixFreeStatus::OperatorFailure)
            {
                result.m_Status = MatrixFreeStatus::Breakdown;
            }
            return result;
        }
        if (beta == T{} || alpha == T{})
        {
            // LSQR と同じく、x₀ が解または最小二乗解なら反復せずに Converged です。
            return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                rhsScale, T{}, options, result, MatrixFreeStatus::Converged);
        }
        std::ranges::copy(right, direction.begin());
        T zetaBar = alpha * beta;
        T alphaBar = alpha;
        T rho = T(1);
        T rhoBar = T(1);
        T cosineBar = T(1);
        T sineBar{};
        // ‖r̄‖ の推定に使う量。
        T betaDoubleDot = beta;
        T betaDot{};
        T rhoDotOld = T(1);
        T tauTildeOld{};
        T thetaTilde{};
        T zeta{};
        T dampedSum{};
        // ‖A‖ と条件数の推定。
        T operatorNormSquared = alpha * alpha;
        T operatorNorm = std::sqrt(operatorNormSquared);
        T maxRhoBar{};
        T minRhoBar = std::numeric_limits<T>::max();
        while (result.m_Iterations < options.m_MaxIterations)
        {
            if (Bidiagonalize(op, left, right, rowTemporary, columnTemporary, alpha, beta, result) == false)
            {
                if (result.m_Status == MatrixFreeStatus::OperatorFailure)
                {
                    return FailOperator(solution, std::span<const T>(correction), result);
                }
                return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                    rhsScale, operatorNorm, options, result, MatrixFreeStatus::Breakdown);
            }
            const bool isInvariant = beta == T{} || alpha == T{};
            // 減衰項を消す回転 Q̂ と、B_k の β を消す回転 Q。
            const auto dampedRotation = SymmetricOrthogonal(alphaBar, damping);
            const T rhoOld = rho;
            const auto rotation = SymmetricOrthogonal(dampedRotation.m_Radius, beta);
            rho = rotation.m_Radius;
            const T thetaNew = rotation.m_Sine * alpha;
            alphaBar = rotation.m_Cosine * alpha;
            // R_kᵀ を下二重対角にする回転 Q̄。
            const T rhoBarOld = rhoBar;
            const T zetaOld = zeta;
            const T thetaBar = sineBar * rho;
            const T rhoTemporary = cosineBar * rho;
            const auto barRotation = SymmetricOrthogonal(cosineBar * rho, thetaNew);
            cosineBar = barRotation.m_Cosine;
            sineBar = barRotation.m_Sine;
            rhoBar = barRotation.m_Radius;
            zeta = cosineBar * zetaBar;
            zetaBar = -sineBar * zetaBar;
            if (rho == T{} || rhoBar == T{} || std::isfinite(rho * rhoBar) == false)
            {
                return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                    rhsScale, operatorNorm, options, result, MatrixFreeStatus::Breakdown);
            }
            // h̄ ← h − (θ̄·ρ/(ρ_old·ρ̄_old))·h̄、Δx ← Δx + (ζ/(ρ·ρ̄))·h̄、h ← v − (θ_new/ρ)·h。
            const T barScale = -(thetaBar * rho / (rhoOld * rhoBarOld));
            const T step = zeta / (rho * rhoBar);
            const T directionScale = -(thetaNew / rho);
            for (std::size_t i = 0; i < columns; ++i)
            {
                directionBar[i] = std::fma(barScale, directionBar[i], direction[i]);
                columnTemporary[i] = std::fma(step, directionBar[i], correction[i]);
            }
            if (detail::MatrixFreeFinite<T>(columnTemporary) == false || std::isfinite(directionScale) == false)
            {
                return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                    rhsScale, operatorNorm, options, result, MatrixFreeStatus::Breakdown);
            }
            std::ranges::copy(columnTemporary, correction.begin());
            for (std::size_t i = 0; i < columns; ++i)
            {
                direction[i] = std::fma(directionScale, direction[i], right[i]);
            }
            ++result.m_Iterations;
            // ‖r̄‖ の推定（Fong & Saunders §5.3）。
            const T betaAcute = dampedRotation.m_Cosine * betaDoubleDot;
            const T betaCheck = -dampedRotation.m_Sine * betaDoubleDot;
            const T betaHat = rotation.m_Cosine * betaAcute;
            betaDoubleDot = -rotation.m_Sine * betaAcute;
            const T thetaTildeOld = thetaTilde;
            const auto tildeRotation = SymmetricOrthogonal(rhoDotOld, thetaBar);
            thetaTilde = tildeRotation.m_Sine * rhoBar;
            rhoDotOld = tildeRotation.m_Cosine * rhoBar;
            betaDot = -tildeRotation.m_Sine * betaDot + tildeRotation.m_Cosine * betaHat;
            tauTildeOld = (zetaOld - thetaTildeOld * tauTildeOld) / tildeRotation.m_Radius;
            const T tauDot = (zeta - thetaTilde * tauTildeOld) / rhoDotOld;
            dampedSum += betaCheck * betaCheck;
            const T residualEstimate = std::sqrt(dampedSum + (betaDot - tauDot) * (betaDot - tauDot) + betaDoubleDot * betaDoubleDot);
            // ‖A‖_F の推定（減衰は含みません。SOL と同じ）と条件数の推定。
            operatorNormSquared += beta * beta;
            operatorNorm = std::sqrt(operatorNormSquared);
            operatorNormSquared += alpha * alpha;
            maxRhoBar = std::max(maxRhoBar, rhoBarOld);
            if (result.m_Iterations > 1)
            {
                minRhoBar = std::min(minRhoBar, rhoBarOld);
            }
            result.m_ConditionEstimate = std::max(maxRhoBar, rhoTemporary) / std::min(minRhoBar, rhoTemporary);
            const T normalEstimate = std::abs(zetaBar);
            if (isInvariant == true)
            {
                return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                    rhsScale, operatorNorm, options, result, MatrixFreeStatus::Breakdown);
            }
            if (IsEstimateConverged(residualEstimate, normalEstimate, LeastSquaresNorm<T>(std::span<const T>(correction)),
                rhsScale, operatorNorm, options) == true)
            {
                Measurement measurement;
                if (MeasureTrue(op, rhs, std::span<const T>(solution), std::span<const T>(correction), rowTemporary, columnTemporary,
                    damping, result, measurement) == false)
                {
                    if (result.m_Status == MatrixFreeStatus::OperatorFailure)
                    {
                        return FailOperator(solution, std::span<const T>(correction), result);
                    }
                    return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
                        rhsScale, operatorNorm, options, result, MatrixFreeStatus::Breakdown);
                }
                if (IsConverged(measurement, rhsScale, operatorNorm, options, result) == true)
                {
                    result.m_OperatorNormEstimate = operatorNorm;
                    for (std::size_t i = 0; i < columns; ++i)
                    {
                        solution[i] += correction[i];
                    }
                    return result;
                }
            }
        }
        return Finish(op, rhs, solution, std::span<const T>(correction), rowTemporary, columnTemporary,
            rhsScale, operatorNorm, options, result, MatrixFreeStatus::IterationLimit);
    }
};
}

template<std::floating_point T, MatrixFreeTransposeOperator<T> TOperator>
LeastSquaresSolveResult<T> SolveMatrixFreeLSQR(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    LsqrWorkspace<T>& workspace, const LeastSquaresOptions<T>& options)
{
    return detail::LeastSquaresAccess<T>::SolveLsqr(op, rhs, solution, workspace, options);
}

template<std::floating_point T, MatrixFreeTransposeOperator<T> TOperator>
LeastSquaresSolveResult<T> SolveMatrixFreeLSMR(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    LsmrWorkspace<T>& workspace, const LeastSquaresOptions<T>& options)
{
    return detail::LeastSquaresAccess<T>::SolveLsmr(op, rhs, solution, workspace, options);
}
}
