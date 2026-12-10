#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
namespace Raven::math
{
namespace detail
{
// Neumaier の補償加算です。加算で失われた下位ビットを m_Compensation に貯め、最後に足し戻します。
// Kahan 加算と違い、加える値の方が累積和より大きい場合も失われる側を正しく選びます。
template<std::floating_point T>
struct CompensatedSum
{
    T m_Sum = 0;
    T m_Compensation = 0;

    void Add(T value)
    {
        const T next = m_Sum + value;
        if (std::abs(m_Sum) >= std::abs(value))
        {
            m_Compensation += (m_Sum - next) + value;
        }
        else
        {
            m_Compensation += (value - next) + m_Sum;
        }
        m_Sum = next;
    }

    T GetValue() const
    {
        return m_Sum + m_Compensation;
    }
};

template<std::floating_point T>
std::optional<T> DivideByDegreesOfFreedom(T squaredSum, std::size_t count, VarianceKind kind)
{
    const std::size_t minimum = kind == VarianceKind::Sample ? 2 : 1;
    if (count < minimum)
    {
        return std::nullopt;
    }
    const std::size_t divisor = kind == VarianceKind::Sample ? count - 1 : count;
    return squaredSum / static_cast<T>(divisor);
}

// 偏差積の和 Σ(xᵢ - x̄)(yᵢ - ȳ) を修正2パス法で求めます。補正項 (Σdxᵢ)(Σdyᵢ)/n は平均の丸め誤差を打ち消します。
template<std::floating_point T>
T CenteredProductSum(std::span<const T> x, std::span<const T> y, T meanX, T meanY)
{
    CompensatedSum<T> product;
    CompensatedSum<T> deviationX;
    CompensatedSum<T> deviationY;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const T dx = x[i] - meanX;
        const T dy = y[i] - meanY;
        product.Add(dx * dy);
        deviationX.Add(dx);
        deviationY.Add(dy);
    }
    return product.GetValue() - deviationX.GetValue() * deviationY.GetValue() / static_cast<T>(x.size());
}
}

template<std::floating_point T>
T Sum(std::span<const T> values)
{
    detail::CompensatedSum<T> sum;
    for (const T value : values)
    {
        sum.Add(value);
    }
    return sum.GetValue();
}

template<std::floating_point T>
std::optional<T> Mean(std::span<const T> values)
{
    if (values.empty() == true)
    {
        return std::nullopt;
    }
    return Sum(values) / static_cast<T>(values.size());
}

template<std::floating_point T>
std::optional<T> WeightedMean(std::span<const T> values, std::span<const T> weights)
{
    if (values.size() != weights.size() || values.empty() == true)
    {
        return std::nullopt;
    }
    detail::CompensatedSum<T> weightedSum;
    detail::CompensatedSum<T> weightSum;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (std::isfinite(weights[i]) == false || weights[i] < 0)
        {
            return std::nullopt;
        }
        weightedSum.Add(weights[i] * values[i]);
        weightSum.Add(weights[i]);
    }
    const T totalWeight = weightSum.GetValue();
    if (totalWeight <= 0)
    {
        return std::nullopt;
    }
    return weightedSum.GetValue() / totalWeight;
}

template<std::floating_point T>
std::optional<T> Median(std::span<const T> values)
{
    if (values.empty() == true)
    {
        return std::nullopt;
    }
    std::vector<T> copy(values.begin(), values.end());
    const std::size_t middle = copy.size() / 2;
    std::nth_element(copy.begin(), copy.begin() + static_cast<std::ptrdiff_t>(middle), copy.end());
    const T upper = copy[middle];
    if (copy.size() % 2 == 1)
    {
        return upper;
    }
    // nth_element 後、middle より前は upper 以下の値なので、その最大値が下側の中央値です。
    const T lower = *std::max_element(copy.begin(), copy.begin() + static_cast<std::ptrdiff_t>(middle));
    // (lower + upper)/2 は両者が大きいと overflow するため、差の半分を足します。
    return lower + (upper - lower) / T(2);
}

