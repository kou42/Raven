#include "StochasticTestSupport.h"
#include "Raven/Math/Stochastic/GaussianProcess.h"
namespace S = Raven::math::stochastic;
namespace M = Raven::math;
namespace T = StochasticTests;
int main()
{
    T::TestContext test;
    S::GaussianProcess<double, 1, 1> one;
    test.Check(one.Fit({{{0}}}, {2}, {1, 1, .25, 0}) == S::StochasticStatus::Success, "fit one");
    const auto predict = one.Predict({0});
    test.Check(predict.m_Status == S::StochasticStatus::Success && T::Near(predict.m_Value.m_Mean, 1.6) &&
                   T::Near(predict.m_Value.m_LatentVariance, .2) && T::Near(predict.m_Value.m_ObservationVariance, .45),
               "analytic one");
    S::GaussianProcess<double, 2, 1> two;
    test.Check(two.Fit({{{0}, {1}}}, {1, -1}, {1, 1, .1, 0}) == S::StochasticStatus::Success, "fit two");
    const double k = std::exp(-.5);
    for (double x : {-1., 0., .5, 1., 2.})
    {
        const double a = std::exp(-.5 * x * x);
        const double b = std::exp(-.5 * (x - 1) * (x - 1));
        auto pred = two.Predict({x});
        test.Check(
            T::Near(pred.m_Value.m_Mean, (a - b) / (1.1 - k)) &&
                T::Near(pred.m_Value.m_LatentVariance, 1 - (1.1 * (a * a + b * b) - 2 * k * a * b) / (1.21 - k * k)),
            "analytic two");
    }
    S::GaussianProcess<double, 16, 1> gp;
    std::array<M::DenseVector<double, 1>, 16> inputs{};
    M::DenseVector<double, 16> y{};
    const double pi = std::acos(-1.);
    for (int i = 0; i < 16; ++i)
    {
        inputs[i][0] = i / 15.;
        y[i] = std::sin(2 * pi * inputs[i][0]);
    }
    test.Check(gp.Fit(inputs, y, {1, .2, 1e-6, 0}) == S::StochasticStatus::Success, "fit 16");
    double squared = 0;
    for (int i = 0; i <= 64; ++i)
    {
        const double x = i / 64.;
        auto pred = gp.Predict({x});
        test.Check(pred.m_Status == S::StochasticStatus::Success && pred.m_Value.m_LatentVariance >= 0,
                   "finite prediction");
        squared += std::pow(pred.m_Value.m_Mean - std::sin(2 * pi * x), 2);
    }
    std::cout << "GP RMSE=" << std::sqrt(squared / 65) << '\n';
    test.Check(std::sqrt(squared / 65) < .05, "GP RMSE");
    for (const auto& point : inputs)
    {
        test.Check(gp.Predict(point).m_Value.m_LatentVariance <= 1e-6 + 1e-12, "training variance");
    }
    const auto far = gp.Predict({100});
    test.Check(T::Near(far.m_Value.m_Mean, 0) && T::Near(far.m_Value.m_LatentVariance, 1), "far prior");
    S::GaussianProcess<float, 1, 1> floatGP;
    test.Check(floatGP.Fit({{{0}}}, {2}, {1, 1, .25f, 0}) == S::StochasticStatus::Success &&
                   T::Near(floatGP.Predict({0}).m_Value.m_Mean, 1.6, 1e-5, 0),
               "float GP");
    const auto prior = two.Predict({.5});
    test.Check(two.Fit({{{0}, {0}}}, {1, -1}, {1, 1, 0, 0}) != S::StochasticStatus::Success &&
                   T::Near(two.Predict({.5}).m_Value.m_Mean, prior.m_Value.m_Mean),
               "fit transaction");
    test.Check(two.Fit({{{0}, {0}}}, {1, -1}, {1, 1, 0, 1e-8}) == S::StochasticStatus::Success &&
                   two.GetJitter() == 1e-8,
               "jitter");
    return test.Finish("StochasticGaussianProcessTests");
}
