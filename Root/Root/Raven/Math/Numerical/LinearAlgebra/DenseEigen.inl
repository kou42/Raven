#pragma once
namespace Raven::math
{
template<std::floating_point T, std::size_t N>
EigenPairResult<T, N> PowerIteration(const DenseMatrix<T, N>& a, const DenseVector<T, N>& initial, T tolerance, std::size_t limit)
{
    EigenPairResult<T, N> result;
    if (tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return result;
    }
    const T initialNorm = DenseNorm2(initial);
    if (initialNorm == 0 || std::isfinite(initialNorm) == false)
    {
        return result;
    }
    DenseVector<T, N> v{};
    for (std::size_t i = 0; i < N; ++i)
    {
        v[i] = initial[i] / initialNorm;
    }
    for (std::size_t iteration = 0; iteration < limit; ++iteration)
    {
        const DenseVector<T, N> av = DenseMultiply(a, v);
        const T lambda = DenseDot(v, av);
        DenseVector<T, N> residual{};
        for (std::size_t i = 0; i < N; ++i)
        {
            residual[i] = av[i] - lambda * v[i];
        }
        const T relative = DenseNorm2(residual) / std::max(std::abs(lambda), std::numeric_limits<T>::min());
        result.m_Value = lambda;
        result.m_Vector = v;
        result.m_Residual = relative;
        result.m_Iterations = iteration + 1;
        result.m_Converged = std::isfinite(relative) && relative <= tolerance;
        if (result.m_Converged == true || std::isfinite(relative) == false)
        {
            break;
        }
        const T norm = DenseNorm2(av);
        if (norm == 0 || std::isfinite(norm) == false)
        {
            break;
        }
        // 負の固有値で符号が毎回反転しても Rayleigh 商と残差は不変なので、符号の揃えは不要です。
        for (std::size_t i = 0; i < N; ++i)
        {
            v[i] = av[i] / norm;
        }
    }
    return result;
}

template<std::floating_point T, std::size_t N>
std::optional<SymmetricEigenResult<T, N>> JacobiEigenvalue(const DenseMatrix<T, N>& a, T tolerance, std::size_t maxSweeps)
{
    if (tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            if (std::isfinite(a[i][j]) == false || a[i][j] != a[j][i])
            {
                return std::nullopt;
            }
        }
    }
    DenseMatrix<T, N> work = a;
    SymmetricEigenResult<T, N> result{};
    result.m_Vectors = DenseIdentity<T, N>();
    const T threshold = tolerance * FrobeniusNorm(a);
    for (std::size_t sweep = 0; sweep <= maxSweeps; ++sweep)
    {
        T offDiagonal = 0;
        for (std::size_t p = 0; p < N; ++p)
        {
            for (std::size_t q = p + 1; q < N; ++q)
            {
                offDiagonal = std::hypot(offDiagonal, work[p][q]);
            }
        }
        // 非対角成分は上下に1つずつあるため、Frobenius ノルムは √2 倍です。
        offDiagonal *= std::sqrt(T(2));
        result.m_Sweeps = sweep;
        if (offDiagonal <= threshold)
        {
            result.m_Converged = true;
            break;
        }
        if (sweep == maxSweeps)
        {
            break;
        }
        for (std::size_t p = 0; p < N; ++p)
        {
            for (std::size_t q = p + 1; q < N; ++q)
            {
                if (work[p][q] == 0)
                {
                    continue;
                }
                // a'_pq = 0 となる回転角 φ を cot 2φ = (a_qq - a_pp)/(2a_pq) から求めます。
                // t = tan φ は絶対値の小さい方の根を選び、回転角を |φ| <= π/4 に制限して収束を安定させます。
                const T theta = (work[q][q] - work[p][p]) / (2 * work[p][q]);
                const T t = std::copysign(T(1), theta) / (std::abs(theta) + std::hypot(theta, T(1)));
                const T c = 1 / std::hypot(t, T(1));
                const T s = t * c;
                // A ← A·J（列 p, q の回転）。
                for (std::size_t k = 0; k < N; ++k)
                {
                    const T akp = work[k][p];
                    const T akq = work[k][q];
                    work[k][p] = c * akp - s * akq;
                    work[k][q] = s * akp + c * akq;
                }
                // A ← Jᵀ·A（行 p, q の回転）。
                for (std::size_t k = 0; k < N; ++k)
                {
                    const T apk = work[p][k];
                    const T aqk = work[q][k];
                    work[p][k] = c * apk - s * aqk;
                    work[q][k] = s * apk + c * aqk;
                }
                // 回転で0になるはずの成分を丸め誤差の残りごと明示的に0にします。
                work[p][q] = 0;
                work[q][p] = 0;
                for (std::size_t k = 0; k < N; ++k)
                {
                    const T vkp = result.m_Vectors[k][p];
                    const T vkq = result.m_Vectors[k][q];
                    result.m_Vectors[k][p] = c * vkp - s * vkq;
                    result.m_Vectors[k][q] = s * vkp + c * vkq;
                }
            }
        }
    }
    // 固有値を昇順に並べ替え、対応する固有ベクトル列も同じ順に入れ替えます（選択ソート、O(N²)）。
    for (std::size_t i = 0; i < N; ++i)
    {
        result.m_Values[i] = work[i][i];
    }
    for (std::size_t i = 0; i < N; ++i)
    {
        std::size_t smallest = i;
        for (std::size_t j = i + 1; j < N; ++j)
        {
            if (result.m_Values[j] < result.m_Values[smallest])
            {
                smallest = j;
            }
        }
        if (smallest != i)
        {
            std::swap(result.m_Values[i], result.m_Values[smallest]);
            for (std::size_t k = 0; k < N; ++k)
            {
                std::swap(result.m_Vectors[k][i], result.m_Vectors[k][smallest]);
            }
        }
    }
    return result;
}
}
