#pragma once
#include "Raven/Math/Random/RandomDistribution.h"
#include <cmath>
namespace Raven::math
{
namespace detail
{
// Welford 法で平均と偏差二乗和を逐次更新し、標本平均と標準誤差を返します。
template<std::floating_point T>
struct MonteCarloAccumulator
{
    T m_Mean = 0;
    T m_SquaredDeviationSum = 0;
    std::size_t m_Count = 0;

    void Add(T value)
    {
        ++m_Count;
        const T delta = value - m_Mean;
        m_Mean += delta / static_cast<T>(m_Count);
        m_SquaredDeviationSum += delta * (value - m_Mean);
    }

    MonteCarloResult<T> Finish(T scale) const
    {
        MonteCarloResult<T> result;
        result.m_SampleCount = m_Count;
        if (m_Count == 0)
        {
            return result;
        }
        result.m_Value = scale * m_Mean;
        if (m_Count > 1)
        {
            const T sampleVariance = m_SquaredDeviationSum / static_cast<T>(m_Count - 1);
            result.m_StandardError = std::abs(scale) * std::sqrt(sampleVariance / static_cast<T>(m_Count));
        }
        return result;
    }
};
}

template<std::floating_point T, RandomEngine E, class F>
MonteCarloResult<T> MonteCarloIntegrate(E& engine, F&& f, T a, T b, std::size_t count)
{
    detail::MonteCarloAccumulator<T> accumulator;
    for (std::size_t i = 0; i < count; ++i)
    {
        const T x = a + (b - a) * Random01<T>(engine);
        accumulator.Add(static_cast<T>(f(x)));
    }
    return accumulator.Finish(b - a);
}

template<std::floating_point T, RandomEngine E, class F, class TSampler, class TPdf>
MonteCarloResult<T> ImportanceSamplingIntegrate(E& engine, F&& f, TSampler&& sample, TPdf&& pdf, std::size_t count)
{
    detail::MonteCarloAccumulator<T> accumulator;
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto x = sample(engine);
        const T density = static_cast<T>(pdf(x));
        if (density > 0)
        {
            accumulator.Add(static_cast<T>(f(x)) / density);
        }
        else
        {
            accumulator.Add(0);
        }
    }
    return accumulator.Finish(T(1));
}
}
