#pragma once
namespace Raven::math
{
template<std::floating_point T, std::size_t N>
T Trace(const DenseMatrix<T, N>& a)
{
    T sum = 0;
    for (std::size_t i = 0; i < N; ++i)
    {
        sum += a[i][i];
    }
    return sum;
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
T FrobeniusNorm(const DenseMatrixRect<T, Rows, Cols>& a)
{
    T norm = 0;
    for (const auto& row : a)
    {
        for (T value : row)
        {
            norm = std::hypot(norm, value);
        }
    }
    return norm;
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
T Norm1(const DenseMatrixRect<T, Rows, Cols>& a)
{
    T norm = 0;
    for (std::size_t j = 0; j < Cols; ++j)
    {
        T sum = 0;
        for (std::size_t i = 0; i < Rows; ++i)
        {
            sum += std::abs(a[i][j]);
        }
        norm = std::max(norm, sum);
    }
    return norm;
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
T NormInfinity(const DenseMatrixRect<T, Rows, Cols>& a)
{
    T norm = 0;
    for (const auto& row : a)
    {
        T sum = 0;
        for (T value : row)
        {
            sum += std::abs(value);
        }
        norm = std::max(norm, sum);
    }
    return norm;
}

template<std::floating_point T, std::size_t N>
T DenseDot(const DenseVector<T, N>& a, const DenseVector<T, N>& b)
{
    T sum = 0;
    for (std::size_t i = 0; i < N; ++i)
    {
        sum = std::fma(a[i], b[i], sum);
    }
    return sum;
}

template<std::floating_point T, std::size_t N>
T DenseNorm2(const DenseVector<T, N>& a)
{
    T scale = 0;
    for (T value : a)
    {
        scale = std::max(scale, std::abs(value));
    }
    if (scale == 0 || std::isfinite(scale) == false)
    {
        return scale;
    }
    T sum = 0;
    for (T value : a)
    {
        const T scaled = value / scale;
        sum = std::fma(scaled, scaled, sum);
    }
    return scale * std::sqrt(sum);
}

template<std::floating_point T, std::size_t N>
DenseMatrix<T, N> DenseIdentity()
{
    DenseMatrix<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i][i] = 1;
    }
    return result;
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
DenseMatrixRect<T, Cols, Rows> DenseTranspose(const DenseMatrixRect<T, Rows, Cols>& a)
{
    DenseMatrixRect<T, Cols, Rows> result{};
    for (std::size_t i = 0; i < Rows; ++i)
    {
        for (std::size_t j = 0; j < Cols; ++j)
        {
            result[j][i] = a[i][j];
        }
    }
    return result;
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
DenseVector<T, Rows> DenseMultiply(const DenseMatrixRect<T, Rows, Cols>& a, const DenseVector<T, Cols>& x)
{
    DenseVector<T, Rows> result{};
    for (std::size_t i = 0; i < Rows; ++i)
    {
        result[i] = DenseDot(a[i], x);
    }
    return result;
}

template<std::floating_point T, std::size_t Rows, std::size_t Inner, std::size_t Cols>
DenseMatrixRect<T, Rows, Cols> DenseMultiply(const DenseMatrixRect<T, Rows, Inner>& a, const DenseMatrixRect<T, Inner, Cols>& b)
{
    DenseMatrixRect<T, Rows, Cols> result{};
    for (std::size_t i = 0; i < Rows; ++i)
    {
        for (std::size_t k = 0; k < Inner; ++k)
        {
            for (std::size_t j = 0; j < Cols; ++j)
            {
                result[i][j] = std::fma(a[i][k], b[k][j], result[i][j]);
            }
        }
    }
    return result;
}

template<std::floating_point T, std::size_t N>
std::optional<LUResult<T, N>> LUDecompose(DenseMatrix<T, N> a, T tolerance)
{
    if (tolerance < 0 || std::isfinite(tolerance) == false)
    {
        return std::nullopt;
    }
    LUResult<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result.m_Permutation[i] = i;
        for (T value : a[i])
        {
            if (std::isfinite(value) == false)
            {
                return std::nullopt;
            }
        }
    }
    for (std::size_t k = 0; k < N; ++k)
    {
        // 部分ピボット選択: 列 k で絶対値最大の行を選び、小さいピボットによる誤差増幅を抑えます。
        std::size_t pivot = k;
        for (std::size_t i = k + 1; i < N; ++i)
        {
            if (std::abs(a[i][k]) > std::abs(a[pivot][k]))
            {
                pivot = i;
            }
        }
        if (std::abs(a[pivot][k]) <= tolerance || std::isfinite(a[pivot][k]) == false)
        {
            return std::nullopt;
        }
        if (pivot != k)
        {
            std::swap(a[pivot], a[k]);
            std::swap(result.m_Permutation[pivot], result.m_Permutation[k]);
            result.m_Sign = -result.m_Sign;
        }
        for (std::size_t i = k + 1; i < N; ++i)
        {
            a[i][k] /= a[k][k];
            for (std::size_t j = k + 1; j < N; ++j)
            {
                a[i][j] = std::fma(-a[i][k], a[k][j], a[i][j]);
            }
        }
    }
    result.m_Factors = a;
    return result;
}

template<std::floating_point T, std::size_t N>
std::optional<std::array<T, N>> LUSolve(const LUResult<T, N>& lu, const std::array<T, N>& b)
{
    std::array<T, N> x{};
    for (std::size_t i = 0; i < N; ++i)
    {
        if (lu.m_Permutation[i] >= N)
        {
            return std::nullopt;
        }
        x[i] = b[lu.m_Permutation[i]];
        for (std::size_t j = 0; j < i; ++j)
        {
            x[i] -= lu.m_Factors[i][j] * x[j];
        }
    }
    for (std::size_t i = N; i > 0;)
    {
        --i;
        for (std::size_t j = i + 1; j < N; ++j)
        {
            x[i] -= lu.m_Factors[i][j] * x[j];
        }
        x[i] /= lu.m_Factors[i][i];
        if (std::isfinite(x[i]) == false)
        {
            return std::nullopt;
        }
    }
    return x;
}

template<std::floating_point T, std::size_t N>
std::optional<std::array<T, N>> GaussianElimination(const DenseMatrix<T, N>& a, const std::array<T, N>& b, T tolerance)
{
    const auto lu = LUDecompose(a, tolerance);
    if (lu.has_value() == false)
    {
        return std::nullopt;
    }
    return LUSolve(*lu, b);
}

template<std::floating_point T, std::size_t N>
std::optional<T> Determinant(const DenseMatrix<T, N>& a)
{
    // LUDecompose は特異行列で失敗するため、行列式専用に同じ部分ピボット消去を行い、ゼロピボットを 0 として扱います。
    DenseMatrix<T, N> work = a;
    T value = 1;
    for (std::size_t k = 0; k < N; ++k)
    {
        std::size_t pivot = k;
        for (std::size_t i = k; i < N; ++i)
        {
            if (std::isfinite(work[i][k]) == false)
            {
                return std::nullopt;
            }
            if (std::abs(work[i][k]) > std::abs(work[pivot][k]))
            {
                pivot = i;
            }
        }
        if (work[pivot][k] == 0)
        {
            return T(0);
        }
        if (pivot != k)
        {
            std::swap(work[pivot], work[k]);
            value = -value;
        }
        value *= work[k][k];
        for (std::size_t i = k + 1; i < N; ++i)
        {
            const T factor = work[i][k] / work[k][k];
            for (std::size_t j = k + 1; j < N; ++j)
            {
                work[i][j] = std::fma(-factor, work[k][j], work[i][j]);
            }
        }
    }
    if (std::isfinite(value) == false)
    {
        return std::nullopt;
    }
    return value;
}

template<std::floating_point T, std::size_t N>
std::optional<DenseMatrix<T, N>> DenseInverse(const DenseMatrix<T, N>& a, T tolerance)
{
    const auto lu = LUDecompose(a, tolerance);
    if (lu.has_value() == false)
    {
        return std::nullopt;
    }
    DenseMatrix<T, N> inverse{};
    for (std::size_t j = 0; j < N; ++j)
    {
        std::array<T, N> unit{};
        unit[j] = 1;
        const auto column = LUSolve(*lu, unit);
        if (column.has_value() == false)
        {
            return std::nullopt;
        }
        for (std::size_t i = 0; i < N; ++i)
        {
            inverse[i][j] = (*column)[i];
        }
    }
    return inverse;
}

template<std::floating_point T, std::size_t N>
T ConditionNumber1(const DenseMatrix<T, N>& a)
{
    const auto inverse = DenseInverse(a);
    if (inverse.has_value() == false)
    {
        return std::numeric_limits<T>::infinity();
    }
    return Norm1(a) * Norm1(*inverse);
}

template<std::floating_point T, std::size_t N>
std::optional<DenseMatrix<T, N>> Cholesky(const DenseMatrix<T, N>& a)
{
    DenseMatrix<T, N> l{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j <= i; ++j)
        {
            if (a[i][j] != a[j][i] || std::isfinite(a[i][j]) == false)
            {
                return std::nullopt;
            }
            T sum = a[i][j];
            for (std::size_t k = 0; k < j; ++k)
            {
                sum -= l[i][k] * l[j][k];
            }
            if (i == j)
            {
                if (sum <= 0 || std::isfinite(sum) == false)
                {
                    return std::nullopt;
                }
                l[i][j] = std::sqrt(sum);
            }
            else
            {
                l[i][j] = sum / l[j][j];
            }
        }
    }
    return l;
}

template<std::floating_point T, std::size_t N>
std::optional<std::array<T, N>> CholeskySolve(const DenseMatrix<T, N>& l, const std::array<T, N>& b)
{
    std::array<T, N> x = b;
    // L·y = b の前進代入です。
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < i; ++j)
        {
            x[i] -= l[i][j] * x[j];
        }
        x[i] /= l[i][i];
    }
    // Lᵀ·x = y の後退代入です。
    for (std::size_t i = N; i > 0;)
    {
        --i;
        for (std::size_t j = i + 1; j < N; ++j)
        {
            x[i] -= l[j][i] * x[j];
        }
        x[i] /= l[i][i];
        if (std::isfinite(x[i]) == false)
        {
            return std::nullopt;
        }
    }
    return x;
}

