#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::math
{
template<std::floating_point T>
void LanczosWorkspace<T>::Reserve(std::size_t size, std::size_t basisSize)
{
    // resize は容量が足りていれば再割当しないため、同じか小さい寸法の再利用では割当が発生しません。
    m_Basis.resize((basisSize + 1) * size);
    m_Projected.resize(basisSize * basisSize);
    m_Eigen.resize(basisSize * basisSize);
    m_RitzVectors.resize(basisSize * basisSize);
    m_RitzValues.resize(basisSize);
    m_Coefficients.resize(basisSize + 1);
    m_Order.resize(basisSize);
    m_Chunk.resize(detail::KrylovChunkRows * basisSize);
    m_Product.resize(size);
}

template<std::floating_point T>
std::size_t LanczosWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_Basis.capacity() + m_Projected.capacity() + m_Eigen.capacity() + m_RitzVectors.capacity() +
        m_RitzValues.capacity() + m_Coefficients.capacity() + m_Chunk.capacity() + m_Product.capacity();
    return count * sizeof(T) + m_Order.capacity() * sizeof(std::size_t);
}

namespace detail
{
// 動的次元 m の対称行列 a（行優先、上書きされる）を巡回 Jacobi 法で対角化し、固有値を values、
// 固有ベクトルを vectors の列に書きます。非対角の Frobenius ノルムが ε·‖a‖_F 以下で収束、64 sweep で打ち切ります。
// 射影行列は小さく（m ≤ 数百）、Jacobi 法は固有ベクトルの直交性と小さい固有値の相対精度がよいため採用しました。
template<std::floating_point T>
bool SymmetricJacobiDynamic(std::span<T> a, std::size_t m, std::span<T> values, std::span<T> vectors)
{
    std::fill_n(vectors.begin(), m * m, T{});
    T frobenius{};
    for (std::size_t i = 0; i < m; ++i)
    {
        vectors[i * m + i] = T(1);
        for (std::size_t j = 0; j < m; ++j)
        {
            frobenius = std::fma(a[i * m + j], a[i * m + j], frobenius);
        }
    }
    if (std::isfinite(frobenius) == false)
    {
        return false;
    }
    const T threshold = std::numeric_limits<T>::epsilon() * std::sqrt(frobenius);
    for (std::size_t sweep = 0; sweep < 64; ++sweep)
    {
        T off{};
        for (std::size_t p = 0; p < m; ++p)
        {
            for (std::size_t q = p + 1; q < m; ++q)
            {
                off = std::fma(a[p * m + q], a[p * m + q], off);
            }
        }
        if (std::sqrt(T(2) * off) <= threshold)
        {
            for (std::size_t i = 0; i < m; ++i)
            {
                values[i] = a[i * m + i];
            }
            return true;
        }
        for (std::size_t p = 0; p < m; ++p)
        {
            for (std::size_t q = p + 1; q < m; ++q)
            {
                const T apq = a[p * m + q];
                if (apq == T{})
                {
                    continue;
                }
                // a_pq を消す回転（Rutishauser の形。|t| ≤ 1 の小さい方の角）。
                const T theta = (a[q * m + q] - a[p * m + p]) / (T(2) * apq);
                const T t = std::isfinite(theta * theta) == false ? T(1) / (T(2) * theta) :
                    (theta >= T{} ? T(1) : T(-1)) / (std::abs(theta) + std::sqrt(theta * theta + T(1)));
                const T c = T(1) / std::sqrt(t * t + T(1));
                const T s = t * c;
                const T tau = s / (T(1) + c);
                a[p * m + p] -= t * apq;
                a[q * m + q] += t * apq;
                a[p * m + q] = T{};
                a[q * m + p] = T{};
                for (std::size_t r = 0; r < m; ++r)
                {
                    if (r != p && r != q)
                    {
                        const T arp = a[r * m + p];
                        const T arq = a[r * m + q];
                        a[r * m + p] = arp - s * (arq + tau * arp);
                        a[p * m + r] = a[r * m + p];
                        a[r * m + q] = arq + s * (arp - tau * arq);
                        a[q * m + r] = a[r * m + q];
                    }
                    const T vrp = vectors[r * m + p];
                    const T vrq = vectors[r * m + q];
                    vectors[r * m + p] = vrp - s * (vrq + tau * vrp);
                    vectors[r * m + q] = vrq + s * (vrp - tau * vrq);
                }
            }
        }
    }
    return false;
}

template<std::floating_point T>
struct LanczosAccess
{
    template<class TOperator>
    static KrylovEigenResult<T> Solve(const TOperator& op, std::span<T> eigenvalues, std::span<T> eigenvectors,
        LanczosWorkspace<T>& workspace, const LanczosOptions<T>& options)
    {
        KrylovEigenResult<T> result;
        const std::size_t size = op.GetSize();
        const std::size_t count = eigenvalues.size();
        if (count > size || eigenvectors.size() != size * count ||
            std::isfinite(options.m_Tolerance) == false || options.m_Tolerance <= T{})
        {
            return result;
        }
        if (count == 0)
        {
            result.m_Status = MatrixFreeStatus::Converged;
            result.m_MaxRelativeResidual = T{};
            return result;
        }
        const std::size_t basisSize = options.m_BasisSize == 0 ?
            std::min(size, std::max<std::size_t>(2 * count + 1, 20)) : std::min(options.m_BasisSize, size);
        if (basisSize < size && basisSize <= count)
        {
            return result;
        }
        workspace.Reserve(size, basisSize);
        const std::span<T> basis(workspace.m_Basis);
        const std::span<T> projected(workspace.m_Projected);
        const std::span<T> ritzVectors(workspace.m_RitzVectors);
        const std::span<T> ritzValues(workspace.m_RitzValues);
        const std::span<T> coefficients(workspace.m_Coefficients);
        const std::span<std::size_t> order(workspace.m_Order);
        const std::span<T> product(workspace.m_Product);
        const auto vectorAt = [&](std::size_t index)
        {
            return basis.subspan(index * size, size);
        };
        const auto fail = [&]()
        {
            result.m_Status = MatrixFreeStatus::OperatorFailure;
            result.m_MaxRelativeResidual = std::numeric_limits<T>::infinity();
            return result;
        };
        // 長さ 0 にならない開始ベクトル（mt19937 の出力がすべて 2³¹ ちょうどになることはない）。
        KrylovStartVector<T>(vectorAt(0), options.m_Seed);
        {
            T norm{};
            for (const T value : vectorAt(0))
            {
                norm = std::fma(value, value, norm);
            }
            const T inverse = T(1) / std::sqrt(norm);
            for (T& value : vectorAt(0))
            {
                value *= inverse;
            }
        }
        std::fill(projected.begin(), projected.end(), T{});
        std::uint32_t refillSeed = options.m_Seed;
        // 次に A を掛ける列（thick restart 後は保持した Ritz ベクトルの本数）。
        std::size_t start = 0;
        T normEstimate{};
        T lastBeta{};
        while (true)
        {
            // 拡張: 列 j について w = A·v_j を基底 v_0..v_j に直交化し、T[i][j] = T[j][i] = v_iᵀ·A·v_j とします。
            // thick restart 直後の列（j = start）の係数は、保持した Ritz ベクトルとの結合 s_i に一致します（対称性）。
            std::size_t active = basisSize;
            for (std::size_t j = start; j < basisSize; ++j)
            {
                const std::span<T> next = vectorAt(j + 1);
                if (op.Apply(std::span<const T>(vectorAt(j)), next) == false || MatrixFreeFinite<T>(next) == false)
                {
                    return fail();
                }
                ++result.m_OperatorApplications;
                T columnNorm{};
                for (const T value : next)
                {
                    columnNorm = std::fma(value, value, columnNorm);
                }
                normEstimate = std::max(normEstimate, std::sqrt(columnNorm));
                T beta = KrylovOrthogonalize<T>(std::span<const T>(basis), j + 1, next, coefficients);
                for (std::size_t i = 0; i <= j; ++i)
                {
                    projected[i * basisSize + j] = coefficients[i];
                    projected[j * basisSize + i] = coefficients[i];
                }
                if (j + 1 == size)
                {
                    // 基底が全空間を張った（m = n）。残差ベクトルは丸め誤差だけなので 0 とします。
                    lastBeta = T{};
                    active = j + 1;
                    break;
                }
                // ‖w‖ が ‖A·v_j‖ に比べて丸め誤差の水準（16ε 倍）以下なら、基底は不変部分空間を張っています。
                // 求める本数に足りない固有値が残り得るため、開始ベクトルと同じ方法で新しい方向を補い、結合を 0 とします。
                if (beta <= T(16) * std::numeric_limits<T>::epsilon() * normEstimate)
                {
                    beta = T{};
                    while (beta <= T(16) * std::numeric_limits<T>::epsilon())
                    {
                        ++refillSeed;
                        KrylovStartVector<T>(next, refillSeed);
                        T norm{};
                        for (const T value : next)
                        {
                            norm = std::fma(value, value, norm);
                        }
                        const T inverse = T(1) / std::sqrt(norm);
                        for (T& value : next)
                        {
                            value *= inverse;
                        }
                        beta = KrylovOrthogonalize<T>(std::span<const T>(basis), j + 1, next, coefficients);
                    }
                    lastBeta = T{};
                }
                else
                {
                    lastBeta = beta;
                }
                const T inverse = T(1) / beta;
                for (T& value : next)
                {
                    value *= inverse;
                }
            }

            // Rayleigh–Ritz: T の固有値分解。workspace.m_Eigen に複製して対角化します。
            for (std::size_t i = 0; i < active; ++i)
            {
                for (std::size_t j = 0; j < active; ++j)
                {
                    workspace.m_Eigen[i * active + j] = projected[i * basisSize + j];
                }
            }
            if (SymmetricJacobiDynamic<T>(std::span<T>(workspace.m_Eigen), active, ritzValues, ritzVectors) == false)
            {
                result.m_Status = MatrixFreeStatus::Breakdown;
                return result;
            }
            for (std::size_t i = 0; i < active; ++i)
            {
                order[i] = i;
                normEstimate = std::max(normEstimate, std::abs(ritzValues[i]));
            }
            const bool isLargest = options.m_Target == LanczosTarget::Largest;
            std::sort(order.begin(), order.begin() + std::ptrdiff_t(active), [&](std::size_t left, std::size_t right)
            {
                if (ritzValues[left] != ritzValues[right])
                {
                    return isLargest == true ? ritzValues[left] > ritzValues[right] : ritzValues[left] < ritzValues[right];
                }
                return left < right;
            });
            const T scale = normEstimate == T{} ? T(1) : normEstimate;
            result.m_NormEstimate = scale;
            // Ritz 対 (θ_i, V·s_i) の残差は ‖A·V·s_i − θ_i·V·s_i‖ = |β_m|·|s_i の最終成分|（Lanczos の関係式）。
            bool isEstimateConverged = true;
            for (std::size_t i = 0; i < count; ++i)
            {
                const T estimate = std::abs(lastBeta) * std::abs(ritzVectors[(active - 1) * active + order[i]]);
                isEstimateConverged = isEstimateConverged && estimate <= options.m_Tolerance * scale;
            }
            const bool isFullSpace = active == size;
            const bool isLastRestart = result.m_Restarts >= options.m_MaxRestarts;
            if (isEstimateConverged == true || isFullSpace == true || isLastRestart == true)
            {
                // Ritz ベクトル y_i = V·s_i を出力に書き、A を直接適用して真の残差を測ります。
                T maximum{};
                for (std::size_t i = 0; i < count; ++i)
                {
                    const std::span<T> output = eigenvectors.subspan(i * size, size);
                    std::fill(output.begin(), output.end(), T{});
                    for (std::size_t j = 0; j < active; ++j)
                    {
                        const T factor = ritzVectors[j * active + order[i]];
                        const T* pBasis = basis.data() + j * size;
                        for (std::size_t r = 0; r < size; ++r)
                        {
                            output[r] = std::fma(factor, pBasis[r], output[r]);
                        }
                    }
                    T norm{};
                    for (const T value : output)
                    {
                        norm = std::fma(value, value, norm);
                    }
                    const T inverse = T(1) / std::sqrt(norm);
                    for (T& value : output)
                    {
                        value *= inverse;
                    }
                    eigenvalues[i] = ritzValues[order[i]];
                    if (op.Apply(std::span<const T>(output), product) == false || MatrixFreeFinite<T>(product) == false)
                    {
                        return fail();
                    }
                    ++result.m_OperatorApplications;
                    T residual{};
                    for (std::size_t r = 0; r < size; ++r)
                    {
                        const T difference = product[r] - eigenvalues[i] * output[r];
                        residual = std::fma(difference, difference, residual);
                    }
                    maximum = std::max(maximum, std::sqrt(residual) / scale);
                }
                result.m_MaxRelativeResidual = maximum;
                if (std::isfinite(maximum) == false)
                {
                    result.m_Status = MatrixFreeStatus::Breakdown;
                    return result;
                }
                if (maximum <= options.m_Tolerance)
                {
                    result.m_Status = MatrixFreeStatus::Converged;
                    return result;
                }
                if (isFullSpace == true)
                {
                    result.m_Status = MatrixFreeStatus::Breakdown;
                    return result;
                }
                if (isLastRestart == true)
                {
                    result.m_Status = MatrixFreeStatus::IterationLimit;
                    return result;
                }
                // 推定は満たしたが真の残差が届かない場合は、再始動して続けます。
            }

            // thick restart: 目的の端に近い p 本の Ritz ベクトルを保持し、残差ベクトル v_m を次の基底にします。
            // p = k + (m − k)/2（Wu & Simon の目安の 1 つ）。保持本数を k より多くすると、次の拡張で
            // 求める固有値の近くの成分が残り、再始動による収束の遅れが小さくなります。
            const std::size_t kept = std::min(active - 1, count + (active - count) / 2);
            // KrylovTransformBasis は Q の列を連続で読むため、選んだ列を ritzVectors の先頭側に並べた m × p の行列を
            // workspace.m_Eigen（対角化に使い終えた領域）に作ります。
            for (std::size_t j = 0; j < active; ++j)
            {
                for (std::size_t c = 0; c < kept; ++c)
                {
                    workspace.m_Eigen[j * kept + c] = ritzVectors[j * active + order[c]];
                }
            }
            KrylovTransformBasis<T>(basis, size, active, std::span<const T>(workspace.m_Eigen), kept, kept, std::span<T>(workspace.m_Chunk));
            std::copy_n(basis.data() + active * size, size, basis.data() + kept * size);
            std::fill(projected.begin(), projected.end(), T{});
            for (std::size_t c = 0; c < kept; ++c)
            {
                projected[c * basisSize + c] = ritzValues[order[c]];
                // T[p][c] は次の拡張（列 p）の直交化で計算し直されるため、ここでは設定しません。
            }
            start = kept;
            ++result.m_Restarts;
        }
    }
};
}

template<std::floating_point T, MatrixFreeOperator<T> TOperator>
KrylovEigenResult<T> SolveLanczosEigen(
    const TOperator& op, std::span<T> eigenvalues, std::span<T> eigenvectors,
    LanczosWorkspace<T>& workspace, const LanczosOptions<T>& options)
{
    return detail::LanczosAccess<T>::Solve(op, eigenvalues, eigenvectors, workspace, options);
}
}
