#pragma once
#include "Raven/Math/Signal/SignalResult.h"
#include <complex>
#include <numbers>

namespace Raven::math::signal
{
enum class FIRWindow
{
    Rectangular,
    Hann,
    Hamming,
    Blackman
};
enum class FilterKind
{
    LowPass,
    HighPass,
    BandPass
};

struct FIRDesignConfig
{
    double m_SampleRate = 48000;
    std::size_t m_TapCount = 129;
    FilterKind m_Kind = FilterKind::LowPass;
    double m_Cutoff = 6000;
    double m_HighCutoff = 10000;
    FIRWindow m_Window = FIRWindow::Blackman;
};
template <std::floating_point T> struct FIRCoefficients
{
    std::vector<T> m_Taps;
    std::size_t m_GroupDelaySamples = 0;
};

template <std::floating_point T>
[[nodiscard]] SignalResult<FIRCoefficients<T>> DesignFIR(const FIRDesignConfig& config);
template <std::floating_point T>
[[nodiscard]] SignalResult<std::complex<T>> EvaluateFIRResponse(std::span<const T> taps, double sampleRate,
                                                                double frequency);

namespace detail
{
[[nodiscard]] inline double Sinc(double x);
[[nodiscard]] inline double Window(FIRWindow type, double normalizedOffset);
} // namespace detail
} // namespace Raven::math::signal
#include "Raven/Math/Signal/FIRDesign.inl"
