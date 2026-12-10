#pragma once
#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
namespace Raven::math
{
// 記述統計量です。入力は std::span で受け取り、所有しません。
// 空入力など統計量が定義されない場合は nullopt を返します（Sum だけは空和 0 を返します）。
// 入力に NaN を含む場合の結果は未規定です（順序統計量は並べ替えの比較が破綻するため）。±∞ は浮動小数点演算どおりに伝播します。

// 分散・共分散の母集団／標本の区別です。
enum class VarianceKind
{
    // n で割ります。データ全体が母集団そのものの場合です。
    Population,
    // n - 1 で割ります（Bessel 補正）。データが母集団からの標本で、母分散の不偏推定量が必要な場合です。
    Sample,
};

// 総和です。Neumaier の補償加算（改良 Kahan 加算）で丸め誤差の蓄積を抑えます。空入力は 0 です。
// 補償項は演算順序に依存するため、-ffast-math や /fp:fast のように結合則による並べ替えを許す設定では最適化で消え、効果がなくなります
// （clang -ffast-math でテストの補償加算の項目が失敗することを確認済み。Raven の vcxproj は /fp:precise です）。
template<std::floating_point T>
[[nodiscard]] T Sum(std::span<const T> values);

// 算術平均です（補償加算の総和 / n）。
template<std::floating_point T>
[[nodiscard]] std::optional<T> Mean(std::span<const T> values);

// 重み付き平均 Σwᵢxᵢ / Σwᵢ です。要素数の不一致、負または非有限の重み、重みの総和 0 は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> WeightedMean(std::span<const T> values, std::span<const T> weights);

// 中央値です。要素数が偶数なら中央2値の平均です。入力をコピーして部分ソートするため O(n) の作業領域を確保します。
template<std::floating_point T>
[[nodiscard]] std::optional<T> Median(std::span<const T> values);

// 最頻値です。同数の場合は最小の値を返します。値の比較は == で行うため、離散値（整数）に向きます。
template<class T>
requires std::totally_ordered<T>
[[nodiscard]] std::optional<T> Mode(std::span<const T> values);

// 分散です。平均を先に求める2パス法に補正項 (Σdᵢ)²/n を加えた修正2パス法で、
// Σx² - (Σx)²/n の1パス式で起きる桁落ち（大きなオフセットを持つデータ）を避けます。
// Population は n >= 1、Sample は n >= 2 が必要です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> Variance(std::span<const T> values, VarianceKind kind);

// 標準偏差 √Variance です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> StandardDeviation(std::span<const T> values, VarianceKind kind);

// 二乗平均平方根 √(Σx²/n) です。最大絶対値で正規化してから二乗するため、中間結果の overflow / underflow を避けます。
template<std::floating_point T>
[[nodiscard]] std::optional<T> RootMeanSquare(std::span<const T> values);

// 共分散です。x と y の要素数が異なる場合は nullopt です。必要な要素数は Variance と同じです。
template<std::floating_point T>
[[nodiscard]] std::optional<T> Covariance(std::span<const T> x, std::span<const T> y, VarianceKind kind);

// Pearson の相関係数 cov(x, y) / (σx·σy) です。結果は丸め誤差を除き [-1, 1] で、範囲外に出た場合は丸め込みます。
// 要素数の不一致、n < 2、どちらかの分散が 0 の場合は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> Correlation(std::span<const T> x, std::span<const T> y);

// 分位数です。ソート済みの値 v₀..v_(n-1) に対し h = (n - 1)·q として v_⌊h⌋ と v_⌈h⌉ を線形補間します
// （Hyndman-Fan の Type 7。numpy.quantile と R の既定と同じ定義）。q は [0, 1] で、範囲外・NaN は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<T> Quantile(std::span<const T> values, T q);

// パーセンタイルです。Quantile(values, percent / 100) と同じです（percent は [0, 100]）。
template<std::floating_point T>
[[nodiscard]] std::optional<T> Percentile(std::span<const T> values, T percent);
}
#include "Raven/Math/Statistics/DescriptiveStatistics.inl"
