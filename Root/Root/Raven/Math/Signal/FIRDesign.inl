#pragma once
namespace Raven::math::signal
{
namespace detail
{
inline double Sinc(double x)
{
    return x == 0 ? 1 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
}
inline double Window(FIRWindow type, double normalizedOffset)
{
    const double angle = std::numbers::pi * normalizedOffset;
    switch (type)
    {
    case FIRWindow::Rectangular:
        return 1;
    case FIRWindow::Hann:
        return .5 + .5 * std::cos(angle);
    case FIRWindow::Hamming:
        return .54 + .46 * std::cos(angle);
    case FIRWindow::Blackman:
        return std::abs(normalizedOffset) == 1 ? 0 : .42 + .5 * std::cos(angle) + .08 * std::cos(2 * angle);
    }
    return std::numeric_limits<double>::quiet_NaN();
}
} // namespace detail
template <std::floating_point T>
SignalResult<std::complex<T>> EvaluateFIRResponse(std::span<const T> taps, double sampleRate, double frequency)
{
    if (taps.empty() || detail::IsFinite(taps) == false || std::isfinite(sampleRate) == false ||
        std::isfinite(frequency) == false || sampleRate <= 0 || frequency < 0 || frequency > sampleRate / 2)
    {
        return {};
    }
    const double angle = -2 * std::numbers::pi * (frequency / sampleRate);
    std::complex<double> sum{};
    for (std::size_t i = 0; i < taps.size(); ++i)
    {
        sum += static_cast<double>(taps[i]) * std::polar(1., angle * static_cast<double>(i));
    }
    const std::complex<T> result{static_cast<T>(sum.real()), static_cast<T>(sum.imag())};
    if (std::isfinite(result.real()) == false || std::isfinite(result.imag()) == false)
    {
        return {SignalStatus::NumericalFailure};
    }
    return {SignalStatus::Success, result};
}

template <std::floating_point T> SignalResult<FIRCoefficients<T>> DesignFIR(const FIRDesignConfig& config)
{
    if (std::isfinite(config.m_SampleRate) == false || config.m_SampleRate <= 0 ||
        std::isfinite(config.m_Cutoff) == false || config.m_Cutoff <= 0 || config.m_Cutoff >= config.m_SampleRate / 2 ||
        config.m_TapCount < 3 || config.m_TapCount > 4095 || config.m_TapCount % 2 == 0 ||
        config.m_Kind < FilterKind::LowPass || config.m_Kind > FilterKind::BandPass ||
        config.m_Window < FIRWindow::Rectangular || config.m_Window > FIRWindow::Blackman ||
        (config.m_Kind == FilterKind::BandPass &&
         (std::isfinite(config.m_HighCutoff) == false || config.m_HighCutoff <= config.m_Cutoff ||
          config.m_HighCutoff >= config.m_SampleRate / 2)))
    {
        return {};
    }
    const std::size_t radius = config.m_TapCount / 2;
    const auto lowPass = [&](double cutoff)
    {
        std::vector<double> taps(config.m_TapCount);
        const double c = cutoff / config.m_SampleRate;
        double sum = 0;
        for (std::size_t i = 0; i <= radius; ++i)
        {
            const double k = static_cast<double>(i);
            const double value = 2 * c * detail::Sinc(2 * c * k) * detail::Window(config.m_Window, k / radius);
            taps[radius - i] = taps[radius + i] = value;
            sum += i == 0 ? value : 2 * value;
        }
        if (std::isfinite(sum) == false || std::abs(sum) < std::numeric_limits<double>::min())
        {
            return std::vector<double>{};
        }
        for (auto& value : taps)
        {
            value /= sum;
        }
        return taps;
    };
    auto taps = lowPass(config.m_Cutoff);
    if (taps.empty())
    {
        return {SignalStatus::NumericalFailure};
    }
    double reference = 0;
    if (config.m_Kind == FilterKind::HighPass)
    {
        for (auto& value : taps)
        {
            value = -value;
        }
        taps[radius] += 1;
        reference = config.m_SampleRate / 2;
    }
    else if (config.m_Kind == FilterKind::BandPass)
    {
        const auto upper = lowPass(config.m_HighCutoff);
        if (upper.empty())
        {
            return {SignalStatus::NumericalFailure};
        }
        for (std::size_t i = 0; i < taps.size(); ++i)
        {
            taps[i] = upper[i] - taps[i];
        }
        reference = config.m_Cutoff + (config.m_HighCutoff - config.m_Cutoff) / 2;
    }
    double gain = 0;
    const double angle = 2 * std::numbers::pi * (reference / config.m_SampleRate);
    for (std::size_t i = 0; i < taps.size(); ++i)
    {
        gain += taps[i] * std::cos(angle * (static_cast<double>(i) - radius));
    }
    if (std::isfinite(gain) == false || std::abs(gain) < 1e-14)
    {
        return {SignalStatus::NumericalFailure};
    }
    FIRCoefficients<T> result{{}, radius};
    result.m_Taps.reserve(taps.size());
    for (double value : taps)
    {
        result.m_Taps.push_back(static_cast<T>(value / gain));
    }
    const auto response = EvaluateFIRResponse<T>(result.m_Taps, config.m_SampleRate, reference);
    const auto dc = EvaluateFIRResponse<T>(result.m_Taps, config.m_SampleRate, 0);
    const double tolerance = std::same_as<T, float> ? 2e-5 : 1e-10;
    const double expectedDC = config.m_Kind == FilterKind::LowPass ? 1 : 0;
    if (response.m_Status != SignalStatus::Success || dc.m_Status != SignalStatus::Success ||
        std::abs(std::abs(response.m_Value) - 1) > tolerance || std::abs(dc.m_Value.real() - expectedDC) > tolerance)
    {
        return {SignalStatus::NumericalFailure};
    }
    return {SignalStatus::Success, std::move(result)};
}
} // namespace Raven::math::signal
