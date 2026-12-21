#include "Raven/Math/Stochastic/Milstein.h"
#include "Raven/Math/Stochastic/AdaptiveEulerMaruyama.h"
#include "Raven/Math/Stochastic/MarkovChain.h"
#include "Raven/Math/Stochastic/GaussianProcess.h"
#include "Raven/Math/Stochastic/MetropolisHastings.h"
#include "Raven/Math/Stochastic/CorrelatedEulerMaruyama.h"
#include "Raven/Math/Sampling/VarianceReduction.h"
#include "Raven/Math/Statistics/ChainDiagnostics.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>

namespace Math = Raven::math;
namespace S = Raven::math::stochastic;
namespace
{
std::size_t g_Allocations = 0;
}
void* operator new(std::size_t size)
{
    ++g_Allocations;
    if (void* pMemory = std::malloc(size == 0 ? 1 : size))
    {
        return pMemory;
    }
    throw std::bad_alloc{};
}
void operator delete(void* pMemory) noexcept
{
    std::free(pMemory);
}
void operator delete(void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}
namespace
{
using BenchClock = std::chrono::steady_clock;
struct Gbm
{
    bool EvaluateDrift(double, const Math::DenseVector<double, 1>& x, Math::DenseVector<double, 1>& a) const
    {
        a[0] = .3 * x[0];
        return true;
    }
    bool EvaluateDiffusion(double, const Math::DenseVector<double, 1>& x, Math::DenseMatrix<double, 1>& b) const
    {
        b[0][0] = .5 * x[0];
        return true;
    }
    bool EvaluateDiffusionDerivative(double, const Math::DenseVector<double, 1>&, double& value) const
    {
        value = .5;
        return true;
    }
};
template <typename F> bool Measure(const char* pName, F&& step)
{
    double checksum = 0;
    for (int i = 0; i < 10000; ++i)
    {
        checksum += step(i);
    }
    std::array<double, 5> samples{};
    const auto before = g_Allocations;
    for (double& sample : samples)
    {
        const auto start = BenchClock::now();
        for (int i = 0; i < 100000; ++i)
        {
            checksum += step(i);
        }
        sample = std::chrono::duration<double, std::nano>(BenchClock::now() - start).count() / 100000;
    }
    const auto allocations = g_Allocations - before;
    std::sort(samples.begin(), samples.end());
    std::cout << pName << " median_ns=" << samples[2] << " max_ns=" << samples.back() << " allocations=" << allocations
              << " checksum=" << checksum << '\n';
    return allocations == 0 && std::isfinite(checksum);
}
template <std::size_t N> bool MeasureGP()
{
    S::GaussianProcess<double, N, 1> gp;
    std::array<Math::DenseVector<double, 1>, N> x{};
    Math::DenseVector<double, N> y{};
    for (std::size_t i = 0; i < N; ++i)
    {
        x[i][0] = static_cast<double>(i) / N;
        y[i] = std::sin(x[i][0]);
    }
    auto start = BenchClock::now();
    const auto status = gp.Fit(x, y, {1, .2, 1e-5, 0});
    const double fit = std::chrono::duration<double, std::micro>(BenchClock::now() - start).count();
    start = BenchClock::now();
    double checksum = 0;
    for (int i = 0; i < 1000; ++i)
    {
        auto pred = gp.Predict({i / 1000.});
        if (pred.m_Status != S::StochasticStatus::Success)
        {
            return false;
        }
        checksum += pred.m_Value.m_Mean;
    }
    std::cout << "GP N=" << N << " fit_us=" << fit
              << " predict_us=" << std::chrono::duration<double, std::micro>(BenchClock::now() - start).count() / 1000
              << " bytes=" << sizeof(gp) << " checksum=" << checksum << '\n';
    return status == S::StochasticStatus::Success;
}
} // namespace
int main()
{
    Math::Pcg32 rng(20261222, 691);
    bool ok = Measure("Milstein external",
                      [&](int i)
                      {
                          return S::ScalarMilsteinStep(Gbm{}, 0., Math::DenseVector<double, 1>{1 + i * .00001},
                                                       S::WienerIncrement<double, 1>{.125, {.02}})
                              .m_Value.m_State[0];
                      });
    ok = Measure("Bridge RNG",
                 [&](int)
                 {
                     return S::SampleBrownianBridge(rng, S::WienerIncrement<double, 1>{.125, {.02}}, .0625)
                         .m_Value.m_Left.m_DeltaW[0];
                 }) &&
         ok;
    const auto chain = S::MarkovChain<double, 2>::Prepare({{{.8, .2}, {.3, .7}}});
    std::size_t state = 0;
    ok = Measure("Markov N2",
                 [&](int)
                 {
                     state = chain->Sample(rng, state).m_Value;
                     return static_cast<double>(state);
                 }) &&
         ok;
    Math::DenseMatrix<double, 16> matrix{};
    for (auto& row : matrix)
    {
        row.fill(1. / 16);
    }
    const auto chain16 = S::MarkovChain<double, 16>::Prepare(matrix);
    ok = Measure("Markov N16", [&](int i) { return static_cast<double>(chain16->Sample(rng, i % 16).m_Value); }) && ok;
    const auto cov = S::CovarianceFactor<double, 1>::Prepare({{{2}}});
    ok = Measure("Correlated EM",
                 [&](int i)
                 {
                     return S::CorrelatedEulerMaruyamaStep(Gbm{}, 0., Math::DenseVector<double, 1>{1 + i * .00001},
                                                           *cov, S::WienerIncrement<double, 1>{.125, {.02}})
                         .m_Value.m_State[0];
                 }) &&
         ok;
    ok = MeasureGP<16>() && MeasureGP<64>() && MeasureGP<128>() && ok;
    auto start = BenchClock::now();
    std::size_t evaluations = 0;
    double checksum = 0;
    for (int i = 0; i < 8192; ++i)
    {
        const auto path = S::AdaptiveEulerMaruyama<Gbm, double, 1, 1>(Gbm{}, rng, {0, {1}}, 1., {});
        ok = ok && path.m_Status == S::AdaptiveStatus::Success;
        evaluations += path.m_Candidates;
        checksum += path.m_Value.m_State[0];
    }
    std::cout << "Adaptive paths=8192 seconds=" << std::chrono::duration<double>(BenchClock::now() - start).count()
              << " candidates=" << evaluations << " checksum=" << checksum << '\n';
    start = BenchClock::now();
    S::MetropolisState<double, 1> mh{{0}, 0, false};
    for (int i = 0; i < 4; ++i)
    {
        std::vector<double> chainValues;
        chainValues.reserve(32768);
        for (int j = 0; j < 36864; ++j)
        {
            auto next = S::SampleMetropolisHastings(
                rng, mh, [](const auto& x) { return -.5 * x[0] * x[0]; },
                [](auto& engine, const auto& x) { return S::GaussianRandomWalk(engine, x, 1.); });
            ok = ok && next.m_Status == S::StochasticStatus::Success;
            mh = next.m_Value;
            if (j >= 4096)
            {
                chainValues.push_back(mh.m_State[0]);
            }
        }
        const auto diag = Math::DiagnoseChain<double>(chainValues);
        ok = ok && diag.has_value();
        checksum += diag->m_Mean;
    }
    std::cout << "MCMC four chains seconds=" << std::chrono::duration<double>(BenchClock::now() - start).count()
              << " chain_bytes=" << 32768 * sizeof(double) << " checksum=" << checksum << '\n';
    start = BenchClock::now();
    const auto importance = Math::StrictImportanceSampling<double>(
        rng, 131072,
        [](auto& engine)
        {
            const double z = Math::SampleNormal<double>(engine, 3., 1.);
            return Math::WeightedSample<double>{z > 3 ? 1. : 0., -.5 * z * z, -.5 * (z - 3) * (z - 3)};
        });
    std::cout << "IS samples=131072 seconds=" << std::chrono::duration<double>(BenchClock::now() - start).count()
              << " checksum=" << importance.m_Value.m_Value << '\n';
    return ok && importance.m_Status == S::StochasticStatus::Success ? 0 : 1;
}
