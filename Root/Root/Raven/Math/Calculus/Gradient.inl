#pragma once
namespace Raven::math
{
namespace detail
{
// 点 x の各成分で刻み幅 h が丸めにより消えないことを確認します。
template<std::floating_point T, std::size_t N>
bool IsValidPartialStep(const DenseVector<T, N>& x, std::size_t index, T h)
{
    if (index >= N || h <= 0 || std::isfinite(h) == false || std::isfinite(x[index]) == false)
    {
        return false;
    }
    return x[index] + h != x[index] && x[index] - h != x[index];
}

// 成分 index だけを offset だけずらした点を返します。
template<std::floating_point T, std::size_t N>
DenseVector<T, N> OffsetPoint(const DenseVector<T, N>& x, std::size_t index, T offset)
{
    DenseVector<T, N> shifted = x;
    shifted[index] += offset;
    return shifted;
}
}

template<class F, std::floating_point T, std::size_t N>
T PartialDerivative(F&& f, const DenseVector<T, N>& x, std::size_t index, T h)
{
    if (detail::IsValidPartialStep(x, index, h) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    // 実際に表現された刻み幅で割り、x+h の丸め誤差を打ち消します。
    const DenseVector<T, N> plus = detail::OffsetPoint(x, index, h);
    const DenseVector<T, N> minus = detail::OffsetPoint(x, index, -h);
    return (f(plus) - f(minus)) / (plus[index] - minus[index]);
}

template<class F, std::floating_point T, std::size_t N>
T MixedPartialDerivative(F&& f, const DenseVector<T, N>& x, std::size_t i, std::size_t j, T h)
{
    if (detail::IsValidPartialStep(x, i, h) == false || detail::IsValidPartialStep(x, j, h) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    if (i == j)
    {
        const T center = f(x);
        const T plus = f(detail::OffsetPoint(x, i, h));
        const T minus = f(detail::OffsetPoint(x, i, -h));
        return ((plus - center) + (minus - center)) / h / h;
    }
    const T plusPlus = f(detail::OffsetPoint(detail::OffsetPoint(x, i, h), j, h));
    const T plusMinus = f(detail::OffsetPoint(detail::OffsetPoint(x, i, h), j, -h));
    const T minusPlus = f(detail::OffsetPoint(detail::OffsetPoint(x, i, -h), j, h));
    const T minusMinus = f(detail::OffsetPoint(detail::OffsetPoint(x, i, -h), j, -h));
    return ((plusPlus - plusMinus) - (minusPlus - minusMinus)) / (4 * h * h);
}

template<class F, std::floating_point T, std::size_t N>
DenseVector<T, N> GradientND(F&& f, const DenseVector<T, N>& x, T h)
{
    DenseVector<T, N> gradient{};
    for (std::size_t i = 0; i < N; ++i)
    {
        gradient[i] = PartialDerivative(f, x, i, h);
    }
    return gradient;
}

template<class F, std::floating_point T>
DenseVector<T, 2> Gradient2D(F&& f, T x, T y, T h)
{
    const auto adapter = [&](const DenseVector<T, 2>& p)
    {
        return f(p[0], p[1]);
    };
    return GradientND(adapter, DenseVector<T, 2>{x, y}, h);
}

template<class F, std::floating_point T>
DenseVector<T, 3> Gradient3D(F&& f, T x, T y, T z, T h)
{
    const auto adapter = [&](const DenseVector<T, 3>& p)
    {
        return f(p[0], p[1], p[2]);
    };
    return GradientND(adapter, DenseVector<T, 3>{x, y, z}, h);
}

template<class F, std::floating_point T, std::size_t N>
T DirectionalDerivative(F&& f, const DenseVector<T, N>& x, const DenseVector<T, N>& direction, T h)
{
    const T length = DenseNorm2(direction);
    if (length == 0 || std::isfinite(length) == false || h <= 0 || std::isfinite(h) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    DenseVector<T, N> plus = x;
    DenseVector<T, N> minus = x;
    for (std::size_t i = 0; i < N; ++i)
    {
        const T offset = h * (direction[i] / length);
        plus[i] += offset;
        minus[i] -= offset;
    }
    return (f(plus) - f(minus)) / (2 * h);
}
}
