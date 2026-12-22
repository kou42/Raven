#pragma once
#include "Raven/Math/Signal/Biquad.h"
#include "Raven/Math/Signal/FIRDesign.h"
namespace Raven::math::signal
{
struct ButterworthConfig
{
    double m_SampleRate = 48000;
    double m_Cutoff = 4000;
    std::size_t m_Order = 4;
    FilterKind m_Kind = FilterKind::LowPass;
};
template <std::floating_point T>
[[nodiscard]] SignalResult<std::vector<BiquadCoefficients<T>>> DesignButterworth(const ButterworthConfig& config);
template <std::floating_point T>
[[nodiscard]] SignalResult<std::complex<double>> EvaluateSOSResponse(std::span<const BiquadCoefficients<T>> sections,
                                                                     double sampleRate, double frequency);
} // namespace Raven::math::signal
#include "Raven/Math/Signal/IIRDesign.inl"
