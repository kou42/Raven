#pragma once
namespace Raven::math
{
namespace detail
{
// Jᵀr の∞ノルムを返します。
template<std::floating_point T, std::size_t M, std::size_t N>
T LeastSquaresGradientNorm(const DenseMatrixRect<T, M, N>& jacobian, const DenseVector<T, M>& residual)
{
    const DenseVector<T, N> gradient = DenseMultiply(DenseTranspose(jacobian), residual);
    T norm = 0;
    for (T value : gradient)
    {
        if (std::isfinite(value) == false)
        {
            return std::numeric_limits<T>::quiet_NaN();
        }
        norm = std::max(norm, std::abs(value));
    }
    return norm;
}

// 更新量が十分小さいかを判定します。
template<std::floating_point T, std::size_t N>
bool IsSmallStep(const DenseVector<T, N>& step, const DenseVector<T, N>& x, T tolerance)
{
    return DenseNorm2(step) <= tolerance * (DenseNorm2(x) + tolerance);
}
}

template<class R, class JR, std::floating_point T, std::size_t N>
requires (JacobianRowCount<R, T, N> >= N)
NonlinearLeastSquaresResult<T, N> GaussNewton(R&& residual, JR&& residualJacobian, const DenseVector<T, N>& x, T tolerance, std::size_t limit)
{
    constexpr std::size_t M = JacobianRowCount<R, T, N>;
    constexpr int MaxHalvings = 30;
    NonlinearLeastSquaresResult<T, N> result;
    result.m_Value = x;
    if (tolerance < 0 || std::isfinite(tolerance) == false || detail::IsFiniteVector(x) == false)
    {
        result.m_Status = IterativeStatus::InvalidArgument;
        return result;
    }
    DenseVector<T, M> r = residual(x);
    ++result.m_Evaluations;
    result.m_ResidualNorm = DenseNorm2(r);
    while (true)
    {
        const DenseMatrixRect<T, M, N> jacobian = residualJacobian(result.m_Value);
        result.m_GradientNorm = detail::LeastSquaresGradientNorm(jacobian, r);
        if (std::isfinite(result.m_ResidualNorm) == false || std::isfinite(result.m_GradientNorm) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        if (result.m_GradientNorm <= tolerance)
        {
            result.m_Status = IterativeStatus::Converged;
            return result;
        }
        if (result.m_Iterations >= limit)
        {
            result.m_Status = IterativeStatus::MaxIterations;
            return result;
        }
        const std::optional<LeastSquaresResult<T, N>> solution = LeastSquares(jacobian, detail::Negate(r));
        if (solution.has_value() == false || detail::IsFiniteVector(solution->m_Solution) == false)
        {
            result.m_Status = IterativeStatus::SingularMatrix;
            return result;
        }
        const DenseVector<T, N>& step = solution->m_Solution;
        T scale = 1;
        bool isAccepted = false;
        DenseVector<T, N> candidate{};
        DenseVector<T, M> candidateResidual{};
        T candidateNorm = 0;
        for (int halving = 0; halving <= MaxHalvings; ++halving)
        {
            candidate = detail::AddScaled(result.m_Value, scale, step);
            candidateResidual = residual(candidate);
            ++result.m_Evaluations;
            candidateNorm = DenseNorm2(candidateResidual);
            if (std::isfinite(candidateNorm) == true && candidateNorm < result.m_ResidualNorm)
            {
                isAccepted = true;
                break;
            }
            scale *= T(0.5);
        }
        ++result.m_Iterations;
        if (isAccepted == false)
        {
            // 減少しない場合、Gauss-Newton 方向で既に停留している（更新量が丸め誤差程度）なら収束とみなします。
            if (detail::IsSmallStep(step, result.m_Value, tolerance) == true)
            {
                result.m_Status = IterativeStatus::Converged;
                return result;
            }
            result.m_Status = IterativeStatus::LineSearchFailed;
            return result;
        }
        const DenseVector<T, N> applied = detail::AddScaled(candidate, T(-1), result.m_Value);
        result.m_Value = candidate;
        r = candidateResidual;
        result.m_ResidualNorm = candidateNorm;
        if (detail::IsSmallStep(applied, result.m_Value, tolerance) == true)
        {
            result.m_GradientNorm = detail::LeastSquaresGradientNorm(residualJacobian(result.m_Value), r);
            result.m_Status = IterativeStatus::Converged;
            return result;
        }
    }
}

template<class R, class JR, std::floating_point T, std::size_t N>
NonlinearLeastSquaresResult<T, N> LevenbergMarquardt(R&& residual, JR&& residualJacobian, const DenseVector<T, N>& x, T tolerance, std::size_t limit, T initialDamping)
{
    constexpr std::size_t M = JacobianRowCount<R, T, N>;
    NonlinearLeastSquaresResult<T, N> result;
    result.m_Value = x;
    if (tolerance < 0 || std::isfinite(tolerance) == false || initialDamping <= 0 || std::isfinite(initialDamping) == false || detail::IsFiniteVector(x) == false)
    {
        result.m_Status = IterativeStatus::InvalidArgument;
        return result;
    }
    DenseVector<T, M> r = residual(x);
    ++result.m_Evaluations;
    result.m_ResidualNorm = DenseNorm2(r);
    DenseMatrixRect<T, M, N> jacobian = residualJacobian(x);
    T mu = -1;
    T nu = 2;
    while (true)
    {
        const DenseVector<T, N> gradient = DenseMultiply(DenseTranspose(jacobian), r);
        result.m_GradientNorm = detail::LeastSquaresGradientNorm(jacobian, r);
        if (std::isfinite(result.m_ResidualNorm) == false || std::isfinite(result.m_GradientNorm) == false || detail::IsFiniteMatrix(jacobian) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        if (result.m_GradientNorm <= tolerance)
        {
            result.m_Status = IterativeStatus::Converged;
            return result;
        }
        DenseMatrix<T, N> normal = DenseMultiply(DenseTranspose(jacobian), jacobian);
        T maxDiagonal = 0;
        for (std::size_t i = 0; i < N; ++i)
        {
            for (std::size_t j = i + 1; j < N; ++j)
            {
                const T average = T(0.5) * (normal[i][j] + normal[j][i]);
                normal[i][j] = average;
                normal[j][i] = average;
            }
            maxDiagonal = std::max(maxDiagonal, normal[i][i]);
        }
        if (mu < 0)
        {
            // J が全成分0でも μ > 0 を保つため、最小値を1·initialDamping とします。
            mu = initialDamping * std::max(maxDiagonal, T(1));
        }
        // 受理されるか反復上限に達するまで μ を調整して試行します。
        while (true)
        {
            if (result.m_Iterations >= limit)
            {
                result.m_Status = IterativeStatus::MaxIterations;
                return result;
            }
            ++result.m_Iterations;
            DenseMatrix<T, N> damped = normal;
            for (std::size_t i = 0; i < N; ++i)
            {
                damped[i][i] += mu;
            }
            const std::optional<DenseMatrix<T, N>> factor = Cholesky(damped);
            std::optional<DenseVector<T, N>> step;
            if (factor.has_value() == true)
            {
                step = CholeskySolve(*factor, detail::Negate(gradient));
            }
            if (step.has_value() == false || detail::IsFiniteVector(*step) == false)
            {
                // 丸め誤差で Cholesky が失敗した場合は減衰を強めて再試行します。
                mu *= nu;
                nu *= 2;
                continue;
            }
            if (detail::IsSmallStep(*step, result.m_Value, tolerance) == true)
            {
                result.m_Status = IterativeStatus::Converged;
                return result;
            }
            const DenseVector<T, N> candidate = detail::AddScaled(result.m_Value, T(1), *step);
            const DenseVector<T, M> candidateResidual = residual(candidate);
            ++result.m_Evaluations;
            const T candidateNorm = DenseNorm2(candidateResidual);
            // 予測減少量 L(0) - L(h) = ½hᵀ(μh - g) は μ > 0 と h ≠ 0 で正です。
            const T predicted = T(0.5) * (mu * DenseDot(*step, *step) - DenseDot(*step, gradient));
            const T actual = T(0.5) * (result.m_ResidualNorm - candidateNorm) * (result.m_ResidualNorm + candidateNorm);
            const T ratio = actual / predicted;
            if (std::isfinite(candidateNorm) == true && std::isfinite(ratio) == true && ratio > 0)
            {
                result.m_Value = candidate;
                r = candidateResidual;
                result.m_ResidualNorm = candidateNorm;
                jacobian = residualJacobian(candidate);
                const T factorRatio = T(2) * ratio - T(1);
                mu *= std::max(T(1) / T(3), T(1) - factorRatio * factorRatio * factorRatio);
                nu = 2;
                break;
            }
            mu *= nu;
            nu *= 2;
            if (std::isfinite(mu) == false)
            {
                result.m_Status = IterativeStatus::LineSearchFailed;
                return result;
            }
        }
    }
}
}
