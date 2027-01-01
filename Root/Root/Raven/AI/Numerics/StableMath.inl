#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Raven::ai
{
template<std::floating_point T>
T Sigmoid(T x)
{
    // expの引数を常に0以下にして、桁あふれを防ぎます。
    if (x >= T(0))
    {
        return T(1) / (T(1) + std::exp(-x));
    }
    const T exponential = std::exp(x);
    return exponential / (T(1) + exponential);
}

template<std::floating_point T>
T Softplus(T x)
{
    return std::max(x, T(0)) + std::log1p(std::exp(-std::abs(x)));
}

template<std::floating_point T>
T BinaryCrossEntropyWithLogit(T logit, T target)
{
    // Softplus(logit) - target·logit をそのまま計算すると、logitが大きく正解が1のときに同程度の値の差で桁落ちします。
    // max(logit, 0) - target·logit を先にまとめることで、正解が0または1なら小さい損失の精度を保ちます。
    const T linear = logit >= T(0) ? (T(1) - target) * logit : -target * logit;
    return linear + std::log1p(std::exp(-std::abs(logit)));
}

template<std::floating_point T>
AiStatus LogSumExp(std::span<const T> values, T& result)
{
    if (values.empty())
    {
        return AiStatus::InvalidInput;
    }
    for (const T value : values)
    {
        if (std::isfinite(value) == false)
        {
            return AiStatus::NonFiniteInput;
        }
    }
    const T maximum = *std::max_element(values.begin(), values.end());
    T sum = 0;
    for (const T value : values)
    {
        sum += std::exp(value - maximum);
    }
    const T output = maximum + std::log(sum);
    if (std::isfinite(output) == false)
    {
        return AiStatus::NumericalFailure;
    }
    result = output;
    return AiStatus::Success;
}

template<std::floating_point T>
AiStatus Softmax(std::span<const T> logits, std::span<const bool> allowed, std::span<T> probabilities)
{
    if (logits.empty())
    {
        return AiStatus::InvalidInput;
    }
    if (probabilities.size() != logits.size() || (allowed.empty() == false && allowed.size() != logits.size()))
    {
        return AiStatus::ShapeMismatch;
    }
    const auto logitBegin = reinterpret_cast<std::uintptr_t>(logits.data());
    const auto outputBegin = reinterpret_cast<std::uintptr_t>(probabilities.data());
    if (logitBegin < outputBegin + probabilities.size_bytes() && outputBegin < logitBegin + logits.size_bytes())
    {
        return AiStatus::AliasedOutput;
    }

    const auto isAllowed = [allowed](std::size_t index)
    {
        return allowed.empty() || allowed[index];
    };
    bool hasAllowed = false;
    T maximum = 0;
    for (std::size_t index = 0; index < logits.size(); ++index)
    {
        // 使わない要素も検査します。NaNを出したモデルを、maskで隠れた場合だけ成功にしないためです。
        if (std::isfinite(logits[index]) == false)
        {
            return AiStatus::NonFiniteInput;
        }
        if (isAllowed(index))
        {
            maximum = hasAllowed ? std::max(maximum, logits[index]) : logits[index];
            hasAllowed = true;
        }
    }
    if (hasAllowed == false)
    {
        return AiStatus::InvalidInput;
    }

    T sum = 0;
    for (std::size_t index = 0; index < logits.size(); ++index)
    {
        probabilities[index] = isAllowed(index) ? std::exp(logits[index] - maximum) : T(0);
        sum += probabilities[index];
    }
    // 最大の要素がexp(0) = 1になるため、sumは必ず1以上です。
    for (T& probability : probabilities)
    {
        probability /= sum;
    }
    return AiStatus::Success;
}

template<std::floating_point T>
AiStatus CategoricalCrossEntropyWithLogits(std::span<const T> logits, std::size_t target, T& loss, std::span<T> gradient)
{
    if (target >= logits.size())
    {
        return AiStatus::InvalidInput;
    }
    const AiStatus status = Softmax(logits, std::span<const bool>{}, gradient);
    if (status != AiStatus::Success)
    {
        return status;
    }
    const T maximum = *std::max_element(logits.begin(), logits.end());
    // 正解以外の和を別に求めます。正解の確率が1に近いときに、1との差や対数で小さい値を失わないためです。
    T otherExponentials = 0;
    T otherProbabilities = 0;
    for (std::size_t index = 0; index < logits.size(); ++index)
    {
        if (index != target)
        {
            otherExponentials += std::exp(logits[index] - maximum);
            otherProbabilities += gradient[index];
        }
    }
    const T margin = maximum - logits[target];
    const T output = margin + std::log1p(otherExponentials + std::expm1(-margin));
    if (std::isfinite(output) == false)
    {
        return AiStatus::NumericalFailure;
    }
    gradient[target] = -otherProbabilities;
    loss = output;
    return AiStatus::Success;
}

template<std::floating_point T>
AiStatus SelectCategory(std::span<const T> logits, std::span<const bool> allowed, std::size_t& category)
{
    if (logits.empty())
    {
        return AiStatus::InvalidInput;
    }
    if (allowed.empty() == false && allowed.size() != logits.size())
    {
        return AiStatus::ShapeMismatch;
    }
    std::size_t selected = logits.size();
    for (std::size_t index = 0; index < logits.size(); ++index)
    {
        // 使わない要素も検査する理由はSoftmaxと同じです。
        if (std::isfinite(logits[index]) == false)
        {
            return AiStatus::NonFiniteInput;
        }
        if ((allowed.empty() || allowed[index]) && (selected == logits.size() || logits[index] > logits[selected]))
        {
            selected = index;
        }
    }
    if (selected == logits.size())
    {
        return AiStatus::InvalidInput;
    }
    category = selected;
    return AiStatus::Success;
}
}
