#pragma once
#include <cmath>
#include <vector>
namespace Raven::math
{
template<UlpFloat T>
std::optional<std::uint64_t> UlpError(T approximation, T reference) noexcept
{
    return UlpDistance(approximation, reference);
}

template<std::floating_point T>
std::optional<T> RmsError(std::span<const T> approximations, std::span<const T> references) noexcept
{
    if (approximations.size() != references.size() || approximations.empty() == true)
    {
        return std::nullopt;
    }
    T sum = 0;
    for (std::size_t i = 0; i < approximations.size(); ++i)
    {
        const T difference = approximations[i] - references[i];
        sum += difference * difference;
    }
    return std::sqrt(sum / static_cast<T>(approximations.size()));
}

template<UlpFloat T, class TApproximation, class TReference>
ErrorSummary<T> MeasureError(TApproximation&& approximation, TReference&& reference, std::span<const T> inputs)
{
    ErrorSummary<T> summary;
    T squareSum = 0;
    for (const T x : inputs)
    {
        const T approximate = static_cast<T>(approximation(x));
        const T exact = static_cast<T>(reference(x));
        const bool isApproximateFinite = std::isfinite(approximate);
        const bool isExactFinite = std::isfinite(exact);
        if (isApproximateFinite == false || isExactFinite == false)
        {
            const bool isBothNaN = std::isnan(approximate) && std::isnan(exact);
            const bool isSameInfinity = std::isinf(approximate) && std::isinf(exact) && (approximate == exact);
            if (isBothNaN == true || isSameInfinity == true)
            {
                ++summary.m_SampleCount;
            }
            else
            {
                ++summary.m_NonFiniteMismatchCount;
            }
            continue;
        }
        ++summary.m_SampleCount;
        const T absolute = AbsoluteError(approximate, exact);
        const T relative = exact != 0 ? RelativeError(approximate, exact) : T(0);
        const std::uint64_t ulp = UlpError(approximate, exact).value_or(0);
        if (absolute > summary.m_MaxAbsoluteError)
        {
            summary.m_MaxAbsoluteError = absolute;
            summary.m_WorstAbsoluteInput = x;
        }
        if (relative > summary.m_MaxRelativeError)
        {
            summary.m_MaxRelativeError = relative;
        }
        if (ulp > summary.m_MaxUlpError)
        {
            summary.m_MaxUlpError = ulp;
            summary.m_WorstUlpInput = x;
        }
        squareSum += absolute * absolute;
    }
    if (summary.m_SampleCount > 0)
    {
        summary.m_RmsError = std::sqrt(squareSum / static_cast<T>(summary.m_SampleCount));
    }
    return summary;
}

template<UlpFloat T, class TApproximation, class TReference>
ErrorSummary<T> MeasureErrorOnGrid(TApproximation&& approximation, TReference&& reference, T lower, T upper, std::size_t count)
{
    std::vector<T> inputs;
    if (count < 2)
    {
        inputs.push_back(lower);
    }
    else
    {
        inputs.resize(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            // 端点を正確に含めるため、lower + (upper - lower)·t ではなく両端からの補間で計算します。
            const T t = static_cast<T>(i) / static_cast<T>(count - 1);
            inputs[i] = lower * (T(1) - t) + upper * t;
        }
    }
    return MeasureError(approximation, reference, std::span<const T>(inputs));
}

template<std::floating_point T>
std::optional<T> ConvergenceOrder(T errorCoarse, T errorFine, T refinementRatio) noexcept
{
    if ((errorCoarse > 0) == false || (errorFine > 0) == false || (refinementRatio > 1) == false)
    {
        return std::nullopt;
    }
    return std::log(errorCoarse / errorFine) / std::log(refinementRatio);
}

template<std::floating_point T>
std::optional<T> EstimateConvergenceOrder(std::span<const T> stepSizes, std::span<const T> errors) noexcept
{
    if (stepSizes.size() != errors.size())
    {
        return std::nullopt;
    }
    T sumX = 0;
    T sumY = 0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < stepSizes.size(); ++i)
    {
        if (stepSizes[i] > 0 && errors[i] > 0)
        {
            sumX += std::log(stepSizes[i]);
            sumY += std::log(errors[i]);
            ++count;
        }
    }
    if (count < 2)
    {
        return std::nullopt;
    }
    const T meanX = sumX / static_cast<T>(count);
    const T meanY = sumY / static_cast<T>(count);
    T sxx = 0;
    T sxy = 0;
    for (std::size_t i = 0; i < stepSizes.size(); ++i)
    {
        if (stepSizes[i] > 0 && errors[i] > 0)
        {
            const T dx = std::log(stepSizes[i]) - meanX;
            const T dy = std::log(errors[i]) - meanY;
            sxx += dx * dx;
            sxy += dx * dy;
        }
    }
    if ((sxx > 0) == false)
    {
        return std::nullopt;
    }
    return sxy / sxx;
}
}
