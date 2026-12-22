#pragma once
namespace Raven::math::signal
{
template <std::floating_point T> bool IsStableBiquad(const BiquadCoefficients<T>& c)
{
    // 量子化後の係数を使って Jury 条件を評価し、単位円上の極を拒否します。
    return std::isfinite(c.m_B0) && std::isfinite(c.m_B1) && std::isfinite(c.m_B2) && std::isfinite(c.m_A1) &&
           std::isfinite(c.m_A2) && std::abs(c.m_A2) < 1 &&
           1. + static_cast<double>(c.m_A1) + static_cast<double>(c.m_A2) > 0 &&
           1. - static_cast<double>(c.m_A1) + static_cast<double>(c.m_A2) > 0;
}
template <std::floating_point T>
SignalResult<BiquadCoefficients<T>> NormalizeBiquad(double b0, double b1, double b2, double a0, double a1, double a2)
{
    if (std::isfinite(a0) == false || a0 == 0 || std::isfinite(b0) == false || std::isfinite(b1) == false ||
        std::isfinite(b2) == false || std::isfinite(a1) == false || std::isfinite(a2) == false)
    {
        return {};
    }
    BiquadCoefficients<T> result{static_cast<T>(b0 / a0), static_cast<T>(b1 / a0), static_cast<T>(b2 / a0),
                                 static_cast<T>(a1 / a0), static_cast<T>(a2 / a0)};
    if (IsStableBiquad(result) == false)
    {
        return {SignalStatus::NumericalFailure};
    }
    return {SignalStatus::Success, result};
}
template <std::floating_point T>
SignalResult<std::complex<double>> EvaluateBiquadResponse(const BiquadCoefficients<T>& c, double sampleRate,
                                                          double frequency)
{
    if (IsStableBiquad(c) == false || std::isfinite(sampleRate) == false || sampleRate <= 0 ||
        std::isfinite(frequency) == false || frequency < 0 || frequency > sampleRate / 2)
    {
        return {};
    }
    const std::complex<double> z = frequency == 0 ? std::complex<double>(1, 0)
                                   : frequency == sampleRate / 2
                                       ? std::complex<double>(-1, 0)
                                       : std::polar(1., -2 * std::numbers::pi * (frequency / sampleRate));
    const auto value =
        (static_cast<double>(c.m_B0) + static_cast<double>(c.m_B1) * z + static_cast<double>(c.m_B2) * z * z) /
        (1. + static_cast<double>(c.m_A1) * z + static_cast<double>(c.m_A2) * z * z);
    if (std::isfinite(value.real()) == false || std::isfinite(value.imag()) == false)
    {
        return {SignalStatus::NumericalFailure};
    }
    return {SignalStatus::Success, value};
}
} // namespace Raven::math::signal
