#include "StochasticTestSupport.h"
#include "Raven/Math/Stochastic/AdaptiveEulerMaruyama.h"
namespace S = Raven::math::stochastic;
namespace M = Raven::math;
namespace T = StochasticTests;
struct GbmModel
{
    bool EvaluateDrift(double, const M::DenseVector<double, 1>& x, M::DenseVector<double, 1>& a) const
    {
        a[0] = .3 * x[0];
        return true;
    }
    bool EvaluateDiffusion(double, const M::DenseVector<double, 1>& x, M::DenseMatrix<double, 1>& b) const
    {
        b[0][0] = .5 * x[0];
        return true;
    }
};
struct ConstantModel
{
    bool m_IsValid = true;
    bool EvaluateDrift(double, const M::DenseVector<double, 1>&, M::DenseVector<double, 1>& a) const
    {
        a[0] = 2;
        return m_IsValid;
    }
    bool EvaluateDiffusion(double, const M::DenseVector<double, 1>&, M::DenseMatrix<double, 1>& b) const
    {
        b[0][0] = 1;
        return true;
    }
};
int main()
{
    T::TestContext test;
    M::Pcg32 rng(20261222, 611);
    M::RunningStatistics<double> left, right;
    T::PairedStatistics cross, parentLeft, parentRight;
    for (std::size_t i = 0; i < 65536; ++i)
    {
        auto p = S::DrawWienerIncrement<double, 1>(rng, .5);
        auto c = S::SampleBrownianBridge(rng, p.m_Value, .125);
        const double a = c.m_Value.m_Left.m_DeltaW[0];
        const double b = c.m_Value.m_Right.m_DeltaW[0];
        test.Check(c.m_Status == S::StochasticStatus::Success && T::Near(a + b, p.m_Value.m_DeltaW[0]), "bridge sum");
        left.Add(a);
        right.Add(b);
        cross.Add(a, b);
        parentLeft.Add(p.m_Value.m_DeltaW[0], a);
        parentRight.Add(p.m_Value.m_DeltaW[0], b);
    }
    T::CheckNormal(test, left, 0, .125, "bridge left");
    T::CheckNormal(test, right, 0, .375, "bridge right");
    cross.Check(test, 0, .125, .375, "bridge covariance");
    parentLeft.Check(test, .125, .5, .125, "parent left");
    parentRight.Check(test, .375, .5, .375, "parent right");
    M::Pcg32 vectorRng(20261222, 612);
    const auto vectorParent = S::DrawWienerIncrement<double, 3>(vectorRng, .25).m_Value;
    const auto before = vectorRng;
    const auto endpoint = S::SampleBrownianBridge(vectorRng, vectorParent, .25);
    auto expectedRng = before;
    test.Check(endpoint.m_Value.m_Left.m_DeltaW == vectorParent.m_DeltaW &&
                   vectorRng.NextUInt32() == expectedRng.NextUInt32(),
               "endpoint RNG");
    const auto split3 = S::BrownianBridgeSplit(vectorParent, .1, M::DenseVector<double, 3>{.1, -.2, .3});
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        test.Check(T::Near(split3.m_Value.m_Left.m_DeltaW[axis] + split3.m_Value.m_Right.m_DeltaW[axis],
                           vectorParent.m_DeltaW[axis]),
                   "3D bridge");
    }
    test.Check(S::SampleBrownianBridge(vectorRng, vectorParent, -.1).m_Status == S::StochasticStatus::InvalidInput,
               "invalid split");
    std::array<M::RunningStatistics<double>, 3> axisStats;
    std::array<T::PairedStatistics, 3> axisPairs;
    for (std::size_t path = 0; path < 65536; ++path)
    {
        const auto parent = S::DrawWienerIncrement<double, 3>(vectorRng, .25);
        const auto split = S::SampleBrownianBridge(vectorRng, parent.m_Value, .1);
        const auto& axis = split.m_Value.m_Left.m_DeltaW;
        test.Check(split.m_Status == S::StochasticStatus::Success, "3D bridge status");
        for (std::size_t i = 0; i < 3; ++i)
        {
            axisStats[i].Add(axis[i]);
        }
        axisPairs[0].Add(axis[0], axis[1]);
        axisPairs[1].Add(axis[0], axis[2]);
        axisPairs[2].Add(axis[1], axis[2]);
    }
    for (const auto& stat : axisStats)
    {
        T::CheckNormal(test, stat, 0, .1, "3D bridge axis");
    }
    for (const auto& pair : axisPairs)
    {
        pair.Check(test, 0, .1, .1, "3D bridge independence");
    }
    std::array<double, 2> errors{};
    std::array<std::size_t, 2> median{};
    for (int k = 0; k < 2; ++k)
    {
        M::Pcg32 engine(20261222, 613);
        S::AdaptiveSDEConfig<double> config;
        config.m_AbsoluteTolerance = config.m_RelativeTolerance = k == 0 ? .02 : .005;
        M::RunningStatistics<double> error;
        std::vector<std::size_t> candidates;
        std::size_t rejects = 0;
        for (int path = 0; path < 8192; ++path)
        {
            auto result = S::AdaptiveEulerMaruyama<GbmModel, double, 1, 1>(GbmModel{}, engine, {0, {1}}, 1., config);
            test.Check(result.m_Status == S::AdaptiveStatus::Success && result.m_Value.m_Time == 1, "adaptive result");
            const double exact = std::exp(.175 + .5 * result.m_TotalWiener[0]);
            error.Add(std::pow(result.m_Value.m_State[0] - exact, 2));
            candidates.push_back(result.m_Candidates);
            rejects += result.m_Rejected;
        }
        std::sort(candidates.begin(), candidates.end());
        median[k] = candidates[candidates.size() / 2];
        errors[k] = std::sqrt(*error.GetMean());
        std::cout << "Adaptive tol=" << config.m_AbsoluteTolerance << " RMS=" << errors[k]
                  << " candidates median=" << median[k] << " rejected=" << rejects << '\n';
    }
    test.Check(errors[1] < errors[0] && median[1] > median[0], "adaptive convergence");
    S::AdaptiveSDEConfig<double> config;
    config.m_MaxCandidates = 1;
    auto limited = S::AdaptiveEulerMaruyama<GbmModel, double, 1, 1>(GbmModel{}, rng, {0, {1}}, 1., config);
    test.Check(limited.m_Status == S::AdaptiveStatus::StepLimit, "candidate budget");
    config.m_MaxCandidates = 1000000;
    config.m_MinStep = config.m_MaxStep;
    config.m_AbsoluteTolerance = 1e-15;
    config.m_RelativeTolerance = 0;
    M::Pcg32 forced(20261222, 614);
    const auto rejected = S::AdaptiveEulerMaruyama<GbmModel, double, 1, 1>(GbmModel{}, forced, {0, {1}}, 1., config);
    test.Check(rejected.m_Status == S::AdaptiveStatus::StepTooSmall && rejected.m_Rejected == 1 &&
                   rejected.m_Value.m_State[0] == 0,
               "rejection and unpublished state");
    config = {};
    const auto additive = S::AdaptiveEulerMaruyama<ConstantModel, double, 1, 1>(ConstantModel{}, forced, {0, {1}}, 1., config);
    test.Check(additive.m_Status == S::AdaptiveStatus::Success && additive.m_Rejected == 0 &&
        T::Near(additive.m_Value.m_State[0], 3 + additive.m_TotalWiener[0]), "constant drift path sum");
    const auto failed = S::AdaptiveEulerMaruyama<ConstantModel, double, 1, 1>(ConstantModel{false}, forced, {0, {1}}, 1., config);
    test.Check(failed.m_Status == S::AdaptiveStatus::EvaluationFailure, "callback failure");
    return test.Finish("StochasticAdaptiveTests");
}
