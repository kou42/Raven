#pragma once

#include "Raven/AI/Core/AiStatus.h"

#include <concepts>
#include <span>

namespace Raven::ai
{
// 絶対値の大きいlogitでも桁あふれしない形に変形した関数です。入力が有限なら結果も有限です。

// 1 / (1 + exp(-x))
template<std::floating_point T>
[[nodiscard]] T Sigmoid(T x);

// log(1 + exp(x))
template<std::floating_point T>
[[nodiscard]] T Softplus(T x);

// logitに対する二値交差エントロピー log(1 + exp(logit)) - target·logit です。targetは[0, 1]を前提とします。
template<std::floating_point T>
[[nodiscard]] T BinaryCrossEntropyWithLogit(T logit, T target);

// log Σ exp(values)。空、NaN、Infを拒否し、失敗した場合はresultを変更しません。
template<std::floating_point T>
[[nodiscard]] AiStatus LogSumExp(std::span<const T> values, T& result);

// softmaxです。allowedが空なら全要素を使い、空でなければfalseの要素の確率を0にします。
// すべてがfalseの場合は選べる行動がないためInvalidInputを返します。失敗した場合はprobabilitiesを変更しません。
template<std::floating_point T>
[[nodiscard]] AiStatus Softmax(std::span<const T> logits, std::span<const bool> allowed, std::span<T> probabilities);
}
#include "Raven/AI/Numerics/StableMath.inl"
