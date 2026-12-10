#pragma once
#include "Raven/Math/Random/RandomDistribution.h"
#include <cmath>
namespace Raven::math
{
namespace detail
{
// 重みが有効なら合計を、不正なら nullopt を返します。
template<std::floating_point T>
std::optional<T> ValidWeightSum(std::span<const T> weights)
{
    if (weights.empty() == true)
    {
        return std::nullopt;
    }
    T total = 0;
    for (const T weight : weights)
    {
        if (std::isfinite(weight) == false || weight < 0)
        {
            return std::nullopt;
        }
        total += weight;
    }
    if (std::isfinite(total) == false || total <= 0)
    {
        return std::nullopt;
    }
    return total;
}
}

template<std::floating_point T, RandomEngine E>
std::optional<std::size_t> WeightedRandomIndex(E& engine, std::span<const T> weights)
{
    const std::optional<T> total = detail::ValidWeightSum(weights);
    if (total.has_value() == false)
    {
        return std::nullopt;
    }
    const T target = Random01<T>(engine) * total.value();
    T cumulative = 0;
    std::size_t lastPositive = 0;
    for (std::size_t i = 0; i < weights.size(); ++i)
    {
        if (weights[i] <= 0)
        {
            continue;
        }
        cumulative += weights[i];
        lastPositive = i;
        if (target < cumulative)
        {
            return i;
        }
    }
    // 累積和の丸め誤差で target が最後の累積和以上になった場合は、最後の正の重みを返します（重み0の添字は返しません）。
    return lastPositive;
}

template<std::floating_point T>
bool AliasTable<T>::Build(std::span<const T> weights)
{
    m_Probability.clear();
    m_Alias.clear();
    m_Normalized.clear();
    const std::optional<T> total = detail::ValidWeightSum(weights);
    if (total.has_value() == false)
    {
        return false;
    }
    const std::size_t count = weights.size();
    m_Probability.resize(count);
    m_Alias.resize(count);
    m_Normalized.resize(count);
    // 各重みを平均が1になるよう拡大し、1未満の列（small）を1以上の列（large）の余りで埋めます。
    std::vector<T> scaled(count);
    std::vector<std::size_t> small;
    std::vector<std::size_t> large;
    small.reserve(count);
    large.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        m_Normalized[i] = weights[i] / total.value();
        scaled[i] = m_Normalized[i] * static_cast<T>(count);
        if (scaled[i] < 1)
        {
            small.push_back(i);
        }
        else
        {
            large.push_back(i);
        }
    }
    while (small.empty() == false && large.empty() == false)
    {
        const std::size_t lessIndex = small.back();
        small.pop_back();
        const std::size_t moreIndex = large.back();
        m_Probability[lessIndex] = scaled[lessIndex];
        m_Alias[lessIndex] = moreIndex;
        // Vose の安定化: 余りを (a + b) - 1 の順で計算し、丸め誤差の蓄積を抑えます。
        scaled[moreIndex] = (scaled[moreIndex] + scaled[lessIndex]) - 1;
        if (scaled[moreIndex] < 1)
        {
            large.pop_back();
            small.push_back(moreIndex);
        }
    }
    // 残った列は丸め誤差がなければ厳密に1です。誤差で片側に残った列も確率1として扱います。
    for (const std::size_t index : large)
    {
        m_Probability[index] = 1;
        m_Alias[index] = index;
    }
    for (const std::size_t index : small)
    {
        m_Probability[index] = 1;
        m_Alias[index] = index;
    }
    return true;
}

template<std::floating_point T>
template<RandomEngine E>
std::optional<std::size_t> AliasTable<T>::Sample(E& engine) const
{
    if (m_Probability.empty() == true)
    {
        return std::nullopt;
    }
    const std::size_t column = RandomRangeInt<std::size_t>(engine, 0, m_Probability.size() - 1);
    const T u = Random01<T>(engine);
    return u < m_Probability[column] ? column : m_Alias[column];
}

template<std::floating_point T>
T AliasTable<T>::GetProbability(std::size_t index) const
{
    if (index >= m_Normalized.size())
    {
        return 0;
    }
    return m_Normalized[index];
}

template<std::floating_point T>
std::size_t AliasTable<T>::GetSize() const noexcept
{
    return m_Probability.size();
}

template<std::floating_point T>
bool AliasTable<T>::IsEmpty() const noexcept
{
    return m_Probability.empty();
}
}
