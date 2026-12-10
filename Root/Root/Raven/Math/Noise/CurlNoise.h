#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <concepts>
#include <cstdint>
namespace Raven::math
{
// Curl ノイズ（Bridson, Hourihan, Nordenstam, "Curl-Noise for Procedural Fluid Flow", 2007）です。
// ポテンシャル場の回転（curl）として速度場を作るため、発散 ∇·v = 0（非圧縮）が解析的に成り立ちます。
// パーティクルの流れ場などに使います。

// 2次元: スカラーポテンシャル ψ の回転 v = (∂ψ/∂y, -∂ψ/∂x) です。ψ は Perlin ノイズで、解析的な勾配を使うため発散は丸め誤差の範囲で 0 です。
template<std::floating_point T>
[[nodiscard]] DenseVector<T, 2> PerlinCurlNoise(T x, T y, std::uint32_t seed = 0);

// 3次元: ベクトルポテンシャル ψ = (ψ₁, ψ₂, ψ₃) の回転 ∇×ψ です。
// 3成分は Seed を seed, seed + 1, seed + 2 にした独立な Perlin ノイズで、解析的な勾配を使います。
template<std::floating_point T>
[[nodiscard]] DenseVector<T, 3> PerlinCurlNoise(T x, T y, T z, std::uint32_t seed = 0);

// 任意のスカラーポテンシャル potential(x, y) の回転を中心差分（刻み h）で求めます。
// 差分近似のため発散は厳密に 0 ではなく O(h²) の誤差を持ちます。h <= 0 は零ベクトルを返します。
template<std::floating_point T, class F>
[[nodiscard]] DenseVector<T, 2> CurlNoise(F&& potential, T x, T y, T h);

// 任意のベクトルポテンシャル potential(x, y, z) -> DenseVector<T, 3> の回転を中心差分で求めます。
template<std::floating_point T, class F>
[[nodiscard]] DenseVector<T, 3> CurlNoise(F&& potential, T x, T y, T z, T h);
}
#include "Raven/Math/Noise/CurlNoise.inl"