template<class T>
requires std::totally_ordered<T>
std::optional<T> Mode(std::span<const T> values)
{
    if (values.empty() == true)
    {
        return std::nullopt;
    }
    std::vector<T> sorted(values.begin(), values.end());
    std::sort(sorted.begin(), sorted.end());
    T best = sorted[0];
    std::size_t bestCount = 0;
    std::size_t runStart = 0;
    for (std::size_t i = 1; i <= sorted.size(); ++i)
    {
        if (i == sorted.size() || (sorted[i] == sorted[runStart]) == false)
        {
            const std::size_t runCount = i - runStart;
            // 昇順に走査し、同数では更新しないため、同数のときは最小の値が残ります。
            if (runCount > bestCount)
            {
                bestCount = runCount;
                best = sorted[runStart];
            }
            runStart = i;
        }
    }
    return best;
}

template<std::floating_point T>
std::optional<T> Variance(std::span<const T> values, VarianceKind kind)
{
    const std::optional<T> mean = Mean(values);
    if (mean.has_value() == false)
    {
        return std::nullopt;
    }
    const T squaredSum = detail::CenteredProductSum(values, values, mean.value(), mean.value());
    // 補正項の丸めで負になる場合に備えて 0 で下限を取ります。
    return detail::DivideByDegreesOfFreedom(std::max(T(0), squaredSum), values.size(), kind);
}

template<std::floating_point T>
std::optional<T> StandardDeviation(std::span<const T> values, VarianceKind kind)
{
    const std::optional<T> variance = Variance(values, kind);
    if (variance.has_value() == false)
    {
        return std::nullopt;
    }
    return std::sqrt(variance.value());
}

template<std::floating_point T>
std::optional<T> RootMeanSquare(std::span<const T> values)
{
    if (values.empty() == true)
    {
        return std::nullopt;
    }
    T maxAbs = 0;
    for (const T value : values)
    {
        maxAbs = std::max(maxAbs, std::abs(value));
    }
    if (maxAbs == 0 || std::isfinite(maxAbs) == false)
    {
        return maxAbs;
    }
    detail::CompensatedSum<T> sum;
    for (const T value : values)
    {
        const T scaled = value / maxAbs;
        sum.Add(scaled * scaled);
    }
    return maxAbs * std::sqrt(sum.GetValue() / static_cast<T>(values.size()));
}

template<std::floating_point T>
std::optional<T> Covariance(std::span<const T> x, std::span<const T> y, VarianceKind kind)
{
    if (x.size() != y.size())
    {
        return std::nullopt;
    }
    const std::optional<T> meanX = Mean(x);
    const std::optional<T> meanY = Mean(y);
    if (meanX.has_value() == false || meanY.has_value() == false)
    {
        return std::nullopt;
    }
    return detail::DivideByDegreesOfFreedom(detail::CenteredProductSum(x, y, meanX.value(), meanY.value()), x.size(), kind);
}

template<std::floating_point T>
std::optional<T> Correlation(std::span<const T> x, std::span<const T> y)
{
    if (x.size() != y.size() || x.size() < 2)
    {
        return std::nullopt;
    }
    const T meanX = Mean(x).value();
    const T meanY = Mean(y).value();
    // 母集団・標本の除数は分子と分母で打ち消し合うため、偏差積の和だけで計算します。
    const T sxy = detail::CenteredProductSum(x, y, meanX, meanY);
    const T sxx = detail::CenteredProductSum(x, x, meanX, meanX);
    const T syy = detail::CenteredProductSum(y, y, meanY, meanY);
    if (sxx <= 0 || syy <= 0)
    {
        return std::nullopt;
    }
    const T r = sxy / (std::sqrt(sxx) * std::sqrt(syy));
    return std::clamp(r, T(-1), T(1));
}

template<std::floating_point T>
std::optional<T> Quantile(std::span<const T> values, T q)
{
    if (values.empty() == true || (q >= 0 && q <= 1) == false)
    {
        return std::nullopt;
    }
    std::vector<T> sorted(values.begin(), values.end());
    std::sort(sorted.begin(), sorted.end());
    const T h = static_cast<T>(sorted.size() - 1) * q;
    const std::size_t lowerIndex = static_cast<std::size_t>(std::floor(h));
    const std::size_t upperIndex = std::min(lowerIndex + 1, sorted.size() - 1);
    const T fraction = h - static_cast<T>(lowerIndex);
    if (fraction == 0)
    {
        // 補間不要の位置です。隣の値が ±∞ でも 0·∞ = NaN にならないよう、そのまま返します。
        return sorted[lowerIndex];
    }
    return sorted[lowerIndex] + fraction * (sorted[upperIndex] - sorted[lowerIndex]);
}

template<std::floating_point T>
std::optional<T> Percentile(std::span<const T> values, T percent)
{
    return Quantile(values, percent / T(100));
}
}
