#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/FIRFilter.h"
#include "Raven/Math/Signal/Convolution.h"
namespace S = Raven::math::signal;
namespace T = SignalTests;
namespace M = Raven::math;
int main()
{
    T::Test test;
    const auto random = T::Noise(4096, 701);
    for (const auto kind : {S::FilterKind::LowPass, S::FilterKind::HighPass, S::FilterKind::BandPass})
    {
        S::FIRDesignConfig config;
        config.m_Kind = kind;
        config.m_Cutoff = kind == S::FilterKind::BandPass ? 5000 : 6000;
        const auto result = S::DesignFIR<double>(config);
        test.Check(result.m_Status == S::SignalStatus::Success, "design");
        if (result.m_Status != S::SignalStatus::Success)
        {
            continue;
        }
        const auto& taps = result.m_Value.m_Taps;
        test.Check(result.m_Value.m_GroupDelaySamples == 64 && taps.size() == 129, "delay");
        test.Check(std::equal(taps.begin(), taps.end(), taps.rbegin()), "symmetric");
        double passMin = 2;
        double passMax = 0;
        double stopMax = 0;
        for (std::size_t i = 0; i <= 4096; ++i)
        {
            const double f = 24000. * i / 4096;
            const auto response = S::EvaluateFIRResponse<double>(taps, 48000, f);
            const double gain = std::abs(response.m_Value);
            const bool pass = kind == S::FilterKind::LowPass    ? f <= 3000
                              : kind == S::FilterKind::HighPass ? f >= 9000
                                                                : f >= 6500 && f <= 8500;
            const bool stop = kind == S::FilterKind::LowPass    ? f >= 9000
                              : kind == S::FilterKind::HighPass ? f <= 3000
                                                                : f <= 2000 || f >= 14000;
            if (pass)
            {
                passMin = std::min(passMin, gain);
                passMax = std::max(passMax, gain);
            }
            if (stop)
            {
                stopMax = std::max(stopMax, gain);
            }
            const auto zeroPhase = response.m_Value * std::polar(1., 2 * std::numbers::pi * f * 64 / 48000);
            test.Check(std::abs(zeroPhase.imag()) <= 1e-10, "zero phase");
        }
        std::cout << "FIR kind=" << static_cast<int>(kind) << " pass=" << passMin << ',' << passMax
                  << " stop=" << stopMax << '\n';
        test.Check(passMin >= .998 && passMax <= 1.002 && stopMax <= .002, "guard bands");
        const auto dc = S::EvaluateFIRResponse<double>(taps, 48000, 0);
        test.Check(T::Near(std::abs(dc.m_Value), kind == S::FilterKind::LowPass ? 1 : 0), "DC");
        if (kind != S::FilterKind::BandPass)
        {
            const double cutoff = std::abs(S::EvaluateFIRResponse<double>(taps, 48000, 6000).m_Value);
            test.Check(cutoff >= .49 && cutoff <= .51, "cutoff");
        }
        S::FIRFilter<double> filter;
        test.Check(filter.Prepare(taps) == S::SignalStatus::Success, "prepare");
        std::vector<double> impulse(256), output(256);
        impulse[0] = 1;
        test.Check(filter.Process(impulse, output).m_Status == S::SignalStatus::Success, "impulse process");
        test.Check(T::Equal(taps, std::span<const double>(output).first(129)), "impulse coefficients");
        test.Check(std::all_of(output.begin() + 129, output.end(), [](double v) { return v == 0; }), "tail zero");
        filter.Reset();
        std::vector<double> constant(1024, 1), dcOutput(1024);
        test.Check(filter.Process(constant, dcOutput).m_Status == S::SignalStatus::Success &&
                       T::Near(dcOutput.back(), kind == S::FilterKind::LowPass ? 1. : 0.),
                   "DC process");
        for (auto count : {3u, 129u, 4095u})
        {
            config.m_TapCount = count;
            config.m_Window = count == 3 ? S::FIRWindow::Rectangular : S::FIRWindow::Blackman;
            const auto design = S::DesignFIR<double>(config);
            test.Check(design.m_Status == S::SignalStatus::Success, "tap count");
            if (design.m_Status != S::SignalStatus::Success)
            {
                continue;
            }
            test.Check(filter.Prepare(design.m_Value.m_Taps) == S::SignalStatus::Success, "prepare variable");
            const auto reference = M::Convolve<double>(random, design.m_Value.m_Taps);
            auto inPlace = random;
            test.Check(filter.Process(inPlace, inPlace).m_Status == S::SignalStatus::Success, "in-place");
            test.Check(T::Equal(inPlace, std::span<const double>(reference).first(random.size())), "convolve");
        }
    }
    S::FIRDesignConfig config;
    for (auto window : {S::FIRWindow::Rectangular, S::FIRWindow::Hann, S::FIRWindow::Hamming, S::FIRWindow::Blackman})
    {
        config.m_Window = window;
        auto design = S::DesignFIR<float>(config);
        test.Check(design.m_Status == S::SignalStatus::Success, "float design");
    }
    config.m_TapCount = 4;
    test.Check(S::DesignFIR<double>(config).m_Status == S::SignalStatus::InvalidInput, "even taps");
    config.m_TapCount = 129;
    config.m_Cutoff = 24000;
    test.Check(S::DesignFIR<double>(config).m_Status == S::SignalStatus::InvalidInput, "Nyquist cutoff");
    S::FIRFilter<double> filter;
    const std::array<double, 3> taps{1, 2, 3};
    test.Check(filter.Prepare(taps) == S::SignalStatus::Success, "fixture");
    std::array<double, 2> input{1, 2};
    std::array<double, 1> shortOutput{42};
    test.Check(filter.Process(input, shortOutput).m_Status == S::SignalStatus::InsufficientOutput &&
                   shortOutput[0] == 42,
               "short output");
    test.Check(filter.Process(1).m_Value == 1, "state retained");
    return test.Finish("AdvancedSignalFIRTests");
}
