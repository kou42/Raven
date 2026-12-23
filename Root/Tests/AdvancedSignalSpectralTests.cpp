#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/SpectralEstimation.h"
#include <numeric>
namespace S = Raven::math::signal;
namespace T = SignalTests;
int main()
{
    T::Test test;
    auto sine = T::Tone(1024, 1024, 64);
    for (auto& x : sine)
    {
        x *= 2;
    }
    S::WelchConfig config{1024, 1024, 1024, Raven::math::StftWindow::Rectangular, false};
    const auto spectrum = S::EstimateWelch<double>(sine, config);
    test.Check(spectrum.m_Status == S::SignalStatus::Success, "periodogram");
    test.Check(T::Near(spectrum.m_Value.m_Pxx[64], 2), "sine power");
    std::vector<double> constant(1024, 2);
    const auto dc = S::EstimateWelch<double>(constant, config);
    test.Check(T::Near(dc.m_Value.m_Pxx[0], 4), "DC");
    std::vector<double> nyquist(1024);
    for (std::size_t i = 0; i < nyquist.size(); ++i)
    {
        nyquist[i] = i % 2 == 0 ? 1 : -1;
    }
    const auto nyq = S::EstimateWelch<double>(nyquist, config);
    test.Check(T::Near(nyq.m_Value.m_Pxx.back(), 1), "Nyquist scaling");
    config.m_Length = 255;
    config.m_Hop = 255;
    const auto odd = T::Tone(255, 1024, 32 * 1024. / 255);
    const auto oddResult = S::EstimateWelch<double>(odd, config);
    const double oddPower = std::accumulate(oddResult.m_Value.m_Pxx.begin(), oddResult.m_Value.m_Pxx.end(), 0.) *
                            oddResult.m_Value.m_BinWidth;
    test.Check(T::Near(oddPower, .5) && oddResult.m_Value.m_Pxx.size() == 128, "odd PSD");
    config.m_RemoveMean = true;
    const auto detrended = S::EstimateWelch<double>(constant, config);
    test.Check(T::Near(detrended.m_Value.m_Pxx[0], 0), "remove mean");
    auto noise = T::Noise(65536, 832);
    for (auto& x : noise)
    {
        x *= .5;
    }
    config = {1024, 256, 128, Raven::math::StftWindow::Hann, false};
    const auto welch = S::EstimateWelch<double>(noise, config);
    const double power =
        std::accumulate(welch.m_Value.m_Pxx.begin(), welch.m_Value.m_Pxx.end(), 0.) * welch.m_Value.m_BinWidth;
    std::cout << "Welch power=" << power << " segments=" << welch.m_Value.m_Segments << " ENBW=" << welch.m_Value.m_ENBW
              << '\n';
    test.Check(welch.m_Status == S::SignalStatus::Success && power >= .23 && power <= .27 &&
                   welch.m_Value.m_Segments == 511,
               "Welch power");
    auto x = T::Tone(4096, 1024, 128), y = x;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        y[i] = 2 * x[(i + x.size() - 3) % x.size()];
    }
    config.m_Window = Raven::math::StftWindow::Rectangular;
    const auto cross = S::EstimateWelch<double>(x, config, y);
    test.Check(cross.m_Status == S::SignalStatus::Success, "cross");
    test.Check(T::Near(cross.m_Value.m_Pyy[32] / cross.m_Value.m_Pxx[32], 4) &&
                   T::Near(*cross.m_Value.m_Coherence[32], 1) &&
                   T::Near(std::arg(cross.m_Value.m_Pxy[32]), 2 * std::numbers::pi * 32 * 3 / 256),
               "cross phase");
    const auto other = T::Noise(65536, 835);
    const auto independent = S::EstimateWelch<double>(noise, config, other);
    double coherence = 0;
    for (std::size_t i = 1; i + 1 < independent.m_Value.m_Coherence.size(); ++i)
    {
        coherence += independent.m_Value.m_Coherence[i].value_or(0);
    }
    coherence /= independent.m_Value.m_Coherence.size() - 2;
    std::cout << "Independent coherence=" << coherence << '\n';
    test.Check(independent.m_Status == S::SignalStatus::Success && coherence <= .02, "independent coherence");
    return test.Finish("AdvancedSignalSpectralTests");
}
