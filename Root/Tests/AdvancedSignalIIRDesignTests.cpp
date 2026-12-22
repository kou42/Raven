#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/AdvancedIIRDesign.h"
#include "Raven/Math/Signal/SOSFilter.h"
namespace S = Raven::math::signal;
namespace T = SignalTests;
int main()
{
    T::Test test;
    for (auto family : {S::IIRFamily::ChebyshevI, S::IIRFamily::ChebyshevII, S::IIRFamily::Elliptic})
    {
        for (auto kind : {S::FilterKind::LowPass, S::FilterKind::HighPass})
        {
            for (auto order : {2u, 4u, 6u, 8u})
            {
                if (family == S::IIRFamily::Elliptic && order != 4 && order != 6)
                {
                    continue;
                }
                S::AdvancedIIRConfig config;
                config.m_Family = family;
                config.m_Kind = kind;
                config.m_Order = order;
                config.m_Cutoff = family == S::IIRFamily::ChebyshevII ? 8000 : 4000;
                auto result = S::DesignAdvancedIIR<double>(config);
                test.Check(result.m_Status == S::SignalStatus::Success, "IIR design");
                if (result.m_Status != S::SignalStatus::Success)
                {
                    continue;
                }
                double maxStop = 0, minPass = 1, maxPass = 0;
                for (int k = 0; k <= 16384; ++k)
                {
                    const double f = 24000. * k / 16384;
                    const double gain =
                        std::abs(S::EvaluateSOSResponse<double>(result.m_Value.m_Sections, 48000, f).m_Value);
                    if (family == S::IIRFamily::ChebyshevII || family == S::IIRFamily::Elliptic)
                    {
                        if (kind == S::FilterKind::LowPass ? f >= result.m_Value.m_StopEdge
                                                           : f <= result.m_Value.m_StopEdge)
                        {
                            maxStop = std::max(maxStop, gain);
                        }
                    }
                    if (family != S::IIRFamily::ChebyshevII &&
                        (kind == S::FilterKind::LowPass ? f <= config.m_Cutoff : f >= config.m_Cutoff))
                    {
                        minPass = std::min(minPass, gain);
                        maxPass = std::max(maxPass, gain);
                    }
                }
                std::cout << "Advanced IIR family=" << static_cast<int>(family) << " kind=" << static_cast<int>(kind)
                          << " order=" << order << " pass=" << minPass << ',' << maxPass << " stop=" << maxStop
                          << " edge=" << result.m_Value.m_StopEdge << '\n';
                test.Check(maxStop <= .010001 && minPass >= std::pow(10., -.05) - 1e-6 && maxPass <= 1.000001,
                           "response");
                if (family != S::IIRFamily::Elliptic)
                {
                    for (double f : {1000., 2000., 4000., 8000., 12000.})
                    {
                        const double raw = std::tan(std::numbers::pi * f / 48000) /
                                           std::tan(std::numbers::pi * config.m_Cutoff / 48000);
                        const double r = kind == S::FilterKind::LowPass ? raw : 1 / raw;
                        const double argument = family == S::IIRFamily::ChebyshevI ? r : 1 / r;
                        double previous = 1;
                        double polynomial = argument;
                        for (std::size_t i = 2; i <= order; ++i)
                        {
                            const double next = 2 * argument * polynomial - previous;
                            previous = polynomial;
                            polynomial = next;
                        }
                        const double expected =
                            family == S::IIRFamily::ChebyshevI
                                ? 1 / std::sqrt(1 + (std::pow(10., .1) - 1) * polynomial * polynomial)
                                : std::abs(polynomial) / std::sqrt(polynomial * polynomial + std::pow(10., 4) - 1);
                        const double gain =
                            std::abs(S::EvaluateSOSResponse<double>(result.m_Value.m_Sections, 48000, f).m_Value);
                        test.Check(T::Near(gain, expected, 1e-10, 1e-8), "independent Chebyshev polynomial");
                    }
                }
                S::SOSFilter<double> processor;
                test.Check(processor.Prepare(result.m_Value.m_Sections) == S::SignalStatus::Success, "SOS");
                for (int i = 0; i < 16384; ++i)
                {
                    test.Check(processor.Process(i == 0 ? 1. : 0.).m_Status == S::SignalStatus::Success,
                               "finite impulse");
                }
            }
        }
    }
    auto notch = S::DesignNotch<double>(48000, 4000, 10);
    auto peaking = S::DesignPeaking<double>(48000, 4000, 2, 6);
    test.Check(notch.m_Status == S::SignalStatus::Success &&
                   std::abs(S::EvaluateBiquadResponse(notch.m_Value, 48000, 4000).m_Value) < 1e-10,
               "notch");
    test.Check(
        peaking.m_Status == S::SignalStatus::Success &&
            T::Near(std::abs(S::EvaluateBiquadResponse(peaking.m_Value, 48000, 4000).m_Value), std::pow(10., .3)),
        "peaking");
    for (auto family : {S::IIRFamily::ChebyshevI, S::IIRFamily::ChebyshevII, S::IIRFamily::Elliptic})
    {
        S::AdvancedIIRConfig extreme;
        extreme.m_Family = family;
        extreme.m_Order = 8;
        for (double cutoff : {20., 23900.})
        {
            extreme.m_Cutoff = cutoff;
            const auto design = S::DesignAdvancedIIR<float>(extreme);
            if (design.m_Status == S::SignalStatus::Success)
            {
                S::SOSFilter<float> filter;
                test.Check(filter.Prepare(design.m_Value.m_Sections) == S::SignalStatus::Success,
                           "float stress prepare");
                for (int i = 0; i < 131072; ++i)
                {
                    test.Check(filter.Process(i == 0 ? 1.f : 0.f).m_Status == S::SignalStatus::Success,
                               "float stress impulse");
                }
            }
            else
            {
                test.Check(design.m_Status == S::SignalStatus::NumericalFailure, "float stress reject");
            }
        }
    }
    return test.Finish("AdvancedSignalIIRDesignTests");
}
