#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/SOSFilter.h"
namespace S = Raven::math::signal;
namespace T = SignalTests;
struct DirectState
{
    double m_X1 = 0;
    double m_X2 = 0;
    double m_Y1 = 0;
    double m_Y2 = 0;
};
int main()
{
    T::Test test;
    for (auto kind : {S::FilterKind::LowPass, S::FilterKind::HighPass})
    {
        for (auto order : {2u, 4u, 6u, 8u})
        {
            const S::ButterworthConfig config{48000, 4000, order, kind};
            const auto design = S::DesignButterworth<double>(config);
            test.Check(design.m_Status == S::SignalStatus::Success, "design Butterworth");
            if (design.m_Status != S::SignalStatus::Success)
            {
                continue;
            }
            for (double f : {1000., 2000., 4000., 8000., 12000.})
            {
                const double ratio = std::tan(std::numbers::pi * f / 48000) / std::tan(std::numbers::pi * 4000 / 48000);
                const double expected =
                    1 / std::sqrt(1 + std::pow(kind == S::FilterKind::LowPass ? ratio : 1 / ratio, 2 * order));
                const double gain = std::abs(S::EvaluateSOSResponse<double>(design.m_Value, 48000, f).m_Value);
                test.Check(T::Near(gain, expected), "analytic gain");
            }
            std::cout << "IIR kind=" << static_cast<int>(kind) << " order=" << order
                      << " cutoff=" << std::abs(S::EvaluateSOSResponse<double>(design.m_Value, 48000, 4000).m_Value)
                      << '\n';
            S::SOSFilter<double> filter;
            test.Check(filter.Prepare(design.m_Value) == S::SignalStatus::Success, "prepare");
            const auto noise = T::Noise(16384, 702);
            for (int fixture = 0; fixture < 3; ++fixture)
            {
                filter.Reset();
                std::vector<DirectState> states(design.m_Value.size());
                std::vector<double> input(noise.size()), reference(noise.size());
                for (std::size_t i = 0; i < input.size(); ++i)
                {
                    input[i] = fixture == 0 ? (i == 0 ? 1. : 0.) : fixture == 1 ? 1. : noise[i];
                    double value = input[i];
                    for (std::size_t stage = 0; stage < states.size(); ++stage)
                    {
                        auto& s = states[stage];
                        const auto& c = design.m_Value[stage];
                        const double y =
                            c.m_B0 * value + c.m_B1 * s.m_X1 + c.m_B2 * s.m_X2 - c.m_A1 * s.m_Y1 - c.m_A2 * s.m_Y2;
                        s = {value, s.m_X1, y, s.m_Y1};
                        value = y;
                    }
                    reference[i] = value;
                }
                test.Check(filter.Process(input, input).m_Status == S::SignalStatus::Success &&
                               T::Equal(input, reference),
                           "direct form I");
                if (fixture == 0)
                {
                    test.Check(
                        std::all_of(input.begin() + 8192, input.end(), [](double v) { return std::abs(v) <= 1e-10; }),
                        "impulse decay");
                }
                if (fixture == 1)
                {
                    test.Check(T::Near(input.back(), kind == S::FilterKind::LowPass ? 1. : 0.), "DC");
                }
            }
        }
    }
    for (auto kind : {S::FilterKind::LowPass, S::FilterKind::HighPass})
    {
        for (double cutoff : {20., 23900.})
        {
            const auto d = S::DesignButterworth<double>({48000, cutoff, 8, kind});
            test.Check(d.m_Status == S::SignalStatus::Success, "extreme double design");
            S::SOSFilter<double> filter;
            test.Check(filter.Prepare(d.m_Value) == S::SignalStatus::Success, "extreme prepare");
            for (int i = 0; i < 131072; ++i)
            {
                const auto result = filter.Process(1.);
                test.Check(result.m_Status == S::SignalStatus::Success && std::abs(result.m_Value) < 10,
                           "extreme finite");
            }
            filter.Reset();
            for (int i = 0; i < 131072; ++i)
            {
                const auto result = filter.Process(i == 0 ? 1. : 0.);
                test.Check(result.m_Status == S::SignalStatus::Success && std::abs(result.m_Value) < 10,
                    "extreme impulse");
            }
            const double doubleCutoff = std::abs(S::EvaluateSOSResponse<double>(d.m_Value, 48000, cutoff).m_Value);
            test.Check(T::Near(doubleCutoff, std::sqrt(.5), 1e-7, 0), "extreme double cutoff");
            const auto f = S::DesignButterworth<float>({48000, cutoff, 8, kind});
            std::cout << "IIR extreme cutoff=" << cutoff << " kind=" << static_cast<int>(kind)
                      << " float status=" << static_cast<int>(f.m_Status) << '\n';
            if (f.m_Status == S::SignalStatus::Success)
            {
                S::SOSFilter<float> floatFilter;
                test.Check(floatFilter.Prepare(f.m_Value) == S::SignalStatus::Success, "float prepare");
                for (int i = 0; i < 131072; ++i)
                {
                    const auto result = floatFilter.Process(1.f);
                    test.Check(result.m_Status == S::SignalStatus::Success && std::abs(result.m_Value) < 10,
                               "float bounded");
                }
                floatFilter.Reset();
                for (int i = 0; i < 131072; ++i)
                {
                    const auto result = floatFilter.Process(i == 0 ? 1.f : 0.f);
                    test.Check(result.m_Status == S::SignalStatus::Success && std::abs(result.m_Value) < 10,
                        "extreme float impulse");
                }
                const double floatCutoff = std::abs(S::EvaluateSOSResponse<float>(f.m_Value, 48000, cutoff).m_Value);
                test.Check(T::Near(floatCutoff, std::sqrt(.5), 0, .05), "extreme float cutoff");
            }
            else
            {
                test.Check(f.m_Status == S::SignalStatus::NumericalFailure, "explicit float rejection");
            }
        }
    }
    test.Check(S::NormalizeBiquad<double>(1, 0, 0, 0, 0, 0).m_Status == S::SignalStatus::InvalidInput, "a0 zero");
    test.Check(S::IsStableBiquad(S::BiquadCoefficients<double>{1, 0, 0, -2, 1}) == false, "unit circle reject");
    test.Check(S::DesignButterworth<double>({48000, 4000, 3, S::FilterKind::LowPass}).m_Status ==
                   S::SignalStatus::InvalidInput,
               "odd order");
    return test.Finish("AdvancedSignalIIRTests");
}
