#pragma once
namespace Raven::math
{
namespace detail
{
// 相対残差 ‖b - A·x‖₂ / ‖b‖₂ を計算します。b = 0 の場合は絶対残差 ‖A·x‖₂ を返します。
template<std::floating_point T, std::size_t N>
T RelativeResidual(const DenseMatrix<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& x)
{
    const DenseVector<T, N> ax = DenseMultiply(a, x);
    DenseVector<T, N> residual{};
    for (std::size_t i = 0; i < N; ++i)
    {
        residual[i] = b[i] - ax[i];
    }
    const T bNorm = DenseNorm2(b);
    const T rNorm = DenseNorm2(residual);
    return bNorm == 0 ? rNorm : rNorm / bNorm;
}

// 停止条件が有効かを検査します。
template<std::floating_point T>
bool IsValidIterativeOptions(const IterativeSolveOptions<T>& options)
{
    return options.m_Tolerance > 0 && std::isfinite(options.m_Tolerance);
}

// 対角成分がすべて有限かつ非ゼロかを検査します。
template<std::floating_point T, std::size_t N>
bool HasUsableDiagonal(const DenseMatrix<T, N>& a)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        if (a[i][i] == 0 || std::isfinite(a[i][i]) == false)
        {
            return false;
        }
    }
    return true;
}

// 終了時の真の残差で結果を確定します。
template<std::floating_point T, std::size_t N>
void FinalizeIterativeResult(const DenseMatrix<T, N>& a, const DenseVector<T, N>& b, const IterativeSolveOptions<T>& options, IterativeSolveResult<T, N>& result)
{
    result.m_RelativeResidual = RelativeResidual(a, b, result.m_Solution);
    result.m_Converged = std::isfinite(result.m_RelativeResidual) && result.m_RelativeResidual <= options.m_Tolerance;
}
}

template<std::floating_point T, std::size_t N>
DenseVector<T, N> JacobiPreconditioner<T, N>::operator()(const DenseVector<T, N>& r) const
{
    DenseVector<T, N> z{};
    for (std::size_t i = 0; i < N; ++i)
    {
        z[i] = m_InverseDiagonal[i] * r[i];
    }
    return z;
}

template<std::floating_point T, std::size_t N>
std::optional<JacobiPreconditioner<T, N>> MakeJacobiPreconditioner(const DenseMatrix<T, N>& a)
{
    if (detail::HasUsableDiagonal(a) == false)
    {
        return std::nullopt;
    }
    JacobiPreconditioner<T, N> preconditioner{};
    for (std::size_t i = 0; i < N; ++i)
    {
        preconditioner.m_InverseDiagonal[i] = 1 / a[i][i];
    }
    return preconditioner;
}

template<std::floating_point T, std::size_t N>
IterativeSolveResult<T, N> SolveJacobi(const DenseMatrix<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& initial, const IterativeSolveOptions<T>& options)
{
    IterativeSolveResult<T, N> result{};
    result.m_Solution = initial;
    if (detail::IsValidIterativeOptions(options) == false || detail::HasUsableDiagonal(a) == false)
    {
        return result;
    }
    for (std::size_t iteration = 0; iteration < options.m_MaxIterations; ++iteration)
    {
        if (detail::RelativeResidual(a, b, result.m_Solution) <= options.m_Tolerance)
        {
            break;
        }
        // Jacobi 法は前回の反復値だけを使うため、更新先を別バッファに分けます。
        DenseVector<T, N> next{};
        for (std::size_t i = 0; i < N; ++i)
        {
            T sum = b[i];
            for (std::size_t j = 0; j < N; ++j)
            {
                if (j != i)
                {
                    sum -= a[i][j] * result.m_Solution[j];
                }
            }
            next[i] = sum / a[i][i];
        }
        result.m_Solution = next;
        result.m_Iterations = iteration + 1;
    }
    detail::FinalizeIterativeResult(a, b, options, result);
    return result;
}

