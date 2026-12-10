#pragma once
namespace Raven::math
{
template<std::size_t M, class C, class JC, std::floating_point T, std::size_t N>
requires (M >= 1 && M <= N)
ConstraintProjectionResult<T, N> ProjectOntoConstraints(C&& constraint, JC&& constraintJacobian, const DenseVector<T, N>& x, T tolerance, std::size_t limit)
{
    ConstraintProjectionResult<T, N> result;
    result.m_Value = x;
    if (tolerance < 0 || std::isfinite(tolerance) == false || detail::IsFiniteVector(x) == false)
    {
        result.m_Status = IterativeStatus::InvalidArgument;
        return result;
    }
    while (true)
    {
        const DenseVector<T, M> value = constraint(result.m_Value);
        result.m_ConstraintViolation = DenseNorm2(value);
        if (std::isfinite(result.m_ConstraintViolation) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        if (result.m_ConstraintViolation <= tolerance)
        {
            result.m_Status = IterativeStatus::Converged;
            return result;
        }
        if (result.m_Iterations >= limit)
        {
            result.m_Status = IterativeStatus::MaxIterations;
            return result;
        }
        const DenseMatrixRect<T, M, N> jacobian = constraintJacobian(result.m_Value);
        // J·Jᵀ·μ = c を解き、Δx = -Jᵀμ とします。J·Jᵀ は M×M の対称半正定値で、J が行フルランクなら正定値です。
        const DenseMatrix<T, M> normal = DenseMultiply(jacobian, DenseTranspose(jacobian));
        const std::optional<LUResult<T, M>> lu = LUDecompose(normal, detail::SingularPivotTolerance(normal));
        if (lu.has_value() == false)
        {
            result.m_Status = IterativeStatus::SingularMatrix;
            return result;
        }
        const std::optional<DenseVector<T, M>> mu = LUSolve(*lu, value);
        if (mu.has_value() == false || detail::IsFiniteVector(*mu) == false)
        {
            result.m_Status = IterativeStatus::SingularMatrix;
            return result;
        }
        const DenseVector<T, N> correction = DenseMultiply(DenseTranspose(jacobian), *mu);
        result.m_Value = detail::AddScaled(result.m_Value, T(-1), correction);
        ++result.m_Iterations;
    }
}

template<std::floating_point T, std::size_t N, std::size_t M>
DenseMatrix<T, N + M> BuildKKTMatrix(const DenseMatrix<T, N>& hessian, const DenseMatrixRect<T, M, N>& constraintMatrix)
{
    DenseMatrix<T, N + M> kkt{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            kkt[i][j] = hessian[i][j];
        }
    }
    for (std::size_t i = 0; i < M; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            kkt[N + i][j] = constraintMatrix[i][j];
            kkt[j][N + i] = constraintMatrix[i][j];
        }
    }
    return kkt;
}

template<std::floating_point T, std::size_t N, std::size_t M>
std::optional<KKTSolution<T, N, M>> SolveKKTSystem(const DenseMatrix<T, N>& hessian, const DenseVector<T, N>& gradient, const DenseMatrixRect<T, M, N>& constraintMatrix, const DenseVector<T, M>& constraintValue)
{
    const DenseMatrix<T, N + M> kkt = BuildKKTMatrix(hessian, constraintMatrix);
    DenseVector<T, N + M> rhs{};
    for (std::size_t i = 0; i < N; ++i)
    {
        rhs[i] = -gradient[i];
    }
    for (std::size_t i = 0; i < M; ++i)
    {
        rhs[N + i] = constraintValue[i];
    }
    const std::optional<DenseVector<T, N + M>> solution = GaussianElimination(kkt, rhs, detail::SingularPivotTolerance(kkt));
    if (solution.has_value() == false || detail::IsFiniteVector(*solution) == false)
    {
        return std::nullopt;
    }
    KKTSolution<T, N, M> result;
    for (std::size_t i = 0; i < N; ++i)
    {
        result.m_Solution[i] = (*solution)[i];
    }
    for (std::size_t i = 0; i < M; ++i)
    {
        result.m_Multipliers[i] = (*solution)[N + i];
    }
    return result;
}

