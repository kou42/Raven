#pragma once
#include <concepts>
#include <cstdint>
namespace Raven::math
{
// Worley ノイズ（セルラーノイズ、Worley, "A Cellular Texture Basis Function", 1996）の結果です。
// m_F1 は最も近い特徴点までの距離、m_F2 は2番目に近い特徴点までの距離です（ユークリッド距離、m_F1 <= m_F2）。
template<std::floating_point T>
struct WorleyResult
{
    T m_F1 = 0;
    T m_F2 = 0;
};

// 2次元 Worley ノイズです。単位格子の各セルに Seed とハッシュで決まる特徴点を1個置きます。
// 周囲 5×5 セルを調べます。点を含むセルの特徴点までの距離は √2 以下で、3セル以上離れたセルの特徴点は距離 2 以上のため、
// F1 は厳密です。F2 も、隣接セルの特徴点までの距離が √(1.5² + 1²) ≈ 1.80 以下に収まるため厳密です。
// m_F1 は 0 から √2 の範囲です。
template<std::floating_point T>
[[nodiscard]] WorleyResult<T> WorleyNoise(T x, T y, std::uint32_t seed = 0);

// 3次元 Worley ノイズです。周囲 5×5×5 セルを調べます。F1 は2次元と同じ理由で厳密です（自セルの特徴点まで √3 以下 < 2）。
// F2 は、隣接セルの特徴点までの距離の上限 √(1.5² + 1² + 1²) ≈ 2.06 が 2 を超えるため、まれに 3 セル先の点を見落とす可能性があり、
// 厳密性を保証しません。
template<std::floating_point T>
[[nodiscard]] WorleyResult<T> WorleyNoise(T x, T y, T z, std::uint32_t seed = 0);

// 2次元 Value ノイズです。格子点ごとに [-1, 1) の乱数値を置き、5次 fade で補間します。値は [-1, 1) に収まり、C² 連続です。
// 勾配ノイズより格子の形が見えやすい代わりに、格子点上でも 0 にならず計算が軽量です。
template<std::floating_point T>
[[nodiscard]] T ValueNoise(T x, T y, std::uint32_t seed = 0);

template<std::floating_point T>
[[nodiscard]] T ValueNoise(T x, T y, T z, std::uint32_t seed = 0);
}
#include "Raven/Math/Noise/CellularNoise.inl"
