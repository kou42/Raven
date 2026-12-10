#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <concepts>
namespace Raven::math
{
// 任意のノイズ関数の勾配を中心差分 (f(p + h·eᵢ) - f(p - h·eᵢ)) / 2h で求めます（打ち切り誤差 O(h²)）。
// 解析的な勾配がない Simplex / Value / Worley / fBm などに使います。Perlin には解析的な PerlinNoiseWithGradient があります。
// h が小さすぎると丸め誤差が増えるため、ノイズの格子間隔 1 に対して 1e-4（double）程度を目安にしてください。h <= 0 は零ベクトルを返します。
template<std::floating_point T, class F>
[[nodiscard]] DenseVector<T, 2> NoiseGradient(F&& noise, T x, T y, T h);

template<std::floating_point T, class F>
[[nodiscard]] DenseVector<T, 3> NoiseGradient(F&& noise, T x, T y, T z, T h);
}
#include "Raven/Math/Noise/NoiseGradient.inl"
