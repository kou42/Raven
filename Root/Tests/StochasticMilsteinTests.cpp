#include "StochasticTestSupport.h"
#include "Raven/Math/Stochastic/Milstein.h"
#include "Raven/Math/Stochastic/EulerMaruyama.h"
namespace S = Raven::math::stochastic;
namespace M = Raven::math;
namespace T = StochasticTests;
template <typename Real> struct Gbm
{
    bool EvaluateDrift(Real, const M::DenseVector<Real, 1>& x, M::DenseVector<Real, 1>& a) const
    {
        a[0] = Real(.3) * x[0];
        return true;
    }
    bool EvaluateDiffusion(Real, const M::DenseVector<Real, 1>& x, M::DenseMatrix<Real, 1>& b) const
    {
        b[0][0] = Real(.5) * x[0];
        return true;
    }
    bool EvaluateDiffusionDerivative(Real, const M::DenseVector<Real, 1>&, Real& d) const
    {
        d = Real(.5);
        return true;
    }
};
struct AdditiveModel
{
    bool m_IsValid = true;
    double m_Derivative = 0;
    bool EvaluateDrift(double, const M::DenseVector<double, 1>& x, M::DenseVector<double, 1>& a) const
    {
        a[0] = 2 * (1 - x[0]);
        return m_IsValid;
    }
    bool EvaluateDiffusion(double, const M::DenseVector<double, 1>&, M::DenseMatrix<double, 1>& b) const
    {
        b[0][0] = .5;
        return true;
    }
    bool EvaluateDiffusionDerivative(double, const M::DenseVector<double, 1>&, double& d) const
    {
        d = m_Derivative;
        return true;
    }
};
int main()
{
    T::TestContext test;
    const auto step = S::ScalarMilsteinStep(Gbm<double>{}, 0., M::DenseVector<double, 1>{2},
                                            S::WienerIncrement<double, 1>{.125, {.2}});
    test.Check(step.m_Status == S::StochasticStatus::Success &&
                   T::Near(step.m_Value.m_State[0], 2 + .075 + .2 + .25 * (.04 - .125)),
               "Milstein step");
    const auto single = S::ScalarMilsteinStep(Gbm<float>{}, 0.f, M::DenseVector<float, 1>{2},
                                              S::WienerIncrement<float, 1>{.125f, {.2f}});
    test.Check(T::Near(single.m_Value.m_State[0], step.m_Value.m_State[0], 1e-5, 0), "float");
    M::Pcg32 additive(20261222, 602);
    const auto increment = S::DrawWienerIncrement<double, 1>(additive, .125).m_Value;
    const M::DenseVector<double, 1> initial{2};
    const auto milsteinValue = S::ScalarMilsteinStep(AdditiveModel{}, 0., initial, increment);
    const auto emValue = S::EulerMaruyamaStep(AdditiveModel{}, 0., initial, increment);
    test.Check(milsteinValue.m_Value.m_State == emValue.m_Value.m_State, "additive EM limit");
    test.Check(S::ScalarMilsteinStep(AdditiveModel{false}, 0., initial, increment).m_Status ==
                   S::StochasticStatus::EvaluationFailure,
               "failed callback");
    test.Check(
        S::ScalarMilsteinStep(AdditiveModel{true, std::numeric_limits<double>::infinity()}, 0., initial, increment)
                .m_Status == S::StochasticStatus::NonFiniteResult,
        "invalid derivative");
    test.Check(S::ScalarMilsteinStep(AdditiveModel{false}, 0., initial, {}).m_Value.m_State == initial, "zero step");
    M::Pcg32 rng(20261222, 601);
    std::array<M::RunningStatistics<double>, 4> milstein, em, mean;
    for (int path = 0; path < 32768; ++path)
    {
        std::array<double, 64> fine{};
        double total = 0;
        for (auto& dw : fine)
        {
            dw = M::SampleNormal<double>(rng) / 8;
            total += dw;
        }
        const double exact = std::exp(.175 + .5 * total);
        for (int level = 0; level < 4; ++level)
        {
            const int n = 8 << level;
            const int stride = 64 / n;
            const double h = 1. / n;
            M::DenseVector<double, 1> x{1}, y{1};
            for (int i = 0; i < n; ++i)
            {
                double dw = 0;
                for (int j = 0; j < stride; ++j)
                {
                    dw += fine[i * stride + j];
                }
                const S::WienerIncrement<double, 1> pathIncrement{h, {dw}};
                const auto a = S::ScalarMilsteinStep(Gbm<double>{}, i * h, x, pathIncrement);
                const auto b = S::EulerMaruyamaStep(Gbm<double>{}, i * h, y, pathIncrement);
                test.Check(a.m_Status == S::StochasticStatus::Success && b.m_Status == S::StochasticStatus::Success,
                           "GBM path");
                x = a.m_Value.m_State;
                y = b.m_Value.m_State;
            }
            milstein[level].Add(std::pow(x[0] - exact, 2));
            em[level].Add(std::pow(y[0] - exact, 2));
            mean[level].Add(x[0]);
        }
    }
    double slopeM = 0;
    double slopeE = 0;
    for (int i = 0; i < 4; ++i)
    {
        const double rms = std::sqrt(*milstein[i].GetMean());
        const double rmsEm = std::sqrt(*em[i].GetMean());
        slopeM += (1.5 - i) * std::log2(rms) / 5;
        slopeE += (1.5 - i) * std::log2(rmsEm) / 5;
        std::cout << "Milstein h=" << 1. / (8 << i) << " RMS=" << rms << " EM=" << rmsEm
                  << " weak_bias=" << *mean[i].GetMean() - std::exp(.3)
                  << " CI95_half=" << 1.96 * std::sqrt(*mean[i].GetVariance(M::VarianceKind::Sample) / 32768) << '\n';
    }
    std::cout << "Milstein slope=" << slopeM << " EM=" << slopeE << '\n';
    test.Check(slopeM >= .8 && slopeM <= 1.2 && slopeE >= .35 && slopeE <= .75 &&
                   *milstein[3].GetMean() < *em[3].GetMean(),
               "strong order");
    return test.Finish("StochasticMilsteinTests");
}
