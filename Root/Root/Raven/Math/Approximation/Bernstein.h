#pragma once

#include "Raven/Math/Precision/Interval.h"

#include <span>
#include <vector>

namespace Raven::math
{
template<std::floating_point T>
struct BernsteinSplit
{
    std::vector<T> m_Left;
    std::vector<T> m_Right;
};

// N 個の係数は次数 N-1 の制御点順です。t は [0,1]。空や非有限値は失敗です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> EvaluateBernstein(std::span<const T> coefficients, T t);

// 左を [0,t]、右を [t,1] の各区間から [0,1] に再パラメータ化します。
template<std::floating_point T>
[[nodiscard]] std::optional<BernsteinSplit<T>> SplitBernstein(std::span<const T> coefficients, T t);

// 区間 de Casteljau と制御点の凸包から保守的な値域を返します。
// 丸めや同じ t の反復使用により、真の値域より大きくなり得ます。
template<std::floating_point T>
[[nodiscard]] std::optional<Interval<T>> BoundBernstein(
    std::span<const T> coefficients, const Interval<T>& parameter);
}

#include "Raven/Math/Approximation/Bernstein.inl"
