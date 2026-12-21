#include "StochasticTestSupport.h"
#include "Raven/Math/Sampling/VarianceReduction.h"
namespace S = Raven::math::stochastic;
namespace M = Raven::math;
namespace T = StochasticTests;
int main()
{
    T::TestContext test;
    M::Pcg32 plainEngine(20261222, 661);
    M::RunningStatistics<double> plain;
    for (int i = 0; i < 131072; ++i)
    {
        plain.Add(M::SampleNormal<double>(plainEngine) > 3 ? 1. : 0.);
    }
    M::Pcg32 importanceEngine(20261222, 662);
    const auto importance = M::StrictImportanceSampling<double>(
        importanceEngine, 131072,
        [](auto& engine)
        {
            const double z = M::SampleNormal<double>(engine, 3., 1.);
            return M::WeightedSample<double>{z > 3 ? 1. : 0., -.5 * z * z, -.5 * (z - 3) * (z - 3)};
        });
    const double exact = .00134989803163;
    const double ratio =
        std::pow(*importance.m_Value.m_StandardError, 2) / (*plain.GetVariance(M::VarianceKind::Sample) / 131072);
    std::cout << "IS estimate=" << importance.m_Value.m_Value << " variance ratio=" << ratio
              << " ESS=" << importance.m_Value.m_EffectiveSampleSize << '\n';
    test.Check(importance.m_Status == S::StochasticStatus::Success &&
                   std::abs(importance.m_Value.m_Value - exact) <= 6 * *importance.m_Value.m_StandardError &&
                   ratio <= .1,
               "importance");
    test.Check(std::abs(*plain.GetMean() - exact) <=
                   6 * std::sqrt(*plain.GetVariance(M::VarianceKind::Sample) / 131072),
               "plain");
    M::Pcg32 antiEngine(20261222, 664);
    auto function = [](double u) { return std::exp(u); };
    auto anti = M::AntitheticUniform<double>(antiEngine, 65536, function);
    M::Pcg32 uniformEngine(20261222, 663);
    M::RunningStatistics<double> uniform;
    for (int i = 0; i < 131072; ++i)
    {
        uniform.Add(function(M::Random01<double>(uniformEngine)));
    }
    const double antiRatio =
        std::pow(*anti.m_Value.m_StandardError, 2) / (*uniform.GetVariance(M::VarianceKind::Sample) / 131072);
    test.Check(anti.m_Status == S::StochasticStatus::Success && antiRatio <= .2 &&
                   std::abs(anti.m_Value.m_Value - (std::exp(1.) - 1)) <= 6 * *anti.m_Value.m_StandardError,
               "antithetic");
    M::Pcg32 pilot(20261222, 665);
    M::Pcg32 mainEngine(20261222, 666);
    auto cv =
        M::ControlVariateUniform<double>(pilot, mainEngine, 8192, 65536, .5, function, [](double u) { return u; });
    M::Pcg32 baselineEngine(20261222, 667);
    M::RunningStatistics<double> baseline;
    for (int i = 0; i < 73728; ++i)
    {
        baseline.Add(function(M::Random01<double>(baselineEngine)));
    }
    const double cvRatio =
        std::pow(*cv.m_Value.m_StandardError, 2) / (*baseline.GetVariance(M::VarianceKind::Sample) / 73728);
    std::cout << "Antithetic variance ratio=" << antiRatio << " control ratio=" << cvRatio
              << " beta=" << cv.m_Value.m_ControlCoefficient << '\n';
    test.Check(cv.m_Status == S::StochasticStatus::Success && cvRatio <= .2 &&
                   std::abs(cv.m_Value.m_Value - (std::exp(1.) - 1)) <= 6 * *cv.m_Value.m_StandardError,
               "control variate");
    auto identity =
        M::StrictImportanceSampling<double>(pilot, 16, [](auto&) { return M::WeightedSample<double>{2, 0, 0}; });
    test.Check(identity.m_Value.m_EffectiveSampleSize == 16 && identity.m_Value.m_Value == 2, "identity");
    auto invalid = M::StrictImportanceSampling<double>(
        pilot, 1, [](auto&) { return M::WeightedSample<double>{1, 0, -std::numeric_limits<double>::infinity()}; });
    test.Check(invalid.m_Status != S::StochasticStatus::Success, "invalid proposal");
    auto zero = M::StrictImportanceSampling<double>(
        pilot, 1, [](auto&) { return M::WeightedSample<double>{2, -std::numeric_limits<double>::infinity(), 0}; });
    test.Check(zero.m_Status == S::StochasticStatus::Success && zero.m_Value.m_Value == 0 &&
                   zero.m_Value.m_StandardError.has_value() == false,
               "zero weight and one sample");
    auto extreme =
        M::StrictImportanceSampling<double>(pilot, 1, [](auto&) { return M::WeightedSample<double>{1, 1000, 0}; });
    test.Check(extreme.m_Status == S::StochasticStatus::NonFiniteResult, "overflow weight");
    return test.Finish("StochasticVarianceReductionTests");
}
