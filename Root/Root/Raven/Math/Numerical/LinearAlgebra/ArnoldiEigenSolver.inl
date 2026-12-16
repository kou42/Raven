#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::math
{
template<std::floating_point T>
void ArnoldiWorkspace<T>::Reserve(std::size_t size, std::size_t basisSize)
{
    // resize は容量が足りていれば再割当しないため、同じか小さい寸法の再利用では割当が発生しません。
    m_Basis.resize((basisSize + 1) * size);
    m_Hessenberg.resize(basisSize * basisSize);
    m_Work.resize(basisSize * basisSize);
    m_Transform.resize(basisSize * basisSize);
    m_RitzReal.resize(basisSize);
    m_RitzImag.resize(basisSize);
    m_Coefficients.resize(basisSize + 1);
    m_Order.resize(basisSize);
    m_IsUsed.resize(basisSize);
    m_Pivots.resize(basisSize);
    m_RitzVectors.resize(basisSize * basisSize);
    m_Factor.resize(basisSize * basisSize);
    m_Chunk.resize(detail::KrylovChunkRows * basisSize);
    m_Real.resize(2 * size);
    m_Product.resize(2 * size);
}

template<std::floating_point T>
std::size_t ArnoldiWorkspace<T>::GetStorageBytes() const
{
    const std::size_t count = m_Basis.capacity() + m_Hessenberg.capacity() + m_Work.capacity() + m_Transform.capacity() +
        m_RitzReal.capacity() + m_RitzImag.capacity() + m_Coefficients.capacity() + m_Chunk.capacity() +
        m_Real.capacity() + m_Product.capacity();
    return count * sizeof(T) + (m_Order.capacity() + m_Pivots.capacity()) * sizeof(std::size_t) + m_IsUsed.capacity() +
        (m_RitzVectors.capacity() + m_Factor.capacity()) * sizeof(std::complex<T>);
}

namespace detail
{
// 行優先・先頭次元 stride の行列 h の [lo, hi] の窓に、相似変換 h ← Gᵀ·h·G を Givens 回転で行います。
// G は行 (k, k + 1) に作用し、第 1 列が [c, s] です。columnBegin..columnEnd が行の更新範囲、rowEnd が列の更新範囲（含む）です。
// transform が空でなければ、その列 (k, k + 1) にも G を右から掛けます（累積 Q ← Q·G）。
template<std::floating_point T>
void HessenbergRotate(std::span<T> h, std::size_t stride, std::size_t k, T c, T s,
    std::size_t columnBegin, std::size_t columnEnd, std::size_t rowBegin, std::size_t rowEnd, std::span<T> transform, std::size_t transformRows)
{
    for (std::size_t column = columnBegin; column <= columnEnd; ++column)
    {
        const T a = h[k * stride + column];
        const T b = h[(k + 1) * stride + column];
        h[k * stride + column] = c * a + s * b;
        h[(k + 1) * stride + column] = -s * a + c * b;
    }
    for (std::size_t row = rowBegin; row <= rowEnd; ++row)
    {
        const T a = h[row * stride + k];
        const T b = h[row * stride + k + 1];
        h[row * stride + k] = c * a + s * b;
        h[row * stride + k + 1] = -s * a + c * b;
    }
    for (std::size_t row = 0; row < transformRows; ++row)
    {
        const T a = transform[row * stride + k];
        const T b = transform[row * stride + k + 1];
        transform[row * stride + k] = c * a + s * b;
        transform[row * stride + k + 1] = -s * a + c * b;
    }
}

// [x, y] を [r, 0] にする回転の (c, s)（r = hypot(x, y)。x = y = 0 は恒等）。
template<std::floating_point T>
void GivensCoefficients(T x, T y, T& c, T& s)
{
    const T r = std::hypot(x, y);
    if (r == T{})
    {
        c = T(1);
        s = T{};
        return;
    }
    c = x / r;
    s = y / r;
}

// Hessenberg 行列 h の窓 [lo, hi]（両端を含む）に、実の単シフト μ の陰的 QR ステップを行います。
// Q の第 1 列は (H − μI)·e_lo に比例し、h ← Qᵀ·h·Q は Hessenberg のまま（bulge を追い出す）です。
// isFull が true なら窓の外の行・列も更新します（implicit restart で h 全体を変換する場合）。
template<std::floating_point T>
void HessenbergSingleShift(std::span<T> h, std::size_t stride, std::size_t lo, std::size_t hi, T shift, bool isFull,
    std::span<T> transform, std::size_t transformRows)
{
    const std::size_t lastColumn = isFull == true ? stride - 1 : hi;
    T x = h[lo * stride + lo] - shift;
    T y = h[(lo + 1) * stride + lo];
    for (std::size_t k = lo; k < hi; ++k)
    {
        T c{};
        T s{};
        GivensCoefficients(x, y, c, s);
        const std::size_t columnBegin = k > lo ? k - 1 : (isFull == true ? 0 : lo);
        const std::size_t rowBegin = isFull == true ? 0 : lo;
        HessenbergRotate<T>(h, stride, k, c, s, isFull == true ? std::min(columnBegin, k) : columnBegin, lastColumn,
            rowBegin, std::min(k + 2, hi), transform, transformRows);
        if (k > lo)
        {
            h[(k + 1) * stride + k - 1] = T{};
        }
        if (k + 1 < hi)
        {
            x = h[(k + 1) * stride + k];
            y = h[(k + 2) * stride + k];
        }
    }
}

// 3 要素の Householder 鏡映 P = I − 2uuᵀ/uᵀu（P·[x, y, z] = [α, 0, 0]）を、行 k..k+count−1 と列 k..k+count−1 に適用します。
template<std::floating_point T>
void HessenbergReflect(std::span<T> h, std::size_t stride, std::size_t k, std::size_t count, const T* pVector,
    std::size_t columnBegin, std::size_t columnEnd, std::size_t rowBegin, std::size_t rowEnd, std::span<T> transform, std::size_t transformRows)
{
    T norm{};
    for (std::size_t i = 0; i < count; ++i)
    {
        norm += pVector[i] * pVector[i];
    }
    norm = std::sqrt(norm);
    if (norm == T{})
    {
        return;
    }
    T u[3] = { pVector[0], count > 1 ? pVector[1] : T{}, count > 2 ? pVector[2] : T{} };
    const T alpha = pVector[0] >= T{} ? -norm : norm;
    u[0] -= alpha;
    T uu{};
    for (std::size_t i = 0; i < count; ++i)
    {
        uu += u[i] * u[i];
    }
    if (uu == T{})
    {
        return;
    }
    const T factor = T(2) / uu;
    for (std::size_t column = columnBegin; column <= columnEnd; ++column)
    {
        T dot{};
        for (std::size_t i = 0; i < count; ++i)
        {
            dot += u[i] * h[(k + i) * stride + column];
        }
        dot *= factor;
        for (std::size_t i = 0; i < count; ++i)
        {
            h[(k + i) * stride + column] -= dot * u[i];
        }
    }
    for (std::size_t row = rowBegin; row <= rowEnd; ++row)
    {
        T dot{};
        for (std::size_t i = 0; i < count; ++i)
        {
            dot += h[row * stride + k + i] * u[i];
        }
        dot *= factor;
        for (std::size_t i = 0; i < count; ++i)
        {
            h[row * stride + k + i] -= dot * u[i];
        }
    }
    for (std::size_t row = 0; row < transformRows; ++row)
    {
        T dot{};
        for (std::size_t i = 0; i < count; ++i)
        {
            dot += transform[row * stride + k + i] * u[i];
        }
        dot *= factor;
        for (std::size_t i = 0; i < count; ++i)
        {
            transform[row * stride + k + i] -= dot * u[i];
        }
    }
}

// Francis の二重シフト陰的 QR ステップ（Golub & Van Loan, Algorithm 7.5.1）を窓 [lo, hi] に行います。
// シフトは 2 次式 x² − sum·x + product の根（複素共役対 μ, μ̄ なら sum = 2Re μ、product = |μ|²）で、
// Q の第 1 列は (H² − sum·H + product·I)·e_lo に比例します。実演算のまま複素共役対のシフトを適用できます。
template<std::floating_point T>
void HessenbergDoubleShift(std::span<T> h, std::size_t stride, std::size_t lo, std::size_t hi, T sum, T product, bool isFull,
    std::span<T> transform, std::size_t transformRows)
{
    const std::size_t lastColumn = isFull == true ? stride - 1 : hi;
    const T h00 = h[lo * stride + lo];
    const T h01 = h[lo * stride + lo + 1];
    const T h10 = h[(lo + 1) * stride + lo];
    const T h11 = h[(lo + 1) * stride + lo + 1];
    T vector[3] = { h00 * h00 + h01 * h10 - sum * h00 + product, h10 * (h00 + h11 - sum), hi >= lo + 2 ? h10 * h[(lo + 2) * stride + lo + 1] : T{} };
    const std::size_t rowBegin = isFull == true ? 0 : lo;
    if (hi == lo + 1)
    {
        // 2 × 2 の窓: 第 1 列 [x, y] を回転で揃えるだけです。
        T c{};
        T s{};
        GivensCoefficients(vector[0], vector[1], c, s);
        HessenbergRotate<T>(h, stride, lo, c, s, isFull == true ? 0 : lo, lastColumn, rowBegin, hi, transform, transformRows);
        return;
    }
    for (std::size_t k = lo; k + 2 <= hi; ++k)
    {
        const std::size_t columnBegin = k > lo ? k - 1 : (isFull == true ? 0 : lo);
        HessenbergReflect<T>(h, stride, k, 3, vector, isFull == true ? 0 : columnBegin, lastColumn,
            rowBegin, std::min(k + 3, hi), transform, transformRows);
        if (k > lo)
        {
            h[(k + 1) * stride + k - 1] = T{};
            h[(k + 2) * stride + k - 1] = T{};
        }
        vector[0] = h[(k + 1) * stride + k];
        vector[1] = h[(k + 2) * stride + k];
        vector[2] = k + 3 <= hi ? h[(k + 3) * stride + k] : T{};
    }
    // 最後の 2 行: [x, y] = [h(hi−1, hi−2), h(hi, hi−2)] を回転で消します。
    T c{};
    T s{};
    GivensCoefficients(vector[0], vector[1], c, s);
    HessenbergRotate<T>(h, stride, hi - 1, c, s, isFull == true ? 0 : hi - 2, lastColumn, rowBegin, hi, transform, transformRows);
    h[hi * stride + hi - 2] = T{};
}

// 2 × 2 の実行列 [a b; c d] の固有値です（虚部 ≥ 0 の方を first に）。
template<std::floating_point T>
void TwoByTwoEigenvalues(T a, T b, T c, T d, T& firstReal, T& firstImag, T& secondReal, T& secondImag)
{
    const T mid = (a + d) / T(2);
    const T half = (a - d) / T(2);
    const T discriminant = half * half + b * c;
    if (discriminant >= T{})
    {
        const T root = std::sqrt(discriminant);
        // 桁落ちを避けるため、mid と同符号の側を先に求め、もう一方は積 det = ad − bc から求めます。
        const T larger = mid >= T{} ? mid + root : mid - root;
        const T determinant = a * d - b * c;
        firstReal = larger;
        secondReal = larger != T{} ? determinant / larger : mid - (larger - mid);
        firstImag = T{};
        secondImag = T{};
        return;
    }
    const T imaginary = std::sqrt(-discriminant);
    firstReal = mid;
    secondReal = mid;
    firstImag = imaginary;
    secondImag = -imaginary;
}

// 上 Hessenberg 行列 h（size × size、先頭次元 stride、上書きされる）の全固有値を Francis の二重シフト QR 法で求めます。
// 部分対角が ε·(|h_{i−1,i−1}| + |h_{i,i}|) 以下で分離し、1 × 1 / 2 × 2 のブロックから固有値を読みます。
// 10 回・20 回目には特例シフト（EISPACK hqr と同じ）で停滞を崩します。30·size 回で収束しなければ false です。
template<std::floating_point T>
bool HessenbergEigenvalues(std::span<T> h, std::size_t stride, std::size_t size, std::span<T> real, std::span<T> imag)
{
    const T epsilon = std::numeric_limits<T>::epsilon();
    T norm{};
    for (std::size_t i = 0; i < size; ++i)
    {
        for (std::size_t j = 0; j < size; ++j)
        {
            norm = std::max(norm, std::abs(h[i * stride + j]));
        }
    }
    std::size_t hi = size;
    std::size_t iterations = 0;
    std::size_t total = 0;
    while (hi > 0)
    {
        const std::size_t last = hi - 1;
        std::size_t lo = last;
        while (lo > 0)
        {
            T scale = std::abs(h[(lo - 1) * stride + lo - 1]) + std::abs(h[lo * stride + lo]);
            if (scale == T{})
            {
                scale = norm;
            }
            if (std::abs(h[lo * stride + lo - 1]) <= epsilon * scale)
            {
                h[lo * stride + lo - 1] = T{};
                break;
            }
            --lo;
        }
        if (lo == last)
        {
            real[last] = h[last * stride + last];
            imag[last] = T{};
            hi = last;
            iterations = 0;
            continue;
        }
        if (lo + 1 == last)
        {
            T firstReal{};
            T firstImag{};
            T secondReal{};
            T secondImag{};
            TwoByTwoEigenvalues(h[lo * stride + lo], h[lo * stride + last], h[last * stride + lo], h[last * stride + last],
                firstReal, firstImag, secondReal, secondImag);
            real[lo] = firstReal;
            imag[lo] = firstImag;
            real[last] = secondReal;
            imag[last] = secondImag;
            hi = lo;
            iterations = 0;
            continue;
        }
        ++iterations;
        ++total;
        if (total > 30 * size)
        {
            return false;
        }
        T sum = h[(last - 1) * stride + last - 1] + h[last * stride + last];
        T product = h[(last - 1) * stride + last - 1] * h[last * stride + last] - h[(last - 1) * stride + last] * h[last * stride + last - 1];
        if (iterations % 10 == 0)
        {
            const T exceptional = std::abs(h[last * stride + last - 1]) + std::abs(h[(last - 1) * stride + last - 2]);
            sum = T(1.5) * exceptional;
            product = exceptional * exceptional;
        }
        HessenbergDoubleShift<T>(h, stride, lo, last, sum, product, false, std::span<T>(), 0);
        for (std::size_t i = lo; i <= last; ++i)
        {
            for (std::size_t j = lo; j <= last; ++j)
            {
                if (std::isfinite(h[i * stride + j]) == false)
                {
                    return false;
                }
            }
        }
    }
    return true;
}

// (H − θI)·y = b を複素の部分ピボット Gauss 消去で 2 回解く逆反復で、H の固有ベクトル y（2 ノルム 1）を求めます。
// θ は H の固有値そのものなので H − θI は（丸めの範囲で）特異です。0 に近いピボットを ε·‖H‖ に置き換えて解き、
// 解が固有ベクトルの方向に大きく伸びることを利用します（逆反復の標準的な扱い）。
template<std::floating_point T>
bool HessenbergEigenvector(std::span<const T> h, std::size_t stride, std::size_t size, std::complex<T> value,
    std::span<std::complex<T>> factor, std::span<std::size_t> pivots, std::span<std::complex<T>> vector)
{
    T norm{};
    for (std::size_t i = 0; i < size; ++i)
    {
        for (std::size_t j = 0; j < size; ++j)
        {
            factor[i * size + j] = std::complex<T>(h[i * stride + j], T{}) - (i == j ? value : std::complex<T>{});
            norm = std::max(norm, std::abs(h[i * stride + j]));
        }
    }
    const T floor = std::numeric_limits<T>::epsilon() * std::max(norm, std::numeric_limits<T>::min());
    // 部分ピボットの LU 分解です。右辺は全成分 1 から始めます。
    for (std::size_t i = 0; i < size; ++i)
    {
        vector[i] = std::complex<T>(T(1), T{});
    }
    for (std::size_t column = 0; column < size; ++column)
    {
        std::size_t pivot = column;
        for (std::size_t row = column + 1; row < size; ++row)
        {
            if (std::abs(factor[row * size + column]) > std::abs(factor[pivot * size + column]))
            {
                pivot = row;
            }
        }
        pivots[column] = pivot;
        if (pivot != column)
        {
            for (std::size_t j = 0; j < size; ++j)
            {
                std::swap(factor[column * size + j], factor[pivot * size + j]);
            }
        }
        if (std::abs(factor[column * size + column]) < floor)
        {
            factor[column * size + column] = std::complex<T>(floor, T{});
        }
        for (std::size_t row = column + 1; row < size; ++row)
        {
            const std::complex<T> multiplier = factor[row * size + column] / factor[column * size + column];
            factor[row * size + column] = multiplier;
            for (std::size_t j = column + 1; j < size; ++j)
            {
                factor[row * size + j] -= multiplier * factor[column * size + j];
            }
        }
    }
    for (std::size_t pass = 0; pass < 2; ++pass)
    {
        for (std::size_t row = 0; row < size; ++row)
        {
            std::swap(vector[row], vector[pivots[row]]);
        }
        for (std::size_t row = 1; row < size; ++row)
        {
            for (std::size_t j = 0; j < row; ++j)
            {
                vector[row] -= factor[row * size + j] * vector[j];
            }
        }
        for (std::size_t row = size; row-- > 0;)
        {
            for (std::size_t j = row + 1; j < size; ++j)
            {
                vector[row] -= factor[row * size + j] * vector[j];
            }
            vector[row] /= factor[row * size + row];
        }
        T length{};
        for (std::size_t i = 0; i < size; ++i)
        {
            length += std::norm(vector[i]);
        }
        length = std::sqrt(length);
        if (std::isfinite(length) == false || length == T{})
        {
            return false;
        }
        for (std::size_t i = 0; i < size; ++i)
        {
            vector[i] /= length;
        }
    }
    return true;
}

template<std::floating_point T>
struct ArnoldiAccess
{
    // 並べ替えの鍵です。値が大きいほど先に並べます。
    static T Key(ArnoldiTarget target, T real, T imag)
    {
        switch (target)
        {
        case ArnoldiTarget::LargestMagnitude:
            return std::hypot(real, imag);
        case ArnoldiTarget::LargestReal:
            return real;
        case ArnoldiTarget::SmallestReal:
            return -real;
        }
        return real;
    }

    template<class TOperator>
    static KrylovEigenResult<T> Solve(const TOperator& op, std::span<std::complex<T>> eigenvalues,
        std::span<std::complex<T>> eigenvectors, ArnoldiWorkspace<T>& workspace, const ArnoldiOptions<T>& options)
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
        if (basisSize < size && basisSize < count + 2)
        {
            return result;
        }
        workspace.Reserve(size, basisSize);
        const std::size_t stride = basisSize;
        const std::span<T> basis(workspace.m_Basis);
        const std::span<T> hessenberg(workspace.m_Hessenberg);
        const std::span<T> work(workspace.m_Work);
        const std::span<T> transform(workspace.m_Transform);
        const std::span<T> ritzReal(workspace.m_RitzReal);
        const std::span<T> ritzImag(workspace.m_RitzImag);
        const std::span<T> coefficients(workspace.m_Coefficients);
        const std::span<std::size_t> order(workspace.m_Order);
        const std::span<std::complex<T>> ritzVectors(workspace.m_RitzVectors);
        const std::span<std::complex<T>> factor(workspace.m_Factor);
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
        const auto normalize = [](std::span<T> values)
        {
            T norm{};
            for (const T value : values)
            {
                norm = std::fma(value, value, norm);
            }
            const T inverse = T(1) / std::sqrt(norm);
            for (T& value : values)
            {
                value *= inverse;
            }
        };
        std::uint32_t refillSeed = options.m_Seed;
        // 不変部分空間で ‖w‖ が丸め誤差の水準になったら、開始ベクトルと同じ方法で新しい方向を補います（結合は 0）。
        const auto refill = [&](std::span<T> next, std::size_t basisCount)
        {
            T beta{};
            while (beta <= T(16) * std::numeric_limits<T>::epsilon())
            {
                ++refillSeed;
                KrylovStartVector<T>(next, refillSeed);
                normalize(next);
                beta = KrylovOrthogonalize<T>(std::span<const T>(basis), basisCount, next, coefficients);
            }
            const T inverse = T(1) / beta;
            for (T& value : next)
            {
                value *= inverse;
            }
        };
        KrylovStartVector<T>(vectorAt(0), options.m_Seed);
        normalize(vectorAt(0));
        std::fill(hessenberg.begin(), hessenberg.end(), T{});
        std::size_t start = 0;
        T normEstimate{};
        T lastBeta{};
        while (true)
        {
            // 拡張: 列 j について w = A·v_j を v_0..v_j に直交化し、H[i][j] = v_iᵀ·A·v_j、H[j+1][j] = ‖w‖ とします。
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
                const T beta = KrylovOrthogonalize<T>(std::span<const T>(basis), j + 1, next, coefficients);
                for (std::size_t i = 0; i <= j; ++i)
                {
                    hessenberg[i * stride + j] = coefficients[i];
                }
                if (j + 1 == size)
                {
                    lastBeta = T{};
                    active = j + 1;
                    break;
                }
                T coupling = beta;
                if (beta <= T(16) * std::numeric_limits<T>::epsilon() * normEstimate)
                {
                    coupling = T{};
                    refill(next, j + 1);
                }
                else
                {
                    const T inverse = T(1) / beta;
                    for (T& value : next)
                    {
                        value *= inverse;
                    }
                }
                if (j + 1 < basisSize)
                {
                    hessenberg[(j + 1) * stride + j] = coupling;
                }
                lastBeta = coupling;
            }

            // Ritz 値: H の複製の固有値。
            std::copy_n(hessenberg.begin(), basisSize * basisSize, work.begin());
            if (HessenbergEigenvalues<T>(work, stride, active, ritzReal, ritzImag) == false)
            {
                result.m_Status = MatrixFreeStatus::Breakdown;
                return result;
            }
            for (std::size_t i = 0; i < active; ++i)
            {
                order[i] = i;
                normEstimate = std::max(normEstimate, std::hypot(ritzReal[i], ritzImag[i]));
            }
            const ArnoldiTarget target = options.m_Target;
            std::sort(order.begin(), order.begin() + std::ptrdiff_t(active), [&](std::size_t left, std::size_t right)
            {
                const T leftKey = Key(target, ritzReal[left], ritzImag[left]);
                const T rightKey = Key(target, ritzReal[right], ritzImag[right]);
                if (leftKey != rightKey)
                {
                    return leftKey > rightKey;
                }
                if (ritzImag[left] != ritzImag[right])
                {
                    return ritzImag[left] > ritzImag[right];
                }
                return left < right;
            });
            const T scale = normEstimate == T{} ? T(1) : normEstimate;
            result.m_NormEstimate = scale;
            // 共役対が境界 boundary で分かれていれば 1 本増やします（対の片方だけを保持・シフトすると実演算で扱えないため）。
            const auto adjustForPair = [&](std::size_t boundary)
            {
                if (boundary > 0 && boundary < active && ritzImag[order[boundary - 1]] > T{} &&
                    ritzReal[order[boundary]] == ritzReal[order[boundary - 1]] && ritzImag[order[boundary]] == -ritzImag[order[boundary - 1]])
                {
                    return boundary + 1;
                }
                return boundary;
            };
            const std::size_t wanted = adjustForPair(count);
            // Ritz ベクトル（H 座標）と残差の推定 |β_m|·|y の最終成分|（Arnoldi の関係式）。
            bool isEstimateConverged = true;
            for (std::size_t i = 0; i < wanted; ++i)
            {
                const std::span<std::complex<T>> vector = ritzVectors.subspan(i * basisSize, active);
                if (HessenbergEigenvector<T>(std::span<const T>(hessenberg), stride, active,
                    std::complex<T>(ritzReal[order[i]], ritzImag[order[i]]), factor, std::span<std::size_t>(workspace.m_Pivots), vector) == false)
                {
                    result.m_Status = MatrixFreeStatus::Breakdown;
                    return result;
                }
                if (i < count)
                {
                    const T estimate = std::abs(lastBeta) * std::abs(vector[active - 1]);
                    isEstimateConverged = isEstimateConverged && estimate <= options.m_Tolerance * scale;
                }
            }
            const bool isFullSpace = active == size;
            const bool isLastRestart = result.m_Restarts >= options.m_MaxRestarts;
            if (isEstimateConverged == true || isFullSpace == true || isLastRestart == true)
            {
                // x_i = V·y_i（実部・虚部に分けて計算）を出力し、A を直接適用して真の残差を測ります。
                const std::span<T> real = std::span<T>(workspace.m_Real).subspan(0, size);
                const std::span<T> imaginary = std::span<T>(workspace.m_Real).subspan(size, size);
                const std::span<T> productReal = std::span<T>(workspace.m_Product).subspan(0, size);
                const std::span<T> productImaginary = std::span<T>(workspace.m_Product).subspan(size, size);
                T maximum{};
                for (std::size_t i = 0; i < count; ++i)
                {
                    std::fill(real.begin(), real.end(), T{});
                    std::fill(imaginary.begin(), imaginary.end(), T{});
                    bool hasImaginary = false;
                    for (std::size_t j = 0; j < active; ++j)
                    {
                        const std::complex<T> factorValue = ritzVectors[i * basisSize + j];
                        const T* pBasis = basis.data() + j * size;
                        hasImaginary = hasImaginary || factorValue.imag() != T{};
                        for (std::size_t r = 0; r < size; ++r)
                        {
                            real[r] = std::fma(factorValue.real(), pBasis[r], real[r]);
                            imaginary[r] = std::fma(factorValue.imag(), pBasis[r], imaginary[r]);
                        }
                    }
                    T norm{};
                    for (std::size_t r = 0; r < size; ++r)
                    {
                        norm += real[r] * real[r] + imaginary[r] * imaginary[r];
                    }
                    const T inverse = T(1) / std::sqrt(norm);
                    for (std::size_t r = 0; r < size; ++r)
                    {
                        real[r] *= inverse;
                        imaginary[r] *= inverse;
                        eigenvectors[i * size + r] = std::complex<T>(real[r], imaginary[r]);
                    }
                    const T valueReal = ritzReal[order[i]];
                    const T valueImag = ritzImag[order[i]];
                    eigenvalues[i] = std::complex<T>(valueReal, valueImag);
                    if (op.Apply(std::span<const T>(real), productReal) == false || MatrixFreeFinite<T>(productReal) == false)
                    {
                        return fail();
                    }
                    ++result.m_OperatorApplications;
                    if (hasImaginary == true)
                    {
                        if (op.Apply(std::span<const T>(imaginary), productImaginary) == false || MatrixFreeFinite<T>(productImaginary) == false)
                        {
                            return fail();
                        }
                        ++result.m_OperatorApplications;
                    }
                    else
                    {
                        std::fill(productImaginary.begin(), productImaginary.end(), T{});
                    }
                    // A·x − θ·x（x = a + ib、θ = α + iβ）: 実部 A·a − (α·a − β·b)、虚部 A·b − (α·b + β·a)。
                    T residual{};
                    for (std::size_t r = 0; r < size; ++r)
                    {
                        const T differenceReal = productReal[r] - (valueReal * real[r] - valueImag * imaginary[r]);
                        const T differenceImag = productImaginary[r] - (valueReal * imaginary[r] + valueImag * real[r]);
                        residual += differenceReal * differenceReal + differenceImag * differenceImag;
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
            }

            // implicit restart: 保持する本数 kept（目的の側から）を決め、残りの Ritz 値をシフトとして H に QR ステップを適用します。
            // kept = k + (m − k)/2（Lanczos の thick restart と同じ目安）。共役対は分けません。
            std::size_t kept = adjustForPair(std::min(active - 1, count + (active - count) / 2));
            if (kept >= active)
            {
                kept -= 2;
            }
            std::copy_n(hessenberg.begin(), basisSize * basisSize, work.begin());
            std::fill(transform.begin(), transform.end(), T{});
            for (std::size_t i = 0; i < active; ++i)
            {
                transform[i * stride + i] = T(1);
            }
            std::fill(workspace.m_IsUsed.begin(), workspace.m_IsUsed.end(), static_cast<unsigned char>(0));
            for (std::size_t u = kept; u < active; ++u)
            {
                const std::size_t index = order[u];
                if (workspace.m_IsUsed[u] != 0)
                {
                    continue;
                }
                workspace.m_IsUsed[u] = 1;
                if (ritzImag[index] == T{})
                {
                    HessenbergSingleShift<T>(work, stride, 0, active - 1, ritzReal[index], true, transform, active);
                    continue;
                }
                // 共役の相手を不要側から探して処理済みにし、二重シフトで対をまとめて適用します。
                for (std::size_t v = u + 1; v < active; ++v)
                {
                    const std::size_t other = order[v];
                    if (workspace.m_IsUsed[v] == 0 && ritzReal[other] == ritzReal[index] && ritzImag[other] == -ritzImag[index])
                    {
                        workspace.m_IsUsed[v] = 1;
                        break;
                    }
                }
                const T sum = T(2) * ritzReal[index];
                const T product = ritzReal[index] * ritzReal[index] + ritzImag[index] * ritzImag[index];
                HessenbergDoubleShift<T>(work, stride, 0, active - 1, sum, product, true, transform, active);
            }
            // 新しい残差: f⁺ = V·Q[:, kept]·H⁺[kept][kept−1] + β_m·Q[m−1][kept−1]·v_m。
            // V[:, 0..kept] ← V·Q[:, 0..kept]（kept + 1 列）を先に作り、列 kept を f⁺ に置き換えます。
            const T subdiagonal = work[kept * stride + kept - 1];
            const T tail = lastBeta * transform[(active - 1) * stride + kept - 1];
            KrylovTransformBasis<T>(basis, size, active, std::span<const T>(transform), stride, kept + 1, std::span<T>(workspace.m_Chunk));
            const std::span<T> residualVector = vectorAt(kept);
            const T* pTail = basis.data() + active * size;
            for (std::size_t r = 0; r < size; ++r)
            {
                residualVector[r] = std::fma(tail, pTail[r], subdiagonal * residualVector[r]);
            }
            std::fill(hessenberg.begin(), hessenberg.end(), T{});
            for (std::size_t i = 0; i < kept; ++i)
            {
                for (std::size_t j = 0; j < kept; ++j)
                {
                    hessenberg[i * stride + j] = work[i * stride + j];
                }
            }
            // 丸めで残る V_kept 方向の成分を除き、その係数を H の最終列に足します（A·V = V·H + f·eᵀ を保つため）。
            T beta = KrylovOrthogonalize<T>(std::span<const T>(basis), kept, residualVector, coefficients);
            for (std::size_t i = 0; i < kept; ++i)
            {
                hessenberg[i * stride + kept - 1] += coefficients[i];
            }
            if (beta <= T(16) * std::numeric_limits<T>::epsilon() * normEstimate)
            {
                beta = T{};
                refill(residualVector, kept);
            }
            else
            {
                const T inverse = T(1) / beta;
                for (T& value : residualVector)
                {
                    value *= inverse;
                }
            }
            hessenberg[kept * stride + kept - 1] = beta;
            start = kept;
            ++result.m_Restarts;
        }
    }
};
}

template<std::floating_point T, MatrixFreeOperator<T> TOperator>
KrylovEigenResult<T> SolveArnoldiEigen(
    const TOperator& op, std::span<std::complex<T>> eigenvalues, std::span<std::complex<T>> eigenvectors,
    ArnoldiWorkspace<T>& workspace, const ArnoldiOptions<T>& options)
{
    return detail::ArnoldiAccess<T>::Solve(op, eigenvalues, eigenvectors, workspace, options);
}
}
