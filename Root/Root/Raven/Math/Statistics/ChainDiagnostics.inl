#pragma once
#include <algorithm>
namespace Raven::math
{
template <std::floating_point T>
std::optional<ChainDiagnostics<T>> DiagnoseChain(std::span<const T> samples, std::size_t maxLag)
{
    if (samples.size() < 2)
    {
        return std::nullopt;
    }
    RunningStatistics<T> stats;
    for (T value : samples)
    {
        if (std::isfinite(value) == false)
        {
            return std::nullopt;
        }
        stats.Add(value);
    }
    ChainDiagnostics<T> result{*stats.GetMean(), *stats.GetVariance(VarianceKind::Sample)};
    if (std::isfinite(result.m_Mean) == false || std::isfinite(result.m_Variance) == false)
    {
        return std::nullopt;
    }
    if (result.m_Variance == 0)
    {
        return result;
    }
    maxLag = std::min(maxLag, samples.size() - 1);
    result.m_Autocorrelation.reserve(maxLag + 1);
    result.m_Autocorrelation.push_back(1);
    const T denominator = result.m_Variance * static_cast<T>(samples.size() - 1);
    if (std::isfinite(denominator) == false)
    {
        return std::nullopt;
    }
    for (std::size_t lag = 1; lag <= maxLag; ++lag)
    {
        T sum = 0;
        for (std::size_t i = lag; i < samples.size(); ++i)
        {
            sum += (samples[i] - result.m_Mean) * (samples[i - lag] - result.m_Mean);
        }
        const T correlation = sum / denominator;
        if (std::isfinite(correlation) == false)
        {
            return std::nullopt;
        }
        result.m_Autocorrelation.push_back(correlation);
    }
    T tau = 1;
    for (std::size_t lag = 1; lag + 1 <= maxLag; lag += 2)
    {
        const T pair = result.m_Autocorrelation[lag] + result.m_Autocorrelation[lag + 1];
        if (pair <= 0)
        {
            break;
        }
        tau += 2 * pair;
    }
    if (std::isfinite(tau) == false)
    {
        return std::nullopt;
    }
    result.m_EffectiveSampleSize = static_cast<T>(samples.size()) / std::max(T(1), tau);
    result.m_MonteCarloStandardError = std::sqrt(result.m_Variance / *result.m_EffectiveSampleSize);
    return result;
}

template <std::floating_point T> std::optional<T> SplitRhat(std::span<const std::span<const T>> chains)
{
    if (chains.size() < 2 || chains.front().size() < 4)
    {
        return std::nullopt;
    }
    const std::size_t half = chains.front().size() / 2;
    RunningStatistics<T> means;
    RunningStatistics<T> variances;
    for (auto chain : chains)
    {
        if (chain.size() != chains.front().size())
        {
            return std::nullopt;
        }
        for (const auto part : {chain.first(half), chain.last(half)})
        {
            RunningStatistics<T> stats;
            for (T value : part)
            {
                if (std::isfinite(value) == false)
                {
                    return std::nullopt;
                }
                stats.Add(value);
            }
            means.Add(*stats.GetMean());
            variances.Add(*stats.GetVariance(VarianceKind::Sample));
        }
    }
    const T within = *variances.GetMean();
    const T between = static_cast<T>(half) * *means.GetVariance(VarianceKind::Sample);
    if (within <= 0 || std::isfinite(within) == false || std::isfinite(between) == false)
    {
        return std::nullopt;
    }
    return std::sqrt((static_cast<T>(half - 1) * within + between) / (static_cast<T>(half) * within));
}
} // namespace Raven::math
