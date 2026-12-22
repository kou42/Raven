#pragma once
namespace Raven::math::signal
{
namespace detail
{
inline double KaiserI0(double x)
{
    double sum = 1;
    double term = 1;
    for (int k = 1; k <= 128; ++k)
    {
        term *= x * x / (4. * k * k);
        sum += term;
        if (term <= sum * 1e-16)
        {
            break;
        }
    }
    return sum;
}
template <std::floating_point T> double ZeroPhase(std::span<const T> taps, double angle)
{
    const auto r = taps.size() / 2;
    double result = taps[r];
    for (std::size_t i = 1; i <= r; ++i)
    {
        result += 2 * static_cast<double>(taps[r + i]) * std::cos(angle * i);
    }
    return result;
}
} // namespace detail
template <std::floating_point T> SignalResult<OptimalFIRResult<T>> DesignKaiserFIR(const KaiserFIRConfig& c)
{
    if (std::isfinite(c.m_SampleRate) == false || std::isfinite(c.m_PassEdge) == false ||
        std::isfinite(c.m_StopEdge) == false || c.m_PassEdge <= 0 || c.m_StopEdge <= c.m_PassEdge ||
        c.m_StopEdge >= c.m_SampleRate / 2 || std::isfinite(c.m_PassDeviation) == false ||
        std::isfinite(c.m_StopDeviation) == false || c.m_PassDeviation <= 0 || c.m_PassDeviation >= 1 ||
        c.m_StopDeviation <= 0 || c.m_StopDeviation >= 1 || c.m_MaxTaps < 3 || c.m_MaxTaps > 4095)
    {
        return {};
    }
    const double attenuation = -20 * std::log10(std::min(c.m_PassDeviation, c.m_StopDeviation));
    const double beta = attenuation <= 21   ? 0
                        : attenuation <= 50 ? .5842 * std::pow(attenuation - 21, .4) + .07886 * (attenuation - 21)
                                            : .1102 * (attenuation - 8.7);
    const double estimate =
        std::max(2., std::ceil((attenuation - 8) /
                               (2.285 * 2 * std::numbers::pi * (c.m_StopEdge - c.m_PassEdge) / c.m_SampleRate)));
    if (beta > 20 || estimate > c.m_MaxTaps - 1)
    {
        return {SignalStatus::NumericalFailure};
    }
    std::size_t n = static_cast<std::size_t>(estimate);
    n += n % 2;
    OptimalFIRResult<T> result;
    const double cutoff = (c.m_PassEdge + c.m_StopEdge) / (2 * c.m_SampleRate);
    const double denominator = detail::KaiserI0(beta);
    for (std::size_t iteration = 0; iteration < 64 && n + 1 <= c.m_MaxTaps; ++iteration, n += 2)
    {
        const auto r = n / 2;
        std::vector<double> coefficients(n + 1);
        double sum = 0;
        for (std::size_t i = 0; i <= r; ++i)
        {
            const double q = static_cast<double>(i) / r;
            const double value =
                2 * cutoff * detail::Sinc(2 * cutoff * i) * detail::KaiserI0(beta * std::sqrt(1 - q * q)) / denominator;
            coefficients[r - i] = coefficients[r + i] = value;
            sum += i == 0 ? value : 2 * value;
        }
        if (std::isfinite(sum) == false || std::abs(sum) < 1e-14)
        {
            return {SignalStatus::NumericalFailure};
        }
        result.m_Coefficients.m_Taps.resize(n + 1);
        std::transform(coefficients.begin(), coefficients.end(), result.m_Coefficients.m_Taps.begin(),
                       [sum](double value) { return static_cast<T>(value / sum); });
        result.m_Coefficients.m_GroupDelaySamples = r;
        result.m_Iterations = iteration + 1;
        result.m_PassDeviation = 0;
        result.m_StopDeviation = 0;
        for (std::size_t i = 0; i <= 8192; ++i)
        {
            const double f = c.m_SampleRate * static_cast<double>(i) / 16384;
            if (f <= c.m_PassEdge)
            {
                result.m_PassDeviation = std::max(
                    result.m_PassDeviation, std::abs(detail::ZeroPhase<T>(result.m_Coefficients.m_Taps,
                                                                          2 * std::numbers::pi * f / c.m_SampleRate) -
                                                     1));
            }
            if (f >= c.m_StopEdge)
            {
                result.m_StopDeviation = std::max(
                    result.m_StopDeviation, std::abs(detail::ZeroPhase<T>(result.m_Coefficients.m_Taps,
                                                                          2 * std::numbers::pi * f / c.m_SampleRate)));
            }
        }
        result.m_PassDeviation =
            std::max(result.m_PassDeviation,
                     std::abs(detail::ZeroPhase<T>(result.m_Coefficients.m_Taps,
                                                   2 * std::numbers::pi * c.m_PassEdge / c.m_SampleRate) -
                              1));
        result.m_StopDeviation =
            std::max(result.m_StopDeviation,
                     std::abs(detail::ZeroPhase<T>(result.m_Coefficients.m_Taps,
                                                   2 * std::numbers::pi * c.m_StopEdge / c.m_SampleRate)));
        if (result.m_PassDeviation <= c.m_PassDeviation && result.m_StopDeviation <= c.m_StopDeviation)
        {
            return {SignalStatus::Success, std::move(result)};
        }
    }
    return {SignalStatus::NumericalFailure, std::move(result)};
}
} // namespace Raven::math::signal
