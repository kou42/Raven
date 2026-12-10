#pragma once
namespace Raven::math
{
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
requires (Rows >= Cols)
std::optional<SVDResult<T, Rows, Cols>> SingularValueDecompose(const DenseMatrixRect<T, Rows, Cols>& a, T tolerance, std::size_t maxSweeps)
{
    if (tolerance <= 0 || std::isfinite(tolerance) == false)
    {
        return std::nullopt;
    }
    for (const auto& row : a)
    {
        for (T value : row)
        {
            if (std::isfinite(value) == false)
            {
                return std::nullopt;
            }
        }
    }
    SVDResult<T, Rows, Cols> result{};
    result.m_U = a;
    result.m_V = DenseIdentity<T, Cols>();
    for (std::size_t sweep = 0; sweep < maxSweeps; ++sweep)
    {
        bool isRotated = false;
        for (std::size_t p = 0; p < Cols; ++p)
        {
            for (std::size_t q = p + 1; q < Cols; ++q)
            {
                T alpha = 0;
                T beta = 0;
                T gamma = 0;
                for (std::size_t i = 0; i < Rows; ++i)
                {
                    alpha += result.m_U[i][p] * result.m_U[i][p];
                    beta += result.m_U[i][q] * result.m_U[i][q];
                    gamma += result.m_U[i][p] * result.m_U[i][q];
                }
                // 列 p, q の成す角の余弦が十分小さければ、すでに直交しているとみなします。
                if (gamma == 0 || std::abs(gamma) <= tolerance * std::sqrt(alpha * beta))
                {
                    continue;
                }
                isRotated = true;
                // 回転後の内積が0となる角 φ を cot 2φ = (β-α)/(2γ) から求めます。
                const T zeta = (beta - alpha) / (2 * gamma);
                const T t = std::copysign(T(1), zeta) / (std::abs(zeta) + std::hypot(zeta, T(1)));
                const T c = 1 / std::hypot(t, T(1));
                const T s = t * c;
                for (std::size_t i = 0; i < Rows; ++i)
                {
                    const T up = result.m_U[i][p];
                    const T uq = result.m_U[i][q];
                    result.m_U[i][p] = c * up - s * uq;
                    result.m_U[i][q] = s * up + c * uq;
                }
                for (std::size_t i = 0; i < Cols; ++i)
                {
                    const T vp = result.m_V[i][p];
                    const T vq = result.m_V[i][q];
                    result.m_V[i][p] = c * vp - s * vq;
                    result.m_V[i][q] = s * vp + c * vq;
                }
            }
        }
        result.m_Sweeps = sweep + 1;
        if (isRotated == false)
        {
            result.m_Converged = true;
            break;
        }
    }
    // 直交化後の列ノルムが特異値、正規化した列が左特異ベクトルです。
    for (std::size_t j = 0; j < Cols; ++j)
    {
        DenseVector<T, Rows> column{};
        for (std::size_t i = 0; i < Rows; ++i)
        {
            column[i] = result.m_U[i][j];
        }
        const T sigma = DenseNorm2(column);
        result.m_Singular[j] = sigma;
        for (std::size_t i = 0; i < Rows; ++i)
        {
            result.m_U[i][j] = sigma == 0 ? T(0) : result.m_U[i][j] / sigma;
        }
    }
    // 特異値を降順に並べ、U と V の列も同じ順に入れ替えます。
    for (std::size_t i = 0; i < Cols; ++i)
    {
        std::size_t largest = i;
        for (std::size_t j = i + 1; j < Cols; ++j)
        {
            if (result.m_Singular[j] > result.m_Singular[largest])
            {
                largest = j;
            }
        }
        if (largest != i)
        {
            std::swap(result.m_Singular[i], result.m_Singular[largest]);
            for (std::size_t k = 0; k < Rows; ++k)
            {
                std::swap(result.m_U[k][i], result.m_U[k][largest]);
            }
            for (std::size_t k = 0; k < Cols; ++k)
            {
                std::swap(result.m_V[k][i], result.m_V[k][largest]);
            }
        }
    }
    return result;
}

namespace detail
{
// Rows < Cols の行列も扱えるよう、必要なら転置してから特異値だけを取り出します。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
std::optional<DenseVector<T, (Rows < Cols ? Rows : Cols)>> SingularValues(const DenseMatrixRect<T, Rows, Cols>& a)
{
    if constexpr (Rows >= Cols)
    {
        const auto svd = SingularValueDecompose(a);
        if (svd.has_value() == false)
        {
            return std::nullopt;
        }
        return svd->m_Singular;
    }
    else
    {
        const auto svd = SingularValueDecompose(DenseTranspose(a));
        if (svd.has_value() == false)
        {
            return std::nullopt;
        }
        return svd->m_Singular;
    }
}

// 既定の特異値閾値 max(Rows,Cols)·ε·σ_max です。
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
T DefaultSingularThreshold(T largest)
{
    return T(Rows > Cols ? Rows : Cols) * std::numeric_limits<T>::epsilon() * largest;
}
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
std::optional<std::size_t> Rank(const DenseMatrixRect<T, Rows, Cols>& a, T tolerance)
{
    if (std::isfinite(tolerance) == false)
    {
        return std::nullopt;
    }
    const auto singular = detail::SingularValues(a);
    if (singular.has_value() == false)
    {
        return std::nullopt;
    }
    const T largest = singular->empty() ? T(0) : (*singular)[0];
    const T threshold = tolerance < 0 ? detail::DefaultSingularThreshold<T, Rows, Cols>(largest) : tolerance;
    std::size_t rank = 0;
    for (T sigma : *singular)
    {
        if (sigma > threshold)
        {
            ++rank;
        }
    }
    return rank;
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
std::optional<DenseMatrixRect<T, Cols, Rows>> PseudoInverse(const DenseMatrixRect<T, Rows, Cols>& a, T tolerance)
{
    if (std::isfinite(tolerance) == false)
    {
        return std::nullopt;
    }
    if constexpr (Rows >= Cols)
    {
        const auto svd = SingularValueDecompose(a);
        if (svd.has_value() == false)
        {
            return std::nullopt;
        }
        const T largest = Cols == 0 ? T(0) : svd->m_Singular[0];
        const T threshold = tolerance < 0 ? detail::DefaultSingularThreshold<T, Rows, Cols>(largest) : tolerance;
        // A⁺ = V·Σ⁺·Uᵀ。閾値以下の特異値の成分は加えません。
        DenseMatrixRect<T, Cols, Rows> result{};
        for (std::size_t k = 0; k < Cols; ++k)
        {
            const T sigma = svd->m_Singular[k];
            if (sigma <= threshold)
            {
                continue;
            }
            for (std::size_t i = 0; i < Cols; ++i)
            {
                const T scaled = svd->m_V[i][k] / sigma;
                for (std::size_t j = 0; j < Rows; ++j)
                {
                    result[i][j] = std::fma(scaled, svd->m_U[j][k], result[i][j]);
                }
            }
        }
        return result;
    }
    else
    {
        // (A⁺)ᵀ = (Aᵀ)⁺ を利用し、縦長の転置行列で計算します。
        const auto transposed = PseudoInverse(DenseTranspose(a), tolerance);
        if (transposed.has_value() == false)
        {
            return std::nullopt;
        }
        return DenseTranspose(*transposed);
    }
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
T ConditionNumber2(const DenseMatrixRect<T, Rows, Cols>& a)
{
    const auto singular = detail::SingularValues(a);
    if (singular.has_value() == false || singular->empty())
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    const T smallest = singular->back();
    if (smallest == 0)
    {
        return std::numeric_limits<T>::infinity();
    }
    return singular->front() / smallest;
}
}
