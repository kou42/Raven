#pragma once
#include <algorithm>
#include <array>
#include <cmath>
namespace Raven::math::tensor
{
namespace detail
{
// 添字 (i, j, k, l) を入れ替えた位置の成分と比べ、全成分が許容値内で一致するか判定します。
// permute は元の添字から比較相手の添字を作る関数です。
template<std::floating_point T, std::size_t N, class TPermute>
bool IsInvariantUnder(const Tensor<T, N, N, N, N>& value, T relativeTolerance, TPermute permute)
{
    using Fourth = Tensor<T, N, N, N, N>;
    T maxAbs = 0;
    for (const T& component : value.m_Values)
    {
        if (std::isfinite(component) == false)
        {
            return false;
        }
        maxAbs = std::max(maxAbs, std::abs(component));
    }
    const T limit = relativeTolerance * maxAbs;
    for (std::size_t linear = 0; linear < Fourth::Size; ++linear)
    {
        const std::array<std::size_t, 4> index = Fourth::MultiIndex(linear);
        if (std::abs(value.m_Values[linear] - value[permute(index)]) > limit)
        {
            return false;
        }
    }
    return true;
}
}

template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr Tensor<T, N, N, N, N> IdentityFourth()
{
    Tensor<T, N, N, N, N> result;
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            result(i, j, i, j) = T(1);
        }
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr Tensor<T, N, N, N, N> TransposerFourth()
{
    Tensor<T, N, N, N, N> result;
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            result(i, j, j, i) = T(1);
        }
    }
    return result;
}

template<FractionalElement T, std::size_t N>
constexpr Tensor<T, N, N, N, N> SymmetricIdentityFourth()
{
    Tensor<T, N, N, N, N> result;
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            // i == j では (i, i, i, i) に 1/2 が 2 回加わって 1 になります。
            result(i, j, i, j) = result(i, j, i, j) + T(1) / T(2);
            result(i, j, j, i) = result(i, j, j, i) + T(1) / T(2);
        }
    }
    return result;
}

template<std::floating_point T, std::size_t N>
bool HasMinorSymmetry(const Tensor<T, N, N, N, N>& value, T relativeTolerance)
{
    const bool isFirstPairSymmetric = detail::IsInvariantUnder(value, relativeTolerance, [](const std::array<std::size_t, 4>& index)
    {
        return std::array<std::size_t, 4>{index[1], index[0], index[2], index[3]};
    });
    if (isFirstPairSymmetric == false)
    {
        return false;
    }
    return detail::IsInvariantUnder(value, relativeTolerance, [](const std::array<std::size_t, 4>& index)
    {
        return std::array<std::size_t, 4>{index[0], index[1], index[3], index[2]};
    });
}

template<std::floating_point T, std::size_t N>
bool HasMajorSymmetry(const Tensor<T, N, N, N, N>& value, T relativeTolerance)
{
    return detail::IsInvariantUnder(value, relativeTolerance, [](const std::array<std::size_t, 4>& index)
    {
        return std::array<std::size_t, 4>{index[2], index[3], index[0], index[1]};
    });
}
}
