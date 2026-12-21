#include "Raven/Math/Stochastic/EulerMaruyama.h"
#include "Raven/Math/Stochastic/OrnsteinUhlenbeck.h"
#include "Raven/Math/Numerical/ODE/ExplicitODE.h"
#include "StochasticTestSupport.h"

namespace Math = Raven::math;
namespace Stochastic = Math::stochastic;
namespace Tests = StochasticTests;

namespace
{
struct DeterministicModel
{
    mutable int m_Evaluations = 0;
    bool m_ShouldFail = false;
    bool m_IsNonFinite = false;

    bool EvaluateDrift(double time, const Math::DenseVector<double, 2>& x, Math::DenseVector<double, 2>& drift) const
    {
        ++m_Evaluations;
        drift = {-.5 * x[0], x[0] + 2 * time};
        return m_ShouldFail == false;
    }

    bool EvaluateDiffusion(double, const Math::DenseVector<double, 2>&, Math::DenseMatrixRect<double, 2, 3>& diffusion) const
    {
        ++m_Evaluations;
        if (m_IsNonFinite)
        {
            diffusion[0][0] = std::numeric_limits<double>::infinity();
        }
        return true;
    }
};

struct RectangularModel
{
    bool EvaluateDrift(double, const Math::DenseVector<double, 2>&, Math::DenseVector<double, 2>& drift) const
    {
        drift = {2, -1};
        return true;
    }
    bool EvaluateDiffusion(double, const Math::DenseVector<double, 2>&, Math::DenseMatrixRect<double, 2, 3>& diffusion) const
    {
        diffusion = {{{1, 2, 3}, {-1, 0, .5}}};
        return true;
    }
};

template <std::floating_point T>
struct ScalarModel
{
    bool m_IsGBM = false;
    bool EvaluateDrift(T, const Math::DenseVector<T, 1>& x, Math::DenseVector<T, 1>& drift) const
    {
        drift = {m_IsGBM ? T(.4) * x[0] : T(2) * (T(1) - x[0])};
        return true;
    }
    bool EvaluateDiffusion(T, const Math::DenseVector<T, 1>& x, Math::DenseMatrixRect<T, 1, 1>& diffusion) const
    {
        diffusion = {{{m_IsGBM ? T(.6) * x[0] : T(.5)}}};
        return true;
    }
};

void CheckMean(Tests::TestContext& test, const Math::RunningStatistics<double>& samples, double expected, const char* pName)
{
    const double mean = samples.GetMean().value();
    const double error = std::sqrt(samples.GetVariance(Math::VarianceKind::Sample).value() / static_cast<double>(samples.GetCount()));
    test.Check(Tests::Near(mean, expected, 6 * error + 1e-10, 0), pName);
    std::cout << pName << " mean=" << mean << " ref=" << expected << " CI95_half=" << 1.96 * error << '\n';
}

void TestConvergence(Tests::TestContext& test, bool isGBM)
{
    constexpr std::size_t paths = 32768;
    constexpr std::array steps{8, 16, 32, 64};
    constexpr double fineStep = 1.0 / 64;
    const double a = std::exp(-2 * fineStep);
    const double c = -std::expm1(-2 * fineStep) / 2;
    const double v = -std::expm1(-4 * fineStep) / 4;
    const double bridgeDeviation = std::sqrt(v - c * c / fineStep);
    Math::Pcg32 engine(20261221, isGBM ? 302 : 301);
    const ScalarModel<double> model{isGBM};
    std::array<Math::RunningStatistics<double>, 4> squaredErrors;
    std::array<Math::RunningStatistics<double>, 4> means;
    std::array<Math::RunningStatistics<double>, 4> paired;
    for (std::size_t p = 0; p < paths; ++p)
    {
        std::array<Stochastic::WienerIncrement<double, 1>, 64> fine{};
        double exact = .3;
        double w = 0;
        for (auto& increment : fine)
        {
            const auto result = Stochastic::DrawWienerIncrement<double, 1>(engine, fineStep);
            test.Check(result.m_Status == Stochastic::StochasticStatus::Success, "reference Wiener");
            increment = result.m_Value;
            const double dw = increment.m_DeltaW[0];
            w += dw;
            if (isGBM == false)
            {
                // OU の確率積分と ΔW の共分散を保存した exact reference。
                const double integral = c / fineStep * dw + bridgeDeviation * Math::SampleNormal<double>(engine, 0, 1);
                exact = 1 + (exact - 1) * a + .5 * integral;
            }
        }
        if (isGBM)
        {
            exact = std::exp(.4 - .6 * .6 / 2 + .6 * w);
        }
        for (std::size_t level = 0; level < steps.size(); ++level)
        {
            const std::size_t block = 64 / steps[level];
            Math::DenseVector<double, 1> state{isGBM ? 1.0 : .3};
            double time = 0;
            for (std::size_t k = 0; k < 64; k += block)
            {
                const auto increment = Stochastic::SumWienerIncrements<double, 1>(std::span<const Stochastic::WienerIncrement<double, 1>>(fine).subspan(k, block));
                const auto result = Stochastic::EulerMaruyamaStep(model, time, state, increment.m_Value);
                test.Check(increment.m_Status == Stochastic::StochasticStatus::Success && result.m_Status == Stochastic::StochasticStatus::Success, "coupled EM step");
                state = result.m_Value.m_State;
                time = result.m_Value.m_Time;
            }
            const double error = state[0] - exact;
            squaredErrors[level].Add(error * error);
            means[level].Add(state[0]);
            paired[level].Add(error);
        }
    }
    std::array<double, 4> strong{};
    std::array<double, 4> weak{};
    const double exactMean = isGBM ? std::exp(.4) : 1 - .7 * std::exp(-2.);
    for (std::size_t i = 0; i < steps.size(); ++i)
    {
        const double h = 1.0 / steps[i];
        const double emMean = isGBM ? std::pow(1 + .4 * h, steps[i]) : 1 - .7 * std::pow(1 - 2 * h, steps[i]);
        weak[i] = std::abs(emMean - exactMean);
        strong[i] = std::sqrt(squaredErrors[i].GetMean().value());
        std::cout << (isGBM ? "GBM" : "OU") << " paths=" << paths << " h=" << h << " strong_RMS=" << strong[i] << " weak_bias=" << weak[i] << '\n';
        CheckMean(test, means[i], emMean, "EM mean");
        CheckMean(test, paired[i], emMean - exactMean, "paired weak bias");
        test.Check(std::isfinite(strong[i]) && strong[i] > 0, "strong finite");
        if (i > 0)
        {
            test.Check(strong[i] < strong[i - 1], "strong monotone");
            test.Check(weak[i - 1] / weak[i] >= 1.7 && weak[i - 1] / weak[i] <= 2.3, "weak analytic first order");
        }
    }
    double covariance = 0;
    double variance = 0;
    for (std::size_t i = 0; i < steps.size(); ++i)
    {
        const double centeredLogH = 1.5 - static_cast<double>(i);
        covariance += centeredLogH * std::log2(strong[i]);
        variance += centeredLogH * centeredLogH;
    }
    const double slope = covariance / variance;
    std::cout << (isGBM ? "GBM" : "OU") << " fitted strong slope=" << slope << '\n';
    test.Check(slope >= (isGBM ? .35 : .8) && slope <= (isGBM ? .75 : 1.2), "strong fit slope");
}
}

