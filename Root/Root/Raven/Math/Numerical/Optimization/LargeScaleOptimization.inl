#pragma once

#include <algorithm>
#include <cmath>

namespace Raven::math
{
namespace detail
{
// 既存の DenseDot と同じ fma の逐次和です。固定次元 LBFGS と同じ丸めで計算するため、総和の順序と演算を揃えています。
template<std::floating_point T>
T LargeScaleDot(std::span<const T> left, std::span<const T> right)
{
    T sum = 0;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        sum = std::fma(left[i], right[i], sum);
    }
    return sum;
}

// 既存の DenseNorm2 と同じく最大絶対値で割ってから二乗和を取り、オーバーフロー・アンダーフローを避けます。
template<std::floating_point T>
T LargeScaleNorm2(std::span<const T> values)
{
    T scale = 0;
    for (const T value : values)
    {
        scale = std::max(scale, std::abs(value));
    }
    if (scale == 0 || std::isfinite(scale) == false)
    {
        return scale;
    }
    T sum = 0;
    for (const T value : values)
    {
        const T scaled = value / scale;
        sum = std::fma(scaled, scaled, sum);
    }
    return scale * std::sqrt(sum);
}

template<std::floating_point T>
bool LargeScaleFinite(std::span<const T> values)
{
    return std::all_of(values.begin(), values.end(), [](T value)
    {
        return std::isfinite(value);
    });
}
}
}
