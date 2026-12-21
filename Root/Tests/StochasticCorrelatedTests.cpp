#include "StochasticTestSupport.h"
#include "Raven/Math/Stochastic/CorrelatedEulerMaruyama.h"
namespace S = Raven::math::stochastic;
namespace M = Raven::math;
namespace T = StochasticTests;
struct Model
{
    bool EvaluateDrift(double, const M::DenseVector<double, 3>&, M::DenseVector<double, 3>& a) const
    {
        a = {.1, -.2, .3};
        return true;
    }
    bool EvaluateDiffusion(double, const M::DenseVector<double, 3>&, M::DenseMatrixRect<double, 3, 2>& b) const
    {
        b = {{{1, 0}, {0, 2}, {1, -1}}};
        return true;
    }
};
struct NonCommutative
{
    bool EvaluateDrift(double, const M::DenseVector<double, 2>&, M::DenseVector<double, 2>& a) const
    {
        a = {};
        return true;
    }
    bool EvaluateDiffusion(double, const M::DenseVector<double, 2>& x, M::DenseMatrix<double, 2>& b) const
    {
        b = {{{1, 0}, {0, x[0]}}};
        return true;
    }
};
int main()
{
    T::TestContext test;
    const M::DenseMatrix<double, 2> covariance{{{1, .6}, {.6, 2}}};
    const auto factor = S::CovarianceFactor<double, 2>::Prepare(covariance);
    test.Check(factor.has_value(), "factor");
    if (factor == std::nullopt)
    {
        return test.Finish("StochasticCorrelatedTests");
    }
    const auto reconstructed = M::DenseMultiply(factor->GetLower(), M::DenseTranspose(factor->GetLower()));
    test.Check(T::Near(reconstructed[0][1], .6), "reconstruct");
    M::Pcg32 rng(20261222, 651);
    std::array<M::RunningStatistics<double>, 2> stats;
    T::PairedStatistics cross;
    for (int i = 0; i < 65536; ++i)
    {
        const auto value = factor->Transform(S::DrawWienerIncrement<double, 2>(rng, .125).m_Value);
        test.Check(value.m_Status == S::StochasticStatus::Success, "transform");
        stats[0].Add(value.m_Value.m_DeltaQ[0]);
        stats[1].Add(value.m_Value.m_DeltaQ[1]);
        cross.Add(value.m_Value.m_DeltaQ[0], value.m_Value.m_DeltaQ[1]);
    }
    T::CheckNormal(test, stats[0], 0, .125, "correlation 0");
    T::CheckNormal(test, stats[1], 0, .25, "correlation 1");
    cross.Check(test, .075, .125, .25, "covariance");
    const auto three = S::CovarianceFactor<double, 3>::Prepare({{{1, .25, -.4}, {.25, 1, .2}, {-.4, .2, 1}}}, true);
    test.Check(three.has_value(), "3D correlation factor");
    M::Pcg32 vectorEngine(20261222, 652);
    std::array<M::RunningStatistics<double>, 3> vectorStats;
    std::array<T::PairedStatistics, 3> vectorPairs;
    for (int i = 0; i < 65536; ++i)
    {
        const auto value =
            three->Transform(S::DrawWienerIncrement<double, 3>(vectorEngine, .25).m_Value).m_Value.m_DeltaQ;
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            vectorStats[axis].Add(value[axis]);
        }
        vectorPairs[0].Add(value[0], value[1]);
        vectorPairs[1].Add(value[0], value[2]);
        vectorPairs[2].Add(value[1], value[2]);
    }
    for (const auto& axis : vectorStats)
    {
        T::CheckNormal(test, axis, 0, .25, "3D axis");
    }
    vectorPairs[0].Check(test, .0625, .25, .25, "3D XY");
    vectorPairs[1].Check(test, -.1, .25, .25, "3D XZ");
    vectorPairs[2].Check(test, .05, .25, .25, "3D YZ");
    M::Pcg32 paths(20261222, 653);
    std::array<M::RunningStatistics<double>, 3> stateStats;
    std::array<T::PairedStatistics, 3> pairs;
    for (int i = 0; i < 65536; ++i)
    {
        M::DenseVector<double, 3> x{};
        M::DenseVector<double, 2> total{};
        for (int j = 0; j < 8; ++j)
        {
            const auto increment = S::DrawWienerIncrement<double, 2>(paths, .125).m_Value;
            total[0] += increment.m_DeltaW[0];
            total[1] += increment.m_DeltaW[1];
            const auto next = S::CorrelatedEulerMaruyamaStep(Model{}, j * .125, x, *factor, increment);
            test.Check(next.m_Status == S::StochasticStatus::Success, "correlated EM");
            x = next.m_Value.m_State;
        }
        const auto direct = S::CorrelatedEulerMaruyamaStep(Model{}, 0., M::DenseVector<double, 3>{}, *factor,
            S::WienerIncrement<double, 2>{1., total});
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            test.Check(T::Near(direct.m_Value.m_State[axis], x[axis]), "common correlated path");
        }
        for (int j = 0; j < 3; ++j)
        {
            stateStats[j].Add(x[j]);
        }
        pairs[0].Add(x[0], x[1]);
        pairs[1].Add(x[0], x[2]);
        pairs[2].Add(x[1], x[2]);
    }
    T::CheckNormal(test, stateStats[0], .1, 1, "SDE X");
    T::CheckNormal(test, stateStats[1], -.2, 8, "SDE Y");
    T::CheckNormal(test, stateStats[2], .3, 1.8, "SDE Z");
    pairs[0].Check(test, 1.2, 1, 8, "XY");
    pairs[1].Check(test, .4, 1, 1.8, "XZ");
    pairs[2].Check(test, -2.8, 8, 1.8, "YZ");
    M::Pcg32 nonCommutativeEngine(20261222, 654);
    const auto identity = S::CovarianceFactor<double, 2>::Prepare(M::DenseIdentity<double, 2>());
    M::RunningStatistics<double> batchMeans;
    for (int batch = 0; batch < 16; ++batch)
    {
        M::RunningStatistics<double> batchStats;
        for (int path = 0; path < 4096; ++path)
        {
            M::DenseVector<double, 2> x{};
            for (int j = 0; j < 8; ++j)
            {
                const auto update = S::CorrelatedEulerMaruyamaStep(
                    NonCommutative{}, j * .125, x, *identity,
                    S::DrawWienerIncrement<double, 2>(nonCommutativeEngine, .125).m_Value);
                test.Check(update.m_Status == S::StochasticStatus::Success, "noncommutative EM");
                x = update.m_Value.m_State;
            }
            batchStats.Add(x[1] * x[1]);
        }
        batchMeans.Add(*batchStats.GetMean());
    }
    const double nonCommutativeMean = *batchMeans.GetMean();
    const double standardError = std::sqrt(*batchMeans.GetVariance(M::VarianceKind::Sample) / 16);
    std::cout << "noncommutative EM second=" << nonCommutativeMean << " SE=" << standardError << '\n';
    test.Check(std::abs(nonCommutativeMean - .4375) <= 6 * standardError, "noncommutative moment");
    test.Check(S::CovarianceFactor<double, 2>::Prepare({{{1, 1}, {1, 1}}}) == std::nullopt, "PSD reject");
    test.Check(S::CovarianceFactor<double, 2>::Prepare({{{1, .6}, {.2, 2}}}) == std::nullopt, "asymmetry reject");
    return test.Finish("StochasticCorrelatedTests");
}