template<std::floating_point T, std::size_t N>
IterativeSolveResult<T, N> SolveGaussSeidel(const DenseMatrix<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& initial, const IterativeSolveOptions<T>& options)
{
    IterativeSolveResult<T, N> result{};
    result.m_Solution = initial;
    if (detail::IsValidIterativeOptions(options) == false || detail::HasUsableDiagonal(a) == false)
    {
        return result;
    }
    for (std::size_t iteration = 0; iteration < options.m_MaxIterations; ++iteration)
    {
        if (detail::RelativeResidual(a, b, result.m_Solution) <= options.m_Tolerance)
        {
            break;
        }
        // 成分 i の更新に、同じ反復ですでに更新した成分 j < i をそのまま使います。
        for (std::size_t i = 0; i < N; ++i)
        {
            T sum = b[i];
            for (std::size_t j = 0; j < N; ++j)
            {
                if (j != i)
                {
                    sum -= a[i][j] * result.m_Solution[j];
                }
            }
            result.m_Solution[i] = sum / a[i][i];
        }
        result.m_Iterations = iteration + 1;
    }
    detail::FinalizeIterativeResult(a, b, options, result);
    return result;
}

template<std::floating_point T, std::size_t N>
IterativeSolveResult<T, N> SolveConjugateGradient(const DenseMatrix<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& initial, const IterativeSolveOptions<T>& options)
{
    // 恒等前処理の PCG と同値です。
    const auto identity = [](const DenseVector<T, N>& r)
    {
        return r;
    };
    return SolvePreconditionedConjugateGradient(a, b, initial, identity, options);
}

template<std::floating_point T, std::size_t N, class TPreconditioner>
IterativeSolveResult<T, N> SolvePreconditionedConjugateGradient(const DenseMatrix<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& initial, TPreconditioner&& preconditioner, const IterativeSolveOptions<T>& options)
{
    IterativeSolveResult<T, N> result{};
    result.m_Solution = initial;
    if (detail::IsValidIterativeOptions(options) == false)
    {
        return result;
    }
    const T bNorm = DenseNorm2(b);
    const T scale = bNorm == 0 ? T(1) : bNorm;
    DenseVector<T, N> r{};
    const DenseVector<T, N> ax = DenseMultiply(a, result.m_Solution);
    for (std::size_t i = 0; i < N; ++i)
    {
        r[i] = b[i] - ax[i];
    }
    DenseVector<T, N> z = preconditioner(r);
    DenseVector<T, N> p = z;
    T rz = DenseDot(r, z);
    for (std::size_t iteration = 0; iteration < options.m_MaxIterations; ++iteration)
    {
        // 漸化式の残差で早期終了を判定し、最終判定は FinalizeIterativeResult で真の残差を使います。
        if (DenseNorm2(r) / scale <= options.m_Tolerance)
        {
            break;
        }
        if (rz <= 0 || std::isfinite(rz) == false)
        {
            break;
        }
        const DenseVector<T, N> ap = DenseMultiply(a, p);
        const T pap = DenseDot(p, ap);
        if (pap <= 0 || std::isfinite(pap) == false)
        {
            break;
        }
        const T alpha = rz / pap;
        for (std::size_t i = 0; i < N; ++i)
        {
            result.m_Solution[i] = std::fma(alpha, p[i], result.m_Solution[i]);
            r[i] = std::fma(-alpha, ap[i], r[i]);
        }
        result.m_Iterations = iteration + 1;
        z = preconditioner(r);
        const T nextRz = DenseDot(r, z);
        const T beta = nextRz / rz;
        rz = nextRz;
        for (std::size_t i = 0; i < N; ++i)
        {
            p[i] = std::fma(beta, p[i], z[i]);
        }
    }
    detail::FinalizeIterativeResult(a, b, options, result);
    return result;
}
}
