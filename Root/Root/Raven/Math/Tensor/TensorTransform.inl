#pragma once
#include <cmath>
namespace Raven::math::tensor
{
namespace detail
{
// 四階 Tensor の第 axis 軸に行列 M を作用させます: out[..., i, ...] = Σp M[i][p] in[..., p, ...]。
template<class T, std::size_t N>
constexpr Tensor<T, N, N, N, N> ApplyOnAxis(const Matrix<T, N>& m, const Tensor<T, N, N, N, N>& value, std::size_t axis)
{
    using Fourth = Tensor<T, N, N, N, N>;
    Fourth result;
    for (std::size_t linear = 0; linear < Fourth::Size; ++linear)
    {
        auto index = Fourth::MultiIndex(linear);
        const std::size_t row = index[axis];
        T sum{};
        for (std::size_t p = 0; p < N; ++p)
        {
            index[axis] = p;
            sum = sum + m[row][p] * value[index];
        }
        result.m_Values[linear] = sum;
    }
    return result;
}
}

template<std::floating_point T, std::size_t N>
bool IsOrthogonal(const Matrix<T, N>& q, T relativeTolerance)
{
    const Matrix<T, N> product = q.Transposed() * q;
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            const T expected = i == j ? T(1) : T(0);
            // NaN は比較が偽になるため、「許容値以下でない」として不合格にします。
            if ((std::abs(product[i][j] - expected) <= relativeTolerance) == false)
            {
                return false;
            }
        }
    }
    return true;
}

template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr Matrix<T, N> RotateTensor(const Matrix<T, N>& q, const Matrix<T, N>& value)
{
    return q * value * q.Transposed();
}

template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr Matrix<T, N> InverseRotateTensor(const Matrix<T, N>& q, const Matrix<T, N>& value)
{
    return q.Transposed() * value * q;
}

template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr Tensor<T, N, N, N, N> RotateTensor(const Matrix<T, N>& q, const Tensor<T, N, N, N, N>& value)
{
    // 4 重和 Σpqrs を一度に取ると O(N⁸) なので、軸ごとに分けて O(4 N⁵) にします（和の順序を入れ替えても値は同じ）。
    Tensor<T, N, N, N, N> result = value;
    for (std::size_t axis = 0; axis < 4; ++axis)
    {
        result = detail::ApplyOnAxis(q, result, axis);
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr Tensor<T, N, N, N, N> InverseRotateTensor(const Matrix<T, N>& q, const Tensor<T, N, N, N, N>& value)
{
    const Matrix<T, N> transposed = q.Transposed();
    Tensor<T, N, N, N, N> result = value;
    for (std::size_t axis = 0; axis < 4; ++axis)
    {
        result = detail::ApplyOnAxis(transposed, result, axis);
    }
    return result;
}
}
