#pragma once
#include "Raven/Math/Signal/IIRDesign.h"
#include "Raven/Math/Signal/EllipticPrototype.h"
namespace Raven::math::signal
{
enum class IIRFamily
{
    ChebyshevI,
    ChebyshevII,
    Elliptic
};
struct AdvancedIIRConfig
{
    double m_SampleRate = 48000;
    double m_Cutoff = 4000;
    std::size_t m_Order = 4;
    FilterKind m_Kind = FilterKind::LowPass;
    IIRFamily m_Family = IIRFamily::ChebyshevI;
    double m_RippleDb = 1;
    double m_AttenuationDb = 40;
};
template <std::floating_point T> struct AdvancedIIRResult
{
    std::vector<BiquadCoefficients<T>> m_Sections;
    double m_StopEdge = 0;
};
template <std::floating_point T>
[[nodiscard]] SignalResult<AdvancedIIRResult<T>> DesignAdvancedIIR(const AdvancedIIRConfig& config);
template <std::floating_point T>
[[nodiscard]] SignalResult<BiquadCoefficients<T>> DesignNotch(double sampleRate, double frequency, double q);
template <std::floating_point T>
[[nodiscard]] SignalResult<BiquadCoefficients<T>> DesignPeaking(double sampleRate, double frequency, double q,
                                                                double gainDb);
} // namespace Raven::math::signal
#include "Raven/Math/Signal/AdvancedIIRDesign.inl"
