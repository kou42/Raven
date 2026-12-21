#pragma once
#include "Raven/Math/Statistics/RunningStatistics.h"
#include <span>
namespace Raven::math
{
template <std::floating_point T> struct ChainDiagnostics
{
    T m_Mean = 0;
    T m_Variance = 0;
    std::optional<T> m_EffectiveSampleSize;
    std::optional<T> m_MonteCarloStandardError;
    std::vector<T> m_Autocorrelation;
};
template <std::floating_point T>
[[nodiscard]] std::optional<ChainDiagnostics<T>> DiagnoseChain(std::span<const T> samples, std::size_t maxLag = 1024);
template <std::floating_point T> [[nodiscard]] std::optional<T> SplitRhat(std::span<const std::span<const T>> chains);
} // namespace Raven::math
#include "Raven/Math/Statistics/ChainDiagnostics.inl"
