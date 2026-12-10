#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <concepts>
#include <cstdint>
namespace Raven::math
{
// 勾配ノイズ（Perlin / Simplex）です。格子点ごとに Seed とハッシュで勾配ベクトルを選び、
// 格子点からの変位との内積を滑らかに補間します。整数格子点上の値は常に 0 です（Perlin）。
// 座標は int32 の格子範囲（おおよそ ±2^31）で有効です。
// 出力範囲の正規化は下記の各関数のコメントを参照してください。厳密な [-1, 1] は保証しません。

// ノイズ値と解析的な勾配の組です。
template<std::floating_point T, std::size_t N>
struct NoiseSample
{
    T m_Value = 0;
    DenseVector<T, N> m_Gradient{};
};

// 2次元 Perlin ノイズ（Perlin, "Improving Noise", 2002 の5次 fade を使用）。値と1階微分が連続（C¹）です（2階微分も連続な C²）。
// 勾配は8方向の単位ベクトルです。全勾配がセル中心から各隅への方向を向いたときにセル中心で取る値 √n/2（n = 2）で割り、[-1, 1] 程度に正規化します。
template<std::floating_point T>
[[nodiscard]] T PerlinNoise(T x, T y, std::uint32_t seed = 0);

// 3次元 Perlin ノイズです。勾配は参照実装と同じ立方体の12辺方向 (±1, ±1, 0) 等（長さ √2）で、
// 同じ考え方の値 √2·√3/2（勾配長 √2、n = 3）で割ります。勾配が12方向に限られるためこの値には達せず、ランダムな400万点の標本では最大絶対値が約 0.82 でした。
template<std::floating_point T>
[[nodiscard]] T PerlinNoise(T x, T y, T z, std::uint32_t seed = 0);

// Perlin ノイズの値と解析的な勾配です。値は PerlinNoise と一致します。
template<std::floating_point T>
[[nodiscard]] NoiseSample<T, 2> PerlinNoiseWithGradient(T x, T y, std::uint32_t seed = 0);

template<std::floating_point T>
[[nodiscard]] NoiseSample<T, 3> PerlinNoiseWithGradient(T x, T y, T z, std::uint32_t seed = 0);

// 2次元 Simplex ノイズ（Perlin 2001、実装は Gustavson, "Simplex noise demystified", 2005 の構造）。
// 各頂点の寄与 (0.5 - r²)⁴·(g·d) は r² = 0.5 で値・1階微分とも 0 になるため連続です。
// 正規化係数は数値探索で求めた最大絶対値の逆数を切り下げた値です（GradientNoise.inl の SimplexScale2D を参照）。
template<std::floating_point T>
[[nodiscard]] T SimplexNoise(T x, T y, std::uint32_t seed = 0);

// 3次元 Simplex ノイズです。寄与の半径を 0.6 ではなく 0.5 にしています。
// 0.6（Gustavson の原典）では寄与が隣の単体まで届かず、単体の境界で値が不連続になるためです。
template<std::floating_point T>
[[nodiscard]] T SimplexNoise(T x, T y, T z, std::uint32_t seed = 0);

namespace detail
{
// 周期付き Perlin ノイズの実装です。period が 0 以下の軸は周期化しません。TileableNoise からも使います。
template<std::floating_point T>
NoiseSample<T, 2> PerlinNoise2D(T x, T y, std::uint32_t seed, std::int32_t periodX, std::int32_t periodY);

template<std::floating_point T>
NoiseSample<T, 3> PerlinNoise3D(T x, T y, T z, std::uint32_t seed, std::int32_t periodX, std::int32_t periodY, std::int32_t periodZ);
}
}
#include "Raven/Math/Noise/GradientNoise.inl"
