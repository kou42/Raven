#pragma once
#include "Raven/Math/Signal/FourierND.h"
#include "Raven/Math/Signal/SignalResult.h"
namespace Raven::math::signal
{
struct WelchConfig
{
    double m_SampleRate = 1024;
    std::size_t m_Length = 256;
    std::size_t m_Hop = 128;
    StftWindow m_Window = StftWindow::Hann;
    bool m_RemoveMean = false;
};
template <std::floating_point T> struct WelchResult
{
    std::vector<double> m_Pxx;
    std::vector<double> m_Pyy;
    std::vector<std::complex<double>> m_Pxy;
    std::vector<std::optional<double>> m_Coherence;
    double m_BinWidth = 0;
    double m_ENBW = 0;
    std::size_t m_Segments = 0;
};
template <std::floating_point T>
[[nodiscard]] SignalResult<WelchResult<T>> EstimateWelch(std::span<const T> x, const WelchConfig& config,
                                                         std::span<const T> y = {});
} // namespace Raven::math::signal
#include "Raven/Math/Signal/SpectralEstimation.inl"
