#pragma once
#include <concepts>
#include <cstdint>
namespace Raven::math
{
// 複数オクターブのノイズを重ねる設定です。オクターブ k の周波数は m_Lacunarity^k、振幅は m_Gain^k です。
template<std::floating_point T>
struct FractalSettings
{
    std::uint32_t m_Octaves = 5;
    T m_Lacunarity = 2;
    T m_Gain = T(0.5);
};

// 以下の関数は noise(x, y) / noise(x, y, z) を呼べる任意の callable（PerlinNoise・SimplexNoise・ValueNoise を包んだラムダ等）を受け取ります。
// 結果は振幅の総和で割って正規化するため、オクターブ数や Gain を変えても値域がおおよそ保たれます。
// m_Octaves == 0 または振幅の総和が 0 以下の場合は 0 を返します。

// fBm（fractional Brownian motion）: Σ gain^k · noise(lacunarity^k · p) / Σ gain^k。noise が [-1, 1] なら結果も [-1, 1] です。
template<std::floating_point T, class F>
[[nodiscard]] T Fbm(F&& noise, T x, T y, const FractalSettings<T>& settings = {});

template<std::floating_point T, class F>
[[nodiscard]] T Fbm(F&& noise, T x, T y, T z, const FractalSettings<T>& settings = {});

// Turbulence（Perlin 1985）: |noise| を重ねます。noise が [-1, 1] なら結果は [0, 1] です。
// 絶対値の折り返しで noise = 0 の位置に折り目（1階微分の不連続）ができます。
template<std::floating_point T, class F>
[[nodiscard]] T Turbulence(F&& noise, T x, T y, const FractalSettings<T>& settings = {});

template<std::floating_point T, class F>
[[nodiscard]] T Turbulence(F&& noise, T x, T y, T z, const FractalSettings<T>& settings = {});

// Ridged ノイズ: (1 - |noise|)² を重ね、noise = 0 の位置を鋭い尾根にします。noise が [-1, 1] なら結果は [0, 1] です。
// Musgrave の ridged multifractal にある前オクターブによる重み付けは行わない単純な形です。
template<std::floating_point T, class F>
[[nodiscard]] T RidgedNoise(F&& noise, T x, T y, const FractalSettings<T>& settings = {});

template<std::floating_point T, class F>
[[nodiscard]] T RidgedNoise(F&& noise, T x, T y, T z, const FractalSettings<T>& settings = {});

// ドメインワープ: p' = p + strength · (noise(p + o₁), noise(p + o₂)) として noise(p') を返します（Quilez, "Domain Warping"）。
// オフセット o₁, o₂ は各成分のノイズ場を互いに無相関にするための固定値です（値自体に意味はありません）。strength = 0 なら noise(p) と一致します。
template<std::floating_point T, class F>
[[nodiscard]] T DomainWarp(F&& noise, T x, T y, T strength);

template<std::floating_point T, class F>
[[nodiscard]] T DomainWarp(F&& noise, T x, T y, T z, T strength);
}
#include "Raven/Math/Noise/FractalNoise.inl"
