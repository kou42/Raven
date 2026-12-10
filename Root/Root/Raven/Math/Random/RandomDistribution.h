#pragma once
#include "Raven/Math/Random/RandomEngine.h"
#include <concepts>
#include <cstdint>
namespace Raven::math
{
// 乱数エンジンから各種分布の標本を生成する関数群です。
// std::normal_distribution などの標準分布はアルゴリズムが実装定義で、同じエンジン・同じ Seed でも
// MSVC と libstdc++ で異なる値になり得ます。ここでは使用アルゴリズムを固定し、プラットフォーム間で同じ列を返すことを契約とします。
// 各関数がエンジンから消費する乱数の個数もアルゴリズムの一部です（棄却法を使う関数は入力によって消費数が変わります）。
// 不正なパラメータ（非有限値、範囲外の確率など）は浮動小数点の結果では NaN、整数の結果では 0 を返します。

// [0, 1) の一様乱数です。double は上位53bit、float は上位24bitを使うため、表現可能な値は 2^-53（2^-24）間隔で等確率です。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] T Random01(E& engine);

// [minValue, maxValue) の一様実数です。minValue + (maxValue - minValue)·u の丸めで maxValue になる場合は、
// 半開区間の契約を守るため maxValue 直下の表現可能値へ切り下げます。minValue == maxValue なら minValue を返します。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] T RandomRange(E& engine, T minValue, T maxValue);

// [minValue, maxValue]（両端を含む）の一様整数です。剰余の偏りを棄却法で除くため、どの値も厳密に等確率です。
// minValue > maxValue の場合は入れ替えます。
template<std::integral TValue, RandomEngine E>
requires (std::same_as<TValue, bool> == false)
[[nodiscard]] TValue RandomRangeInt(E& engine, TValue minValue, TValue maxValue);

// 一様分布 U[a, b) です。RandomRange と同じ値を返します。平均 (a+b)/2、分散 (b-a)²/12。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] T SampleUniform(E& engine, T a, T b);

// 正規分布 N(mean, stddev²) です。Box-Muller 変換（一様乱数2個から1個を生成、もう1個は捨てる）を使います。
// 捨てる値をキャッシュしないのは、関数を状態なしに保ち、消費数を常に2個に固定するためです。stddev < 0 は NaN。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] T SampleNormal(E& engine, T mean = 0, T stddev = 1);

// 指数分布 Exp(rate) です（平均 1/rate、分散 1/rate²）。逆関数法 -log(1-u)/rate で、u ∈ [0,1) のため log(0) になりません。
// rate <= 0 は NaN。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] T SampleExponential(E& engine, T rate);

// ベルヌーイ分布です。確率 p で true を返します。p は [0, 1] に丸めます（NaN は false）。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] bool SampleBernoulli(E& engine, T p);

// 二項分布 B(n, p) です（平均 np、分散 np(1-p)）。
// 幾何分布の待ち時間を足し合わせる方法（第2待ち時間法）で、期待反復回数は n·min(p, 1-p) + 1 です。
// q^n を直接計算する逆関数法と違い、n が大きくても underflow しません。p が [0,1] 外または非有限なら 0 を返します。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] std::uint64_t SampleBinomial(E& engine, std::uint64_t n, T p);

// ポアソン分布 Po(lambda) です（平均・分散ともに lambda）。
// lambda < 10 は Knuth の乗算法、lambda >= 10 は Hörmann の PTRS（変換棄却法、1993）を使います。
// 乗算法は exp(-lambda) の underflow と O(lambda) の反復が問題になるため、大きな lambda では PTRS に切り替えます。
// lambda < 0 または非有限なら 0 を返します。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] std::uint64_t SamplePoisson(E& engine, T lambda);
}
#include "Raven/Math/Random/RandomDistribution.inl"
