#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalResult<std::complex<double>> EvaluateSOSResponse(std::span<const BiquadCoefficients<T>> sections,
                                                       double sampleRate, double frequency)
{
    if (sections.empty() || sections.size() > 32)
    {
        return {};
    }
    std::complex<double> value{1, 0};
    for (const auto& section : sections)
    {
        const auto response = EvaluateBiquadResponse(section, sampleRate, frequency);
        if (response.m_Status != SignalStatus::Success)
        {
            return response;
        }
        value *= response.m_Value;
    }
    if (std::isfinite(value.real()) == false || std::isfinite(value.imag()) == false)
    {
        return {SignalStatus::NumericalFailure};
    }
    return {SignalStatus::Success, value};
}
template <std::floating_point T>
SignalResult<std::vector<BiquadCoefficients<T>>> DesignButterworth(const ButterworthConfig& config)
{
    if (std::isfinite(config.m_SampleRate) == false || config.m_SampleRate <= 0 ||
        std::isfinite(config.m_Cutoff) == false || config.m_Cutoff <= 0 || config.m_Cutoff >= config.m_SampleRate / 2 ||
        config.m_Order < 2 || config.m_Order > 8 || config.m_Order % 2 != 0 ||
        (config.m_Kind != FilterKind::LowPass && config.m_Kind != FilterKind::HighPass))
    {
        return {};
    }
    const bool isLow = config.m_Kind == FilterKind::LowPass;
    const double omega = 2 * std::numbers::pi * (config.m_Cutoff / config.m_SampleRate);
    const double half = isLow ? std::sin(omega / 2) : std::cos(omega / 2);
    const double b = half * half;
    std::vector<BiquadCoefficients<T>> sections;
    sections.reserve(config.m_Order / 2);
    // 低 Q の section を先に処理して、高 Q 段への入力の過大な増幅を避けます。
    for (std::size_t j = 0; j < config.m_Order / 2; ++j)
    {
        const double alpha = std::sin(omega) * std::cos((2. * j + 1) * std::numbers::pi / (2. * config.m_Order));
        const auto section =
            NormalizeBiquad<T>(b, isLow ? 2 * b : -2 * b, b, 1 + alpha, -2 * std::cos(omega), 1 - alpha);
        if (section.m_Status != SignalStatus::Success)
        {
            return {SignalStatus::NumericalFailure};
        }
        sections.push_back(section.m_Value);
    }
    const auto pass = EvaluateSOSResponse<T>(sections, config.m_SampleRate, isLow ? 0 : config.m_SampleRate / 2);
    const auto cutoff = EvaluateSOSResponse<T>(sections, config.m_SampleRate, config.m_Cutoff);
    const double tolerance = std::same_as<T, float> ? .035 : 1e-7;
    if (pass.m_Status != SignalStatus::Success || cutoff.m_Status != SignalStatus::Success ||
        std::abs(std::abs(pass.m_Value) - 1) > tolerance ||
        std::abs(std::abs(cutoff.m_Value) - std::sqrt(.5)) > tolerance)
    {
        return {SignalStatus::NumericalFailure};
    }
    return {SignalStatus::Success, std::move(sections)};
}
} // namespace Raven::math::signal
