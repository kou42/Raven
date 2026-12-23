#pragma once
#include <numbers>
namespace Raven::math::signal
{
template <std::floating_point T>
SignalResult<WelchResult<T>> EstimateWelch(std::span<const T> x, const WelchConfig& c, std::span<const T> y)
{
    if (std::isfinite(c.m_SampleRate) == false || c.m_SampleRate <= 0 || c.m_Length < 2 || c.m_Length > x.size() ||
        c.m_Length > 1u << 20 || c.m_Hop == 0 || c.m_Hop > c.m_Length || c.m_Window < StftWindow::Rectangular ||
        c.m_Window > StftWindow::Hamming || detail::IsFinite(x) == false ||
        (!y.empty() && (y.size() != x.size() || detail::IsFinite(y) == false)))
    {
        return {};
    }
    const auto plan = FftPlan<T>::Create(c.m_Length);
    if (!plan)
    {
        return {SignalStatus::NumericalFailure};
    }
    std::vector<T> weights(c.m_Length);
    double sum = 0;
    double energy = 0;
    for (std::size_t i = 0; i < c.m_Length; ++i)
    {
        const double angle = 2 * std::numbers::pi * i / (c.m_Length - 1);
        const double value = c.m_Window == StftWindow::Rectangular ? 1
                             : c.m_Window == StftWindow::Hann      ? .5 - .5 * std::cos(angle)
                                                                   : .54 - .46 * std::cos(angle);
        weights[i] = static_cast<T>(value);
        sum += weights[i];
        energy += static_cast<double>(weights[i]) * weights[i];
    }
    if (energy <= 0 || sum == 0)
    {
        return {};
    }
    const auto bins = c.m_Length / 2 + 1;
    WelchResult<T> result;
    result.m_Pxx.resize(bins);
    if (!y.empty())
    {
        result.m_Pyy.resize(bins);
        result.m_Pxy.resize(bins);
        result.m_Coherence.resize(bins);
    }
    result.m_BinWidth = c.m_SampleRate / c.m_Length;
    result.m_ENBW = c.m_SampleRate * energy / (sum * sum);
    result.m_Segments = (x.size() - c.m_Length) / c.m_Hop + 1;
    std::vector<T> segment(c.m_Length);
    std::vector<std::complex<T>> sx(bins), sy(bins), scratch(c.m_Length + plan->GetScratchSize());
    const auto transform = [&](std::span<const T> input, std::span<std::complex<T>> output)
    {
        double mean = 0;
        if (c.m_RemoveMean)
        {
            for (T value : input)
            {
                mean += static_cast<double>(value) / input.size();
            }
        }
        for (std::size_t i = 0; i < input.size(); ++i)
        {
            segment[i] = static_cast<T>((input[i] - mean) * weights[i]);
        }
        return plan->ExecuteReal(segment, output, scratch);
    };
    for (std::size_t frame = 0; frame < result.m_Segments; ++frame)
    {
        if (transform(x.subspan(frame * c.m_Hop, c.m_Length), sx) == false ||
            (!y.empty() && transform(y.subspan(frame * c.m_Hop, c.m_Length), sy) == false))
        {
            return {SignalStatus::NumericalFailure};
        }
        for (std::size_t k = 0; k < bins; ++k)
        {
            const double scale = (k == 0 || (c.m_Length % 2 == 0 && k == c.m_Length / 2) ? 1. : 2.) /
                                 (c.m_SampleRate * energy * result.m_Segments);
            const std::complex<double> a = sx[k];
            result.m_Pxx[k] += scale * std::norm(a);
            if (!y.empty())
            {
                const std::complex<double> b = sy[k];
                result.m_Pyy[k] += scale * std::norm(b);
                result.m_Pxy[k] += scale * a * std::conj(b);
            }
        }
    }
    for (std::size_t k = 0; k < bins; ++k)
    {
        if (std::isfinite(result.m_Pxx[k]) == false)
        {
            return {SignalStatus::NumericalFailure};
        }
        if (!y.empty())
        {
            if (std::isfinite(result.m_Pyy[k]) == false || std::isfinite(result.m_Pxy[k].real()) == false ||
                std::isfinite(result.m_Pxy[k].imag()) == false)
            {
                return {SignalStatus::NumericalFailure};
            }
            if (result.m_Pxx[k] > 0 && result.m_Pyy[k] > 0)
            {
                const double value =
                    std::pow(std::abs(result.m_Pxy[k]) / std::sqrt(result.m_Pxx[k]) / std::sqrt(result.m_Pyy[k]), 2);
                if (!std::isfinite(value) || value > 1 + 1e-10)
                {
                    return {SignalStatus::NumericalFailure};
                }
                result.m_Coherence[k] = std::min(1., value);
            }
        }
    }
    return {SignalStatus::Success, std::move(result)};
}
} // namespace Raven::math::signal
