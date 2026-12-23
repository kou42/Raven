#pragma once
#include "Raven/Math/Signal/FIRDesign.h"
namespace Raven::math::signal
{
struct KaiserFIRConfig
{
    double m_SampleRate = 48000;
    double m_PassEdge = 5000;
    double m_StopEdge = 8000;
    double m_PassDeviation = .005;
    double m_StopDeviation = .001;
    std::size_t m_MaxTaps = 4095;
};
template <std::floating_point T> struct OptimalFIRResult
{
    FIRCoefficients<T> m_Coefficients;
    std::size_t m_Iterations = 0;
    double m_PassDeviation = 0;
    double m_StopDeviation = 0;
    double m_PeakError = 0;
    double m_AlternationSpread = 0;
    std::size_t m_Extrema = 0;
};
template <std::floating_point T>
[[nodiscard]] SignalResult<OptimalFIRResult<T>> DesignKaiserFIR(const KaiserFIRConfig& config);
} // namespace Raven::math::signal
#include "Raven/Math/Signal/KaiserFIRDesign.inl"
