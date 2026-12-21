#include "StochasticTestSupport.h"
#include "Raven/Math/Stochastic/MetropolisHastings.h"
#include "Raven/Math/Statistics/ChainDiagnostics.h"
namespace S = Raven::math::stochastic;
namespace M = Raven::math;
namespace T = StochasticTests;
template <std::size_t N, typename Target>
void RunChains(T::TestContext& test, const std::array<M::DenseVector<double, N>, 4>& starts, std::uint64_t stream,
               double deviation, Target target, const M::DenseVector<double, N>& expected,
               const M::DenseMatrix<double, N>& covariance, double minEss, double maxRhat)
{
    std::array<std::array<std::vector<double>, N>, 4> chains;
    std::array<std::array<std::vector<double>, N>, 4> squares;
    std::array<std::vector<double>, 4> products;
    for (std::size_t c = 0; c < 4; ++c)
    {
        M::Pcg32 rng(20261222, stream + c);
        S::MetropolisState<double, N> state{starts[c], target(starts[c]), false};
        std::size_t accepted = 0;
        for (int i = 0; i < 4096 + 32768; ++i)
        {
            auto next = S::SampleMetropolisHastings(rng, state, target, [deviation](auto& engine, const auto& x)
                                                    { return S::GaussianRandomWalk(engine, x, deviation); });
            test.Check(next.m_Status == S::StochasticStatus::Success, "MH step");
            state = next.m_Value;
            if (i >= 4096)
            {
                accepted += state.m_IsAccepted;
                for (std::size_t j = 0; j < N; ++j)
                {
                    chains[c][j].push_back(state.m_State[j]);
                    squares[c][j].push_back(std::pow(state.m_State[j] - expected[j], 2));
                }
                if constexpr (N == 2)
                {
                    products[c].push_back((state.m_State[0] - expected[0]) * (state.m_State[1] - expected[1]));
                }
            }
        }
        const double rate = accepted / 32768.;
        std::cout << "MCMC stream=" << stream + c << " acceptance=" << rate << '\n';
        if constexpr (N == 1)
        {
            test.Check(rate >= .4 && rate <= .85, "acceptance");
        }
    }
    for (std::size_t axis = 0; axis < N; ++axis)
    {
        std::array<std::span<const double>, 4> views{};
        double mean = 0;
        double second = 0;
        double varianceMean = 0;
        double varianceSecond = 0;
        double ess = 0;
        for (std::size_t c = 0; c < 4; ++c)
        {
            views[c] = chains[c][axis];
            const auto diag = M::DiagnoseChain<double>(views[c]);
            const auto sq = M::DiagnoseChain<double>(squares[c][axis]);
            test.Check(diag && sq && diag->m_EffectiveSampleSize && sq->m_MonteCarloStandardError, "diagnostics");
            if (!diag || !sq || !diag->m_EffectiveSampleSize || !sq->m_MonteCarloStandardError)
            {
                return;
            }
            test.Check(*diag->m_EffectiveSampleSize >= minEss, "ESS");
            ess += *diag->m_EffectiveSampleSize;
            mean += diag->m_Mean / 4;
            second += sq->m_Mean / 4;
            varianceMean += std::pow(*diag->m_MonteCarloStandardError / 4, 2);
            varianceSecond += std::pow(*sq->m_MonteCarloStandardError / 4, 2);
        }
        const auto rhat = M::SplitRhat<double>(views);
        std::cout << "MCMC axis=" << axis << " mean=" << mean << " second=" << second << " ESS=" << ess
                  << " Rhat=" << rhat.value_or(0) << '\n';
        test.Check(std::abs(mean - expected[axis]) <= 6 * std::sqrt(varianceMean), "mean MCSE");
        test.Check(std::abs(second - covariance[axis][axis]) <= 6 * std::sqrt(varianceSecond), "second MCSE");
        test.Check(rhat && *rhat <= maxRhat, "Rhat");
    }
    if constexpr (N == 2)
    {
        double mean = 0;
        double variance = 0;
        for (const auto& p : products)
        {
            const auto d = M::DiagnoseChain<double>(p);
            if (!d || !d->m_MonteCarloStandardError)
            {
                test.Check(false, "cross diagnostics");
                return;
            }
            mean += d->m_Mean / 4;
            variance += std::pow(*d->m_MonteCarloStandardError / 4, 2);
        }
        test.Check(std::abs(mean - covariance[0][1]) <= 6 * std::sqrt(variance), "cross MCSE");
    }
}
int main()
{
    T::TestContext test;
    RunChains<1>(
        test, {{{-4}, {-1}, {1}, {4}}}, 631, 1., [](const auto& x) { return -.5 * x[0] * x[0]; }, {0}, {{{1}}}, 1000,
        1.02);
    RunChains<2>(
        test, {{{-4, -4}, {0, 0}, {4, 4}, {2, -2}}}, 635, .8,
        [](const auto& x)
        {
            const double a = x[0] - 1;
            const double b = x[1] + 1;
            return -.5 * (2 * a * a - 1.2 * a * b + b * b) / 1.64;
        },
        {1, -1}, {{{1, .6}, {.6, 2}}}, 500, 1.03);
    M::Pcg32 rng(20261222, 639);
    auto target = [](const M::DenseVector<double, 1>& x) { return -.5 * x[0] * x[0]; };
    S::MetropolisState<double, 1> current{{0}, 0, false};
    std::vector<double> values;
    std::vector<double> squares;
    for (int i = 0; i < 4096 + 65536; ++i)
    {
        auto next =
            S::SampleMetropolisHastings(rng, current, target,
                                        [](auto& engine, const auto& x)
                                        {
                                            const double y = M::SampleNormal<double>(engine, 1., 2.);
                                            return S::MetropolisProposal<double, 1>{
                                                {y}, -.125 * (y - 1) * (y - 1), -.125 * (x[0] - 1) * (x[0] - 1)};
                                        });
        test.Check(next.m_Status == S::StochasticStatus::Success, "asymmetric");
        current = next.m_Value;
        if (i >= 4096)
        {
            values.push_back(current.m_State[0]);
            squares.push_back(current.m_State[0] * current.m_State[0]);
        }
    }
    auto d = M::DiagnoseChain<double>(values);
    auto s = M::DiagnoseChain<double>(squares);
    test.Check(d && s && d->m_EffectiveSampleSize && *d->m_EffectiveSampleSize >= 500 &&
                   std::abs(d->m_Mean) <= 6 * *d->m_MonteCarloStandardError &&
                   std::abs(s->m_Mean - 1) <= 6 * *s->m_MonteCarloStandardError,
               "asymmetric distribution");
    const auto outside = S::MetropolisHastingsStep(current, S::MetropolisProposal<double, 1>{{3}, 0, 0},
                                                   -std::numeric_limits<double>::infinity(), 0.);
    test.Check(outside.m_Status == S::StochasticStatus::Success && outside.m_Value.m_IsAccepted == false, "outside");
    const S::MetropolisState<double, 1> origin{{0}, 0, false};
    const S::MetropolisProposal<double, 1> asymmetric{{1}, -1, -2};
    const auto rejected = S::MetropolisHastingsStep(origin, asymmetric, -.5, .3);
    const auto accepted = S::MetropolisHastingsStep(origin, asymmetric, -.5, .2);
    test.Check(rejected.m_Value.m_IsAccepted == false && accepted.m_Value.m_IsAccepted &&
                   rejected.m_Value.m_State == origin.m_State,
               "Hastings ratio");
    const std::array<double, 4> constant{2, 2, 2, 2};
    const auto constantDiagnostic = M::DiagnoseChain<double>(constant);
    test.Check(constantDiagnostic && constantDiagnostic->m_EffectiveSampleSize.has_value() == false,
               "constant chain ESS");
    return test.Finish("StochasticMCMCTests");
}
