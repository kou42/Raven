#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <concepts>
#include <cstdint>
namespace Raven::math
{
// 低食い違い点列（準乱数列）です。一様乱数より空間を均等に埋めるため、準モンテカルロ積分の誤差が小さくなります。
// すべて決定的で Seed を持ちません。値は [0, 1) です（float では丸めで 1 になる値を 1 直下へ切り下げます）。
// スクランブル（Owen scrambling 等）は行いません。

// Halton 列が対応する最大次元数です（最初の32個の素数を基数に使います）。
inline constexpr std::uint32_t HaltonMaxDimension = 32;

// Sobol 列が対応する最大次元数です。方向数は Joe と Kuo の new-joe-kuo-6.21201 の先頭16次元です
// （Joe, Kuo, "Constructing Sobol sequences with better two-dimensional projections", 2008）。
inline constexpr std::uint32_t SobolMaxDimension = 16;

// index の base 進表記の桁を小数点の反対側へ折り返した値（van der Corput 列）です。base < 2 は 0 を返します。
template<std::floating_point T>
[[nodiscard]] T RadicalInverse(std::uint64_t index, std::uint32_t base);

// Halton 列の index 番目の点の dimension 次元目（0 始まり、基数は dimension 番目の素数）です。
// dimension >= HaltonMaxDimension は 0 を返します。高次元では隣接する素数の次元間に相関が出やすい点に注意してください。
template<std::floating_point T>
[[nodiscard]] T Halton(std::uint64_t index, std::uint32_t dimension);

// Halton 列の index 番目の N 次元点です（N <= HaltonMaxDimension）。
template<std::floating_point T, std::size_t N>
requires (N >= 1 && N <= HaltonMaxDimension)
[[nodiscard]] DenseVector<T, N> HaltonPoint(std::uint64_t index);

// 点数 count の Hammersley 点集合の index 番目の N 次元点です。
// 0次元目が index / count、残りが基数 2, 3, 5, ... の RadicalInverse です。点数を事前に決める必要があります。
// count == 0 または index >= count は全成分 0 を返します。
template<std::floating_point T, std::size_t N>
requires (N >= 1 && N <= HaltonMaxDimension + 1)
[[nodiscard]] DenseVector<T, N> HammersleyPoint(std::uint64_t index, std::uint64_t count);

// Sobol 列の index 番目の点の dimension 次元目です（Gray code 順、32bit 精度）。
// 0 次元目は基数2の van der Corput 列です。scipy.stats.qmc.Sobol(scramble=False) と同じ点を同じ順に返します。
// dimension >= SobolMaxDimension は 0 を返します。index は 2^32 未満まで有効です（それ以上は周期的に繰り返します）。
template<std::floating_point T>
[[nodiscard]] T Sobol(std::uint32_t index, std::uint32_t dimension);

// Sobol 列の index 番目の N 次元点です（N <= SobolMaxDimension）。
template<std::floating_point T, std::size_t N>
requires (N >= 1 && N <= SobolMaxDimension)
[[nodiscard]] DenseVector<T, N> SobolPoint(std::uint32_t index);
}
#include "Raven/Math/Sampling/LowDiscrepancy.inl"
