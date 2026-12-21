#include "Raven/Math/Stochastic/BrownianMotion.h"
#include "Raven/Math/Stochastic/OrnsteinUhlenbeck.h"
#include "StochasticTestSupport.h"

namespace Math = Raven::math;
namespace Stochastic = Math::stochastic;
namespace Tests = StochasticTests;

int main()
{
    Tests::TestContext test;
    constexpr std::array times{1.0, 2.0, 4.0};
    Math::Pcg32 brownianEngine(20261221, 201);
    Math::Pcg32 ouEngine(20261221, 202);
    Math::Pcg32 exactEngine(20261221, 205);
    const Stochastic::OrnsteinUhlenbeckConfig<double> config{2, 1, .5};
    std::array<Math::RunningStatistics<double>, 3> brownianStats;
    std::array<Math::RunningStatistics<double>, 3> ouStats;
    std::array<Math::RunningStatistics<double>, 3> directStats;
    for (std::size_t p = 0; p < Tests::SampleCount; ++p)
    {
        Math::DenseVector<double, 1> brownian{-.25};
        double ou = .3;
        double accumulated = -.25;
        std::size_t sampleIndex = 0;
        for (int k = 1; k <= 32; ++k)
        {
            const auto increment = Stochastic::DrawWienerIncrement<double, 1>(brownianEngine, .125);
            const auto brownianResult = Stochastic::StepBrownianMotion(brownian, increment.m_Value, Stochastic::BrownianMotionConfig<double>{.5});
            const auto ouResult = Stochastic::SampleOrnsteinUhlenbeckExact(ouEngine, config, ou, .125);
            test.Check(increment.m_Status == Stochastic::StochasticStatus::Success && brownianResult.m_Status == Stochastic::StochasticStatus::Success &&
                ouResult.m_Status == Stochastic::StochasticStatus::Success, "process path status");
            brownian = brownianResult.m_Value;
            ou = ouResult.m_Value;
            accumulated += .5 * increment.m_Value.m_DeltaW[0];
            test.Check(brownian[0] == accumulated, "Brownian direct increment");
            if (k == 8 || k == 16 || k == 32)
            {
                brownianStats[sampleIndex].Add(brownian[0]);
                ouStats[sampleIndex].Add(ou);
                const auto direct = Stochastic::SampleOrnsteinUhlenbeckExact(exactEngine, config, .3, times[sampleIndex]);
                test.Check(direct.m_Status == Stochastic::StochasticStatus::Success, "OU one step");
                directStats[sampleIndex].Add(direct.m_Value);
                ++sampleIndex;
            }
        }
    }
    for (std::size_t i = 0; i < times.size(); ++i)
    {
        const double time = times[i];
        const double mean = 1 - .7 * std::exp(-2 * time);
        const double variance = .0625 * -std::expm1(-4 * time);
        Tests::CheckNormal(test, brownianStats[i], -.25, .25 * time, "Brownian terminal");
        Tests::CheckNormal(test, ouStats[i], mean, variance, "OU sequential");
        Tests::CheckNormal(test, directStats[i], mean, variance, "OU one-step terminal");
    }
    Math::Pcg32 stationaryEngine(20261221, 203);
    Math::RunningStatistics<double> stationaryStats;
    Tests::PairedStatistics halfLag;
    Tests::PairedStatistics fullLag;
    for (std::size_t p = 0; p < Tests::SampleCount; ++p)
    {
        const double initial = Math::SampleNormal<double>(stationaryEngine, 1, .25);
        double state = initial;
        for (int k = 1; k <= 16; ++k)
        {
            const auto next = Stochastic::SampleOrnsteinUhlenbeckExact(stationaryEngine, config, state, .125);
            test.Check(next.m_Status == Stochastic::StochasticStatus::Success, "stationary OU step");
            state = next.m_Value;
            if (k == 4)
            {
                halfLag.Add(initial, state);
            }
            if (k == 8)
            {
                fullLag.Add(initial, state);
            }
        }
        stationaryStats.Add(state);
    }
    Tests::CheckNormal(test, stationaryStats, 1, .0625, "OU stationary");
    halfLag.Check(test, .0625 * std::exp(-1.), .0625, .0625, "OU half-second covariance");
    fullLag.Check(test, .0625 * std::exp(-2.), .0625, .0625, "OU one-second covariance");
    const double expected = .3 + .5 * std::sqrt(.125) * 1.25;
    const auto zeroTheta = Stochastic::StepOrnsteinUhlenbeckExact(Stochastic::OrnsteinUhlenbeckConfig<double>{0, 1, .5}, .3, .125, 1.25);
    const auto smallTheta = Stochastic::StepOrnsteinUhlenbeckExact(Stochastic::OrnsteinUhlenbeckConfig<double>{1e-12, 1, .5}, .3, .125, 1.25);
    test.Check(Tests::Near(zeroTheta.m_Value, expected) && Tests::Near(smallTheta.m_Value, expected, 1e-10, 0), "OU Brownian limit");
    const auto before = stationaryEngine.GetState();
    const auto deterministic = Stochastic::SampleOrnsteinUhlenbeckExact(stationaryEngine, Stochastic::OrnsteinUhlenbeckConfig<double>{2, 1, 0}, .3, .125);
    test.Check(deterministic.m_Status == Stochastic::StochasticStatus::Success && Tests::Near(deterministic.m_Value, 1 - .7 * std::exp(-.25)) && stationaryEngine.GetState() == before, "deterministic no draw");
    test.Check(Stochastic::SampleOrnsteinUhlenbeckExact(stationaryEngine, config, .3, 0.).m_Value == .3 && stationaryEngine.GetState() == before, "zero OU no draw");
    test.Check(Stochastic::SampleOrnsteinUhlenbeckExact(stationaryEngine, Stochastic::OrnsteinUhlenbeckConfig<double>{-1, 1, .5}, .3, .125).m_Status == Stochastic::StochasticStatus::InvalidInput && stationaryEngine.GetState() == before, "invalid OU no draw");
    test.Check(Stochastic::EvaluateOUTransition(Stochastic::OrnsteinUhlenbeckConfig<double>{0, 0, std::numeric_limits<double>::max()}, 4.).m_Status == Stochastic::StochasticStatus::NonFiniteResult, "OU overflow");
    Math::Pcg32 floatEngine(20261221, 204);
    auto floatCopy = floatEngine;
    float state = .3f;
    float repeat = state;
    double doubleState = state;
    for (int i = 0; i < 100; ++i)
    {
        const float z = Math::SampleNormal<float>(floatEngine, 0, 1);
        const float zRepeat = Math::SampleNormal<float>(floatCopy, 0, 1);
        state = Stochastic::StepOrnsteinUhlenbeckExact(Stochastic::OrnsteinUhlenbeckConfig<float>{2, 1, .5}, state, .125f, z).m_Value;
        repeat = Stochastic::StepOrnsteinUhlenbeckExact(Stochastic::OrnsteinUhlenbeckConfig<float>{2, 1, .5}, repeat, .125f, zRepeat).m_Value;
        doubleState = Stochastic::StepOrnsteinUhlenbeckExact(config, doubleState, .125, double(z)).m_Value;
        test.Check(state == repeat && Tests::Near(state, doubleState, 2e-6, 2e-5), "float OU");
    }
    return test.Finish("StochasticProcessTests");
}
