#pragma once
namespace Raven::math
{
template<std::floating_point T, std::size_t Rows, std::size_t Cols>
requires (Rows >= Cols)
std::optional<QRResult<T, Rows, Cols>> QRDecompose(const DenseMatrixRect<T, Rows, Cols>& a)
{
    QRResult<T, Rows, Cols> result{};
    result.m_Q = DenseIdentity<T, Rows>();
    result.m_R = a;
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
    const std::size_t steps = Rows > Cols ? Cols : Rows - 1;
    for (std::size_t k = 0; k < steps; ++k)
    {
        // 列 k の対角以下を Householder ベクトル v に取り出します。
        DenseVector<T, Rows> v{};
        for (std::size_t i = k; i < Rows; ++i)
        {
            v[i] = result.m_R[i][k];
        }
        const T norm = DenseNorm2(v);
        if (norm == 0)
        {
            continue;
        }
        // α の符号を対角成分と逆にし、v[k]-α の桁落ちを防ぎます。
        const T alpha = -std::copysign(norm, result.m_R[k][k]);
        v[k] -= alpha;
        const T vNormSquared = DenseDot(v, v);
        if (vNormSquared == 0)
        {
            continue;
        }
        const T scale = 2 / vNormSquared;
        // R ← H·R（H = I - 2vvᵀ/vᵀv）。列 k は解析的に (α,0,...,0) になるため直接代入します。
        for (std::size_t j = k + 1; j < Cols; ++j)
        {
            T sum = 0;
            for (std::size_t i = k; i < Rows; ++i)
            {
                sum += v[i] * result.m_R[i][j];
            }
            for (std::size_t i = k; i < Rows; ++i)
            {
                result.m_R[i][j] -= scale * sum * v[i];
            }
        }
        result.m_R[k][k] = alpha;
        for (std::size_t i = k + 1; i < Rows; ++i)
        {
            result.m_R[i][k] = 0;
        }
        // Q ← Q·H。Q = H₁H₂…H_k を累積し、A = Q·R を満たします。
        for (std::size_t r = 0; r < Rows; ++r)
        {
            T sum = 0;
            for (std::size_t i = k; i < Rows; ++i)
            {
                sum += result.m_Q[r][i] * v[i];
            }
            for (std::size_t i = k; i < Rows; ++i)
            {
                result.m_Q[r][i] -= scale * sum * v[i];
            }
        }
    }
    return result;
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
requires (Rows >= Cols)
std::optional<LeastSquaresResult<T, Cols>> LeastSquares(const DenseMatrixRect<T, Rows, Cols>& a, const DenseVector<T, Rows>& b, T tolerance)
{
    if (std::isfinite(tolerance) == false)
    {
        return std::nullopt;
    }
    const auto qr = QRDecompose(a);
    if (qr.has_value() == false)
    {
        return std::nullopt;
    }
    T largest = 0;
    for (std::size_t i = 0; i < Cols; ++i)
    {
        largest = std::max(largest, std::abs(qr->m_R[i][i]));
    }
    const T threshold = tolerance < 0 ? T(Rows) * std::numeric_limits<T>::epsilon() * largest : tolerance;
    // y = Qᵀ·b。先頭 Cols 成分が解に、残りが残差に対応します。
    DenseVector<T, Rows> y{};
    for (std::size_t i = 0; i < Rows; ++i)
    {
        T sum = 0;
        for (std::size_t r = 0; r < Rows; ++r)
        {
            sum += qr->m_Q[r][i] * b[r];
        }
        y[i] = sum;
    }
    LeastSquaresResult<T, Cols> result{};
    for (std::size_t i = Cols; i > 0;)
    {
        --i;
        if (std::abs(qr->m_R[i][i]) <= threshold)
        {
            return std::nullopt;
        }
        T sum = y[i];
        for (std::size_t j = i + 1; j < Cols; ++j)
        {
            sum -= qr->m_R[i][j] * result.m_Solution[j];
        }
        result.m_Solution[i] = sum / qr->m_R[i][i];
        if (std::isfinite(result.m_Solution[i]) == false)
        {
            return std::nullopt;
        }
    }
    DenseVector<T, Rows> residual{};
    for (std::size_t i = Cols; i < Rows; ++i)
    {
        residual[i] = y[i];
    }
    result.m_ResidualNorm = DenseNorm2(residual);
    return result;
}
}
