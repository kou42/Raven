#include "Raven/Math/Stochastic/WienerProcess.h"
#include "StochasticTestSupport.h"

namespace Math = Raven::math;
namespace Stochastic = Math::stochastic;
namespace Tests = StochasticTests;

int main()
{
    Tests::TestContext test;
    Math::Pcg32 engine(20261221, 101);
    auto reference = engine;
    for (int i = 0; i < 1000; ++i)
    {
        const auto sample = Stochastic::DrawWienerIncrement<double, 3>(engine, .125);
        test.Check(sample.m_Status == Stochastic::StochasticStatus::Success, "Wiener status");
        for (double value : sample.m_Value.m_DeltaW)
        {
            test.Check(value == std::sqrt(.125) * Math::SampleNormal<double>(reference, 0, 1), "RNG consumption");
        }
    }
    test.Check(engine.GetState() == reference.GetState() && engine.GetIncrement() == reference.GetIncrement(), "RNG integer state");
    for (int i = 0; i < 1000; ++i)
    {
        const auto sample = Stochastic::DrawWienerIncrement<double, 1>(engine, .125);
        test.Check(sample.m_Status == Stochastic::StochasticStatus::Success && sample.m_Value.m_DeltaW[0] == std::sqrt(.125) * Math::SampleNormal<double>(reference, 0, 1), "scalar RNG consumption");
    }
    test.Check(engine.GetState() == reference.GetState(), "scalar integer state");
    const auto advanced = Stochastic::AdvanceWiener(Math::DenseVector<double, 1>{2}, Stochastic::WienerIncrement<double, 1>{.125, {.5}});
    test.Check(advanced.m_Status == Stochastic::StochasticStatus::Success && advanced.m_Value[0] == 2.5, "advance Wiener state");
    const auto before = engine.GetState();
    test.Check(Stochastic::DrawWienerIncrement<double, 1>(engine, 0).m_Value.m_DeltaW[0] == 0 && engine.GetState() == before, "zero step no consumption");
    test.Check(Stochastic::DrawWienerIncrement<double, 1>(engine, -1).m_Status == Stochastic::StochasticStatus::InvalidInput && engine.GetState() == before, "invalid step no consumption");
    test.Check(Stochastic::DrawWienerIncrement<double, 1>(engine, std::numeric_limits<double>::infinity()).m_Status == Stochastic::StochasticStatus::InvalidInput, "infinite step");
    test.Check(Stochastic::SumWienerIncrements<double, 1>({}).m_Status == Stochastic::StochasticStatus::InvalidInput, "empty sum");
    const std::array malformed{Stochastic::WienerIncrement<double, 1>{0, {1}}};
    test.Check(Stochastic::SumWienerIncrements<double, 1>(malformed).m_Status == Stochastic::StochasticStatus::InvalidInput, "zero step nonzero noise");
    const std::array overflow{Stochastic::WienerIncrement<double, 1>{1, {std::numeric_limits<double>::max()}}, Stochastic::WienerIncrement<double, 1>{1, {std::numeric_limits<double>::max()}}};
    test.Check(Stochastic::SumWienerIncrements<double, 1>(overflow).m_Status == Stochastic::StochasticStatus::NonFiniteResult, "overflow sum");
    Math::Pcg32 statisticsEngine(20261221, 102);
    std::array<Math::RunningStatistics<double>, 3> statistics;
    std::array<Tests::PairedStatistics, 3> covariance;
    for (std::size_t p = 0; p < Tests::SampleCount; ++p)
    {
        const auto sample = Stochastic::DrawWienerIncrement<double, 3>(statisticsEngine, .125);
        test.Check(sample.m_Status == Stochastic::StochasticStatus::Success, "statistical path");
        const auto& w = sample.m_Value.m_DeltaW;
        for (std::size_t i = 0; i < 3; ++i)
        {
            statistics[i].Add(w[i]);
        }
        covariance[0].Add(w[0], w[1]);
        covariance[1].Add(w[0], w[2]);
        covariance[2].Add(w[1], w[2]);
    }
    for (const auto& statistic : statistics)
    {
        Tests::CheckNormal(test, statistic, 0, .125, "Wiener component");
    }
    for (const auto& paired : covariance)
    {
        paired.Check(test, 0, .125, .125, "Wiener independent covariance");
    }
    Math::Pcg32 sumEngine(20261221, 103);
    Math::RunningStatistics<double> summed;
    for (std::size_t p = 0; p < Tests::SampleCount; ++p)
    {
        std::array<Stochastic::WienerIncrement<double, 1>, 4> increments{};
        double expected = 0;
        for (auto& increment : increments)
        {
            const auto sample = Stochastic::DrawWienerIncrement<double, 1>(sumEngine, .03125);
            test.Check(sample.m_Status == Stochastic::StochasticStatus::Success, "fine increments");
            increment = sample.m_Value;
            expected += increment.m_DeltaW[0];
        }
        const auto sum = Stochastic::SumWienerIncrements<double, 1>(increments);
        test.Check(sum.m_Status == Stochastic::StochasticStatus::Success && sum.m_Value.m_DeltaTime == .125 && sum.m_Value.m_DeltaW[0] == expected, "shared path sum");
        summed.Add(sum.m_Value.m_DeltaW[0]);
    }
    Tests::CheckNormal(test, summed, 0, .125, "summed Wiener path");
    Math::Pcg32 floatEngine(20261221, 101);
    auto floatCopy = floatEngine;
    const auto first = Stochastic::DrawWienerIncrement<float, 3>(floatEngine, .125f);
    const auto second = Stochastic::DrawWienerIncrement<float, 3>(floatCopy, .125f);
    test.Check(first.m_Status == Stochastic::StochasticStatus::Success && first.m_Value.m_DeltaW == second.m_Value.m_DeltaW, "float repeatability");
    const std::array floatIncrements{first.m_Value, second.m_Value};
    const auto floatSum = Stochastic::SumWienerIncrements<float, 3>(floatIncrements);
    test.Check(floatSum.m_Status == Stochastic::StochasticStatus::Success && floatSum.m_Value.m_DeltaW[0] == first.m_Value.m_DeltaW[0] * 2, "float sum");
    return test.Finish("StochasticWienerTests");
}