template<std::floating_point T, std::size_t N>
std::optional<LDLTResult<T, N>> LDLTDecompose(const DenseMatrix<T, N>& a, T tolerance)
{
    if (tolerance < 0 || std::isfinite(tolerance) == false)
    {
        return std::nullopt;
    }
    LDLTResult<T, N> result{};
    result.m_Lower = DenseIdentity<T, N>();
    for (std::size_t j = 0; j < N; ++j)
    {
        for (std::size_t i = j; i < N; ++i)
        {
            if (a[i][j] != a[j][i] || std::isfinite(a[i][j]) == false)
            {
                return std::nullopt;
            }
        }
        T diagonal = a[j][j];
        for (std::size_t k = 0; k < j; ++k)
        {
            diagonal -= result.m_Lower[j][k] * result.m_Lower[j][k] * result.m_Diagonal[k];
        }
        if (std::abs(diagonal) <= tolerance || diagonal == 0 || std::isfinite(diagonal) == false)
        {
            return std::nullopt;
        }
        result.m_Diagonal[j] = diagonal;
        for (std::size_t i = j + 1; i < N; ++i)
        {
            T sum = a[i][j];
            for (std::size_t k = 0; k < j; ++k)
            {
                sum -= result.m_Lower[i][k] * result.m_Lower[j][k] * result.m_Diagonal[k];
            }
            result.m_Lower[i][j] = sum / diagonal;
        }
    }
    return result;
}

template<std::floating_point T, std::size_t N>
std::optional<std::array<T, N>> LDLTSolve(const LDLTResult<T, N>& ldlt, const std::array<T, N>& b)
{
    std::array<T, N> x = b;
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < i; ++j)
        {
            x[i] -= ldlt.m_Lower[i][j] * x[j];
        }
    }
    for (std::size_t i = 0; i < N; ++i)
    {
        x[i] /= ldlt.m_Diagonal[i];
    }
    for (std::size_t i = N; i > 0;)
    {
        --i;
        for (std::size_t j = i + 1; j < N; ++j)
        {
            x[i] -= ldlt.m_Lower[j][i] * x[j];
        }
        if (std::isfinite(x[i]) == false)
        {
            return std::nullopt;
        }
    }
    return x;
}
}
