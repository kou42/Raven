#pragma once
namespace Raven::math::signal
{
template <std::floating_point T> SignalResult<AdvancedIIRResult<T>> DesignAdvancedIIR(const AdvancedIIRConfig& c)
{
    if (std::isfinite(c.m_SampleRate) == false || std::isfinite(c.m_Cutoff) == false || c.m_Cutoff <= 0 ||
        c.m_Cutoff >= c.m_SampleRate / 2 || c.m_Order < 2 || c.m_Order > 8 || c.m_Order % 2 != 0 ||
        (c.m_Kind != FilterKind::LowPass && c.m_Kind != FilterKind::HighPass) || c.m_Family < IIRFamily::ChebyshevI ||
        c.m_Family > IIRFamily::Elliptic || std::isfinite(c.m_RippleDb) == false ||
        std::isfinite(c.m_AttenuationDb) == false || c.m_RippleDb < .1 || c.m_RippleDb > 3 || c.m_AttenuationDb < 20 ||
        c.m_AttenuationDb > 100)
    {
        return {};
    }
    detail::AnalogPrototype proto;
    if (c.m_Family == IIRFamily::Elliptic)
    {
        auto result = detail::EllipticPrototype(c.m_Order, c.m_RippleDb, c.m_AttenuationDb);
        if (result.m_Status != SignalStatus::Success)
        {
            return {result.m_Status};
        }
        proto = std::move(result.m_Value);
    }
    else
    {
        const bool first = c.m_Family == IIRFamily::ChebyshevI;
        const double epsilon = first ? std::sqrt(std::pow(10., c.m_RippleDb / 10) - 1)
                                     : 1 / std::sqrt(std::pow(10., c.m_AttenuationDb / 10) - 1);
        const double mu = std::asinh(1 / epsilon) / c.m_Order;
        proto.m_DCGain = first ? std::pow(10., -c.m_RippleDb / 20) : 1;
        for (std::size_t j = 0; j < c.m_Order / 2; ++j)
        {
            const double t = std::numbers::pi * (2 * j + 1) / (2 * c.m_Order);
            const std::complex<double> p(-std::sinh(mu) * std::sin(t), std::cosh(mu) * std::cos(t));
            proto.m_Poles.push_back(first ? p : 1. / p);
            if (first == false)
            {
                proto.m_Zeros.emplace_back(0, 1 / std::cos(t));
            }
        }
    }
    const bool low = c.m_Kind == FilterKind::LowPass;
    const double warped = std::tan(std::numbers::pi * c.m_Cutoff / c.m_SampleRate);
    AdvancedIIRResult<T> result;
    if (proto.m_StopEdge > 0)
    {
        result.m_StopEdge =
            c.m_SampleRate / std::numbers::pi * std::atan(low ? warped * proto.m_StopEdge : warped / proto.m_StopEdge);
    }
    else if (c.m_Family == IIRFamily::ChebyshevII)
    {
        result.m_StopEdge = c.m_Cutoff;
    }
    const auto transform = [&](std::complex<double> value)
    {
        const auto analog = low ? warped * value : warped / value;
        return (1. + analog) / (1. - analog);
    };
    const double ref = low ? 1. : -1.;
    const double stageGain = std::pow(proto.m_DCGain, 1. / proto.m_Poles.size());
    for (std::size_t i = 0; i < proto.m_Poles.size(); ++i)
    {
        const auto p = transform(proto.m_Poles[i]);
        const auto z = proto.m_Zeros.empty() ? std::complex<double>(low ? -1. : 1., 0) : transform(proto.m_Zeros[i]);
        const double a1 = -2 * p.real();
        const double a2 = std::norm(p);
        const double b1 = -2 * z.real();
        const double b2 = std::norm(z);
        const double gain = stageGain * (1 + a1 * ref + a2) / (1 + b1 * ref + b2);
        const auto section = NormalizeBiquad<T>(gain, gain * b1, gain * b2, 1, a1, a2);
        if (section.m_Status != SignalStatus::Success)
        {
            return {SignalStatus::NumericalFailure};
        }
        result.m_Sections.push_back(section.m_Value);
    }
    std::sort(result.m_Sections.begin(), result.m_Sections.end(),
              [](const auto& a, const auto& b) { return a.m_A2 < b.m_A2; });
    const auto pass = EvaluateSOSResponse<T>(result.m_Sections, c.m_SampleRate, low ? 0 : c.m_SampleRate / 2);
    if (pass.m_Status != SignalStatus::Success ||
        std::abs(std::abs(pass.m_Value) - proto.m_DCGain) > (std::same_as<T, float> ? .035 : 1e-7))
    {
        return {SignalStatus::NumericalFailure};
    }
    return {SignalStatus::Success, std::move(result)};
}
template <std::floating_point T> SignalResult<BiquadCoefficients<T>> DesignNotch(double rate, double f, double q)
{
    if (std::isfinite(rate) == false || std::isfinite(f) == false || std::isfinite(q) == false || f <= 0 ||
        f >= rate / 2 || q <= 0)
    {
        return {};
    }
    const double w = 2 * std::numbers::pi * f / rate;
    const double a = std::sin(w) / (2 * q);
    const double b = -2 * std::cos(w);
    return NormalizeBiquad<T>(1, b, 1, 1 + a, b, 1 - a);
}
template <std::floating_point T>
SignalResult<BiquadCoefficients<T>> DesignPeaking(double rate, double f, double q, double db)
{
    if (std::isfinite(rate) == false || std::isfinite(f) == false || std::isfinite(q) == false ||
        std::isfinite(db) == false || f <= 0 || f >= rate / 2 || q <= 0 || std::abs(db) > 24)
    {
        return {};
    }
    const double w = 2 * std::numbers::pi * f / rate;
    const double a = std::sin(w) / (2 * q);
    const double b = -2 * std::cos(w);
    const double gain = std::pow(10., db / 40);
    return NormalizeBiquad<T>(1 + a * gain, b, 1 - a * gain, 1 + a / gain, b, 1 - a / gain);
}
} // namespace Raven::math::signal
