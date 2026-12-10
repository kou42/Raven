#pragma once
namespace Raven::math
{
namespace detail
{
// 全成分が有限かを判定します。
template<std::floating_point T, std::size_t N>
bool IsFiniteVector(const DenseVector<T, N>& v)
{
    for (T value : v)
    {
        if (std::isfinite(value) == false)
        {
            return false;
        }
    }
    return true;
}

// 行列の全成分が有限かを判定します。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
bool IsFiniteMatrix(const DenseMatrixRect<T, Rows, Cols>& a)
{
    for (const auto& row : a)
    {
        if (IsFiniteVector(row) == false)
        {
            return false;
        }
    }
    return true;
}

// 符号を反転したベクトルを返します。
template<std::floating_point T, std::size_t N>
DenseVector<T, N> Negate(const DenseVector<T, N>& v)
{
    DenseVector<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = -v[i];
    }
    return result;
}

// a + scale·b を返します。
template<std::floating_point T, std::size_t N>
DenseVector<T, N> AddScaled(const DenseVector<T, N>& a, T scale, const DenseVector<T, N>& b)
{
    DenseVector<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = std::fma(scale, b[i], a[i]);
    }
    return result;
}

// LU 分解で「数値的に特異」とみなすピボットの絶対許容値です。
// 行列の大きさに比例させ（N·ε·‖A‖∞）、スケールに依存せずランク落ちを検出します。正確に0のピボットだけを弾くと、
// 丸め誤差で 1e-17 程度のピボットが残った特異行列から巨大な更新量が生じるためです。
template<std::floating_point T, std::size_t N>
T SingularPivotTolerance(const DenseMatrix<T, N>& a)
{
    return T(N) * std::numeric_limits<T>::epsilon() * NormInfinity(a);
}

// Newton 法の本体です。jacobianOf(x) は Jacobian を返し、F の追加評価回数を extraEvaluations に加算します。
template<class F, class JacobianOf, std::floating_point T, std::size_t N>
NonlinearSolveResult<T, N> NewtonSystemCore(F& f, JacobianOf&& jacobianOf, const DenseVector<T, N>& start, T tolerance, std::size_t limit)
{
    // 後退直線探索で刻みを半分にする最大回数です。2⁻³⁰ ≈ 1e-9 まで縮めても減少しなければ停滞とみなします。
    constexpr int MaxHalvings = 30;
    NonlinearSolveResult<T, N> result;
    result.m_Value = start;
    if (tolerance < 0 || std::isfinite(tolerance) == false || IsFiniteVector(start) == false)
    {
        result.m_Status = IterativeStatus::InvalidArgument;
        return result;
    }
    DenseVector<T, N> residual = f(result.m_Value);
    ++result.m_Evaluations;
    result.m_ResidualNorm = DenseNorm2(residual);
    while (true)
    {
        if (std::isfinite(result.m_ResidualNorm) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        if (result.m_ResidualNorm <= tolerance)
        {
            result.m_Status = IterativeStatus::Converged;
            return result;
        }
        if (result.m_Iterations >= limit)
        {
            result.m_Status = IterativeStatus::MaxIterations;
            return result;
        }
        const DenseMatrix<T, N> jacobian = jacobianOf(result.m_Value, result.m_Evaluations);
        if (IsFiniteMatrix(jacobian) == false)
        {
            result.m_Status = IterativeStatus::NonFinite;
            return result;
        }
        const std::optional<LUResult<T, N>> lu = LUDecompose(jacobian, SingularPivotTolerance(jacobian));
        if (lu.has_value() == false)
        {
            result.m_Status = IterativeStatus::SingularMatrix;
            return result;
        }
        const std::optional<DenseVector<T, N>> step = LUSolve(*lu, Negate(residual));
        if (step.has_value() == false || IsFiniteVector(*step) == false)
        {
            result.m_Status = IterativeStatus::SingularMatrix;
            return result;
        }
        // ‖F‖₂ が減少する最大の刻み 2⁻ᵏ を探します。初期値から遠い場合の発散を防ぐための減衰です。
        T scale = 1;
        DenseVector<T, N> candidate = AddScaled(result.m_Value, scale, *step);
        DenseVector<T, N> candidateResidual = f(candidate);
        ++result.m_Evaluations;
        T candidateNorm = DenseNorm2(candidateResidual);
        for (int halving = 0; halving < MaxHalvings; ++halving)
        {
            if (std::isfinite(candidateNorm) == true && candidateNorm < result.m_ResidualNorm)
            {
                break;
            }
            scale *= T(0.5);
            candidate = AddScaled(result.m_Value, scale, *step);
            candidateResidual = f(candidate);
            ++result.m_Evaluations;
            candidateNorm = DenseNorm2(candidateResidual);
        }
        result.m_Value = candidate;
        residual = candidateResidual;
        result.m_ResidualNorm = candidateNorm;
        ++result.m_Iterations;
    }
}
}

template<class F, class J, std::floating_point T, std::size_t N>
NonlinearSolveResult<T, N> NewtonSystemSolve(F&& f, J&& jacobian, const DenseVector<T, N>& x, T tolerance, std::size_t limit)
{
    auto jacobianOf = [&jacobian](const DenseVector<T, N>& point, std::size_t&)
    {
        return DenseMatrix<T, N>(jacobian(point));
    };
    return detail::NewtonSystemCore(f, jacobianOf, x, tolerance, limit);
}

template<class F, std::floating_point T, std::size_t N>
NonlinearSolveResult<T, N> NewtonSystemSolveNumerical(F&& f, const DenseVector<T, N>& x, T jacobianStep, T tolerance, std::size_t limit)
{
    if (jacobianStep <= 0 || std::isfinite(jacobianStep) == false)
    {
        NonlinearSolveResult<T, N> result;
        result.m_Value = x;
        result.m_Status = IterativeStatus::InvalidArgument;
        return result;
    }
    auto jacobianOf = [&f, jacobianStep](const DenseVector<T, N>& point, std::size_t& evaluations)
    {
        evaluations += 2 * N;
        return DenseMatrix<T, N>(Jacobian(f, point, jacobianStep));
    };
    return detail::NewtonSystemCore(f, jacobianOf, x, tolerance, limit);
}
}
