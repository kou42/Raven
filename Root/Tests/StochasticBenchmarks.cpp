#include "Raven/Math/Stochastic/OrnsteinUhlenbeck.h"
#include "Raven/Math/Statistics/RunningStatistics.h"
#include "Raven/Physics/Numerical/Stochastic/LangevinParticle.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>

namespace Math = Raven::math;
namespace Stochastic = Math::stochastic;
namespace Physics = Raven::ph::numerical;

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
template <typename TStep>
bool Measure(const char* pName, TStep&& step)
{
    double checksum = 0;
    for (int i = 0; i < 10000; ++i)
    {
        checksum += step(i);
    }
    std::array<double, 5> elapsed{};
    const auto before = g_Allocations;
    for (double& sample : elapsed)
    {
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 100000; ++i)
        {
            checksum += step(i);
        }
        sample = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / 100000;
    }
    const auto allocations = g_Allocations - before;
    std::sort(elapsed.begin(), elapsed.end());
    std::cout << pName << " median_ns=" << elapsed[2] << " max_ns=" << elapsed.back() << " allocations=" << allocations << " checksum=" << checksum << '\n';
    return allocations == 0 && std::isfinite(checksum);
}

struct ReferenceModel
{
    bool EvaluateDrift(double, const Math::DenseVector<double, 3>& x, Math::DenseVector<double, 3>& drift) const
    {
        for (std::size_t i = 0; i < 3; ++i)
        {
            drift[i] = -2 * x[i];
        }
        return true;
    }
    bool EvaluateDiffusion(double, const Math::DenseVector<double, 3>&, Math::DenseMatrix<double, 3>& diffusion) const
    {
        for (std::size_t i = 0; i < 3; ++i)
        {
            diffusion[i][i] = .5;
        }
        return true;
    }
};
}

int main()
{
    constexpr double h = 1.0 / 60;
    Math::Pcg32 engine(20261221, 501);
    const double invalid = std::numeric_limits<double>::quiet_NaN();
    const bool w1 = Measure("Wiener 1D RNG", [&](int) {
        const auto result = Stochastic::DrawWienerIncrement<double, 1>(engine, h);
        return result.m_Status == Stochastic::StochasticStatus::Success ? result.m_Value.m_DeltaW[0] : invalid;
    });
    const bool w3 = Measure("Wiener 3D RNG", [&](int) {
        const auto result = Stochastic::DrawWienerIncrement<double, 3>(engine, h);
        return result.m_Status == Stochastic::StochasticStatus::Success ? result.m_Value.m_DeltaW[0] : invalid;
    });
    Math::DenseVector<double, 3> emState{};
    const bool em = Measure("EM 3D external", [&](int i) {
        const auto result = Stochastic::EulerMaruyamaStep(ReferenceModel{}, 0., emState, Stochastic::WienerIncrement<double, 3>{h, {i % 2 == 0 ? .1 : -.1, .02, -.03}});
        emState = result.m_Value.m_State;
        return result.m_Status == Stochastic::StochasticStatus::Success ? emState[0] : invalid;
    });
    const Stochastic::OrnsteinUhlenbeckConfig<double> config{2, 1, .5};
    double ouState = .3;
    const bool ou = Measure("OU 1D external Z", [&](int i) {
        const auto result = Stochastic::StepOrnsteinUhlenbeckExact(config, ouState, h, i % 2 == 0 ? 1. : -1.);
        ouState = result.m_Value;
        return result.m_Status == Stochastic::StochasticStatus::Success ? ouState : invalid;
    });
    const bool sampled = Measure("OU 1D RNG", [&](int) {
        const auto result = Stochastic::SampleOrnsteinUhlenbeckExact(engine, config, ouState, h);
        ouState = result.m_Value;
        return result.m_Status == Stochastic::StochasticStatus::Success ? ouState : invalid;
    });
    Physics::LangevinParticleState state{};
    const Physics::LangevinParticleConfig particle{2, 2, .5};
    const bool langevin = Measure("Langevin 3D external Z", [&](int i) {
        const auto result = Physics::StepLangevinExactVelocityTrapezoid(particle, state, h, {i % 2 == 0 ? 1. : -1., .2, -.3});
        state = result.m_Value;
        return result.m_Status == Stochastic::StochasticStatus::Success ? state.m_Velocity[0] : invalid;
    });
    Math::RunningStatistics<double> statistics;
    const auto before = g_Allocations;
    const auto start = std::chrono::steady_clock::now();
    constexpr int paths = 65536;
    for (int p = 0; p < paths; ++p)
    {
        double value = .3;
        for (int k = 0; k < 16; ++k)
        {
            const auto result = Stochastic::SampleOrnsteinUhlenbeckExact(engine, config, value, .125);
            if (result.m_Status != Stochastic::StochasticStatus::Success)
            {
                return 1;
            }
            value = result.m_Value;
        }
        statistics.Add(value);
    }
    const auto allocations = g_Allocations - before;
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::cout << "OU ensemble paths=" << paths << " seconds=" << seconds << " paths_per_second=" << paths / seconds
        << " allocations=" << allocations << " statistics_bytes=" << sizeof(statistics) << '\n';
    return w1 && w3 && em && ou && sampled && langevin && allocations == 0 ? 0 : 1;
}
