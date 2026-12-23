#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/EquirippleFIRDesign.h"
#include "Raven/Math/Signal/FIRFilter.h"
namespace S = Raven::math::signal;
namespace T = SignalTests;
int main()
{
    T::Test test;
    for (auto c : {S::KaiserFIRConfig{}, S::KaiserFIRConfig{48000, 4000, 4500, .01, 1e-4, 4095}})
    {
        const auto result = S::DesignKaiserFIR<double>(c);
        test.Check(result.m_Status == S::SignalStatus::Success, "Kaiser design");
        std::cout << "Kaiser taps=" << result.m_Value.m_Coefficients.m_Taps.size()
                  << " pass=" << result.m_Value.m_PassDeviation << " stop=" << result.m_Value.m_StopDeviation << '\n';
    }
    S::KaiserFIRConfig limited;
    limited.m_MaxTaps = 3;
    test.Check(S::DesignKaiserFIR<double>(limited).m_Status == S::SignalStatus::NumericalFailure, "Kaiser limit");
    const std::array<S::EquirippleBand, 2> limitedBands{{{0, 5000, 1, 1}, {8000, 24000, 0, 10}}};
    test.Check(S::DesignEquirippleFIR<double>(48000, 63, limitedBands, 1).m_Status == S::SignalStatus::NumericalFailure,
               "exchange limit");
    for (int kind = 0; kind < 3; ++kind)
    {
        std::vector<S::EquirippleBand> bands;
        std::size_t taps = 63;
        if (kind == 0)
        {
            bands = {{0, 5000, 1, 1}, {8000, 24000, 0, 10}};
        }
        else if (kind == 1)
        {
            bands = {{0, 5000, 0, 10}, {8000, 24000, 1, 1}};
        }
        else
        {
            bands = {{0, 3000, 0, 10}, {5000, 10000, 1, 1}, {13000, 24000, 0, 10}};
            taps = 95;
        }
        const auto result = S::DesignEquirippleFIR<double>(48000, taps, bands);
        std::cout << "Remez kind=" << kind << " status=" << static_cast<int>(result.m_Status)
                  << " iterations=" << result.m_Value.m_Iterations << " peak=" << result.m_Value.m_PeakError
                  << " spread=" << result.m_Value.m_AlternationSpread << " extrema=" << result.m_Value.m_Extrema
                  << '\n';
        test.Check(result.m_Status == S::SignalStatus::Success && result.m_Value.m_PeakError <= .02 &&
                       result.m_Value.m_AlternationSpread <= .001,
                   "Remez");
        if (result.m_Status == S::SignalStatus::Success)
        {
            double measured = 0;
            for (const auto& band : bands)
            {
                for (std::size_t i = 0; i <= 4096; ++i)
                {
                    const double f = band.m_Low + (band.m_High - band.m_Low) * i / 4096;
                    const auto response =
                        S::EvaluateFIRResponse<double>(result.m_Value.m_Coefficients.m_Taps, 48000, f);
                    const auto zeroPhase =
                        response.m_Value * std::polar(1., 2 * std::numbers::pi * f * (taps / 2) / 48000);
                    measured = std::max(measured, band.m_Weight * std::abs(zeroPhase.real() - band.m_Desired));
                }
            }
            std::cout << "Remez independent peak=" << measured << '\n';
            test.Check(measured <= .02, "Remez independent grid");
        }
    }
    return test.Finish("AdvancedSignalOptimalFIRTests");
}