int main()
{
    Tests::TestContext test;
    const Math::DenseVector<double, 2> initial{1, 2};
    DeterministicModel model{};
    const auto deterministic = Stochastic::EulerMaruyamaStep(model, 0., initial, Stochastic::WienerIncrement<double, 3>{.1, {}});
    const auto euler = Math::ExplicitEulerStep([](double time, const Math::DenseVector<double, 2>& state) {
        return Math::DenseVector<double, 2>{-.5 * state[0], state[0] + 2 * time};
    }, 0., initial, .1);
    test.Check(deterministic.m_Status == Stochastic::StochasticStatus::Success && deterministic.m_Value.m_State == euler && model.m_Evaluations == 2, "deterministic Euler");
    const auto rectangular = Stochastic::EulerMaruyamaStep(RectangularModel{}, 0., initial, Stochastic::WienerIncrement<double, 3>{.1, {.1, -.2, .3}});
    test.Check(rectangular.m_Status == Stochastic::StochasticStatus::Success && Tests::Near(rectangular.m_Value.m_State[0], 1.8) && Tests::Near(rectangular.m_Value.m_State[1], 1.95), "rectangular diffusion");
    const auto noStep = Stochastic::EulerMaruyamaStep(model, 0., initial, Stochastic::WienerIncrement<double, 3>{});
    test.Check(noStep.m_Status == Stochastic::StochasticStatus::Success && noStep.m_Value.m_State == initial && model.m_Evaluations == 2, "zero EM no callback");
    test.Check(Stochastic::EulerMaruyamaStep(model, 0., initial, Stochastic::WienerIncrement<double, 3>{-1, {}}).m_Status == Stochastic::StochasticStatus::InvalidInput, "negative EM");
    model.m_ShouldFail = true;
    test.Check(Stochastic::EulerMaruyamaStep(model, 0., initial, Stochastic::WienerIncrement<double, 3>{.1, {}}).m_Status == Stochastic::StochasticStatus::EvaluationFailure, "callback failure");
    model.m_ShouldFail = false;
    model.m_IsNonFinite = true;
    test.Check(Stochastic::EulerMaruyamaStep(model, 0., initial, Stochastic::WienerIncrement<double, 3>{.1, {}}).m_Status == Stochastic::StochasticStatus::NonFiniteResult, "nonfinite callback");
    test.Check(Stochastic::EulerMaruyamaStep(model, std::numeric_limits<double>::max(), initial, Stochastic::WienerIncrement<double, 3>{1, {}}).m_Status == Stochastic::StochasticStatus::NonFiniteResult, "unrepresentable time progress");
    TestConvergence(test, false);
    TestConvergence(test, true);
    Math::Pcg32 engine(20261221, 303);
    Math::DenseVector<float, 1> floatState{.3f};
    Math::DenseVector<double, 1> doubleState{double(floatState[0])};
    for (int k = 0; k < 64; ++k)
    {
        const auto fine = Stochastic::DrawWienerIncrement<float, 1>(engine, 1.0f / 64);
        const auto result = Stochastic::EulerMaruyamaStep(ScalarModel<float>{}, k / 64.0f, floatState, fine.m_Value);
        const auto reference = Stochastic::EulerMaruyamaStep(ScalarModel<double>{}, k / 64.0, doubleState,
            Stochastic::WienerIncrement<double, 1>{1.0 / 64, {double(fine.m_Value.m_DeltaW[0])}});
        floatState = result.m_Value.m_State;
        doubleState = reference.m_Value.m_State;
        test.Check(result.m_Status == Stochastic::StochasticStatus::Success && reference.m_Status == Stochastic::StochasticStatus::Success && Tests::Near(floatState[0], doubleState[0], 2e-6, 2e-5), "float EM smoke");
    }
    return test.Finish("StochasticSDETests");
}