template<std::size_t M, class G, class H, class C, class JC, std::floating_point T, std::size_t N>
requires (M >= 1 && M <= N)
LagrangeMultiplierResult<T, N, M> SolveLagrangeMultiplier(G&& gradient, H&& lagrangianHessian, C&& constraint, JC&& constraintJacobian, const DenseVector<T, N>& x, T tolerance, std::size_t limit)
{
    LagrangeMultiplierResult<T, N, M> result;
    result.m_Value = x;
    if (tolerance < 0 || std::isfinite(tolerance) == false || detail::IsFiniteVector(x) == false)
    {
        result.m_Status = IterativeStatus::InvalidArgument;
        return result;
    }
    // 乗数の初期値は最小二乗推定 λ₀ = -(J·Jᵀ)⁻¹·J·∇f とします。
    // λ=0 から始めると W に拘束曲率が入らず、目的関数が線形のとき初回の KKT 行列が特異になるためです。
    // J·Jᵀ が特異なら λ₀=0 のまま進めます（初回の KKT 求解で特異性が報告されます）。
    {
        const DenseVector<T, N> g = gradient(result.m_Value);
        const DenseMatrixRect<T, M, N> jacobian = constraintJacobian(result.m_Value);
        const DenseMatrix<T, M> normal = DenseMultiply(jacobian, DenseTranspose(jacobian));
        const std::optional<LUResult<T, M>> lu = LUDecompose(normal, detail::SingularPivotTolerance(normal));
        if (lu.has_value() == true)
        {
            const std::optional<DenseVector<T, M>> estimate = LUSolve(*lu, DenseMultiply(jacobian, g));
            if (estimate.has_value() == true && detail::IsFiniteVector(*estimate) == true)
            {
                for (std::size_t i = 0; i < M; ++i)
                {
                    result.m_Multipliers[i] = -(*estimate)[i];
                }
            }
        }
    }
    while (true)
    {
        const DenseVector<T, N> g = gradient(result.m_Value);
        const DenseVector<T, M> c = constraint(result.m_Value);
        const DenseMatrixRect<T, M, N> jacobian = constraintJacobian(result.m_Value);
        const DenseVector<T, N> stationarity = detail::AddScaled(g, T(1), DenseMultiply(DenseTranspose(jacobian), result.m_Multipliers));
        result.m_StationarityNorm = DenseNorm2(stationarity);
        result.m_ConstraintViolation = DenseNorm2(c);
        if (std::isfinite(result.m_StationarityNorm) == false || std::isfinite(result.m_ConstraintViolation) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        if (result.m_StationarityNorm <= tolerance && result.m_ConstraintViolation <= tolerance)
        {
            result.m_Status = IterativeStatus::Converged;
            return result;
        }
        if (result.m_Iterations >= limit)
        {
            result.m_Status = IterativeStatus::MaxIterations;
            return result;
        }
        // [W Jᵀ; J 0]·[Δx; λ⁺] = [-∇f; -c] は SolveKKTSystem の b に -c を渡した形です。
        DenseVector<T, M> negativeC{};
        for (std::size_t i = 0; i < M; ++i)
        {
            negativeC[i] = -c[i];
        }
        const std::optional<KKTSolution<T, N, M>> step = SolveKKTSystem(DenseMatrix<T, N>(lagrangianHessian(result.m_Value, result.m_Multipliers)), g, jacobian, negativeC);
        if (step.has_value() == false)
        {
            result.m_Status = IterativeStatus::SingularMatrix;
            return result;
        }
        result.m_Value = detail::AddScaled(result.m_Value, T(1), step->m_Solution);
        result.m_Multipliers = step->m_Multipliers;
        ++result.m_Iterations;
    }
}
}
