#pragma once
#include "Raven/Math/Random/RandomEngine.h"
#include <concepts>
#include <cstddef>
namespace Raven::math
{
// モンテカルロ積分の結果です。m_StandardError は標本標準偏差 / √n による推定標準誤差で、
// 真の誤差の確率的な目安です（約68%の確率で |真値 - m_Value| <= m_StandardError）。上限の保証ではありません。
template<std::floating_point T>
struct MonteCarloResult
{
    T m_Value = 0;
    T m_StandardError = 0;
    std::size_t m_SampleCount = 0;
};

// ∫_a^b f(x) dx を一様乱数 count 個で推定します。推定値は (b - a)·mean(f(xᵢ)) です。
// 分散は Welford 法で1パス計算します。count == 0 は m_SampleCount = 0 の結果（値 0）を返します。a > b なら符号が反転します。
template<std::floating_point T, RandomEngine E, class F>
[[nodiscard]] MonteCarloResult<T> MonteCarloIntegrate(E& engine, F&& f, T a, T b, std::size_t count);

// 重点サンプリング（Importance Sampling）による ∫ f(x) dx の推定です。推定値は mean(f(xᵢ)/pdf(xᵢ)) です。
// sample(engine) が確率密度 pdf に従う標本 x を返し、pdf(x) がその密度を返す必要があります。x の型は任意です。
// pdf(x) <= 0 の標本は寄与 0 として数えます（f がその点で 0 でない場合は推定が偏ります。pdf の台は f の台を覆う必要があります）。
// f に比例する pdf を選ぶと分散が 0 に近づきます。
template<std::floating_point T, RandomEngine E, class F, class TSampler, class TPdf>
[[nodiscard]] MonteCarloResult<T> ImportanceSamplingIntegrate(E& engine, F&& f, TSampler&& sample, TPdf&& pdf, std::size_t count);
}
#include "Raven/Math/Sampling/MonteCarlo.inl"
