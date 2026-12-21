#include "Raven/Physics/Numerical/Stochastic/LangevinParticle.h"
#include "StochasticTestSupport.h"

namespace Math = Raven::math;
namespace Stochastic = Math::stochastic;
namespace Physics = Raven::ph::numerical;
namespace Tests = StochasticTests;

namespace
{
double ContinuousMSD(double variance, double rate, double time)
{
    return 2 * variance / rate * (time + std::expm1(-rate * time) / rate);
}

double DiscreteMSD(double variance, double rate, double step, int steps)
{
    const double decay = std::exp(-rate * step);
    double sum = 0;
    for (int i = 0; i <= steps; ++i)
    {
        const double firstWeight = i == 0 || i == steps ? .5 : 1;
        for (int j = 0; j <= steps; ++j)
        {
            const double secondWeight = j == 0 || j == steps ? .5 : 1;
            sum += firstWeight * secondWeight * std::pow(decay, std::abs(i - j));
        }
    }
    return variance * step * step * sum;
}

Math::DenseVector<double, 3> DrawNormals(Math::Pcg32& engine)
{
    Math::DenseVector<double, 3> normal{};
    for (double& value : normal)
    {
        value = Math::SampleNormal<double>(engine, 0, 1);
    }
    return normal;
}

double TestStationary(Tests::TestContext& test, const Physics::LangevinParticleConfig& config, std::uint64_t stream, double step, bool allAxes)
{
    constexpr double time = 2;
    const int steps = static_cast<int>(time / step);
    const double variance = config.m_ThermalEnergy / config.m_Mass;
    const double displacementVariance = DiscreteMSD(variance, config.m_RelaxationRate, step, steps);
    const double continuous = ContinuousMSD(variance, config.m_RelaxationRate, time);
    const double deviation = std::sqrt(variance);
    Math::Pcg32 engine(20261221, stream);
    std::array<Math::RunningStatistics<double>, 3> velocities;
    std::array<Math::RunningStatistics<double>, 3> positions;
    std::array<Math::RunningStatistics<double>, 3> msd;
    std::array<Tests::PairedStatistics, 3> covariance;
    Tests::PairedStatistics lag;
    for (std::size_t p = 0; p < Tests::SampleCount; ++p)
    {
        Physics::LangevinParticleState state{};
        for (double& component : state.m_Velocity)
        {
            component = deviation * Math::SampleNormal<double>(engine, 0, 1);
        }
        const double initial = state.m_Velocity[0];
        for (int k = 1; k <= steps; ++k)
        {
            const auto result = Physics::StepLangevinExactVelocityTrapezoid(config, state, step, DrawNormals(engine));
            test.Check(result.m_Status == Stochastic::StochasticStatus::Success, "Langevin exact path");
            state = result.m_Value;
            if (k == static_cast<int>(.5 / step))
            {
                lag.Add(initial, state.m_Velocity[0]);
            }
        }
        for (std::size_t i = 0; i < 3; ++i)
        {
            velocities[i].Add(state.m_Velocity[i]);
            positions[i].Add(state.m_Position[i]);
            msd[i].Add(state.m_Position[i] * state.m_Position[i]);
        }
        covariance[0].Add(state.m_Velocity[0], state.m_Velocity[1]);
        covariance[1].Add(state.m_Velocity[0], state.m_Velocity[2]);
        covariance[2].Add(state.m_Velocity[1], state.m_Velocity[2]);
    }
    const std::size_t axes = allAxes ? 3 : 1;
    std::cout << "Langevin stream=" << stream << " h=" << step << " mass=" << config.m_Mass << " E=" << config.m_ThermalEnergy
        << " gamma=" << config.m_RelaxationRate << " discrete_MSD=" << displacementVariance << " continuous_MSD=" << continuous << '\n';
    for (std::size_t i = 0; i < axes; ++i)
    {
        Tests::CheckNormal(test, velocities[i], 0, variance, "Langevin velocity");
        Tests::CheckNormal(test, positions[i], 0, displacementVariance, "Langevin position");
        const double sampleMSD = msd[i].GetMean().value();
        const double error = 6 * displacementVariance * std::sqrt(2.0 / Tests::SampleCount);
        test.Check(Tests::Near(sampleMSD, displacementVariance, error + 1e-10, 0), "Langevin MSD");
        std::cout << "MSD sample=" << sampleMSD << '\n';
    }
    if (allAxes)
    {
        for (const auto& paired : covariance)
        {
            paired.Check(test, 0, variance, variance, "Langevin cross-axis covariance");
        }
    }
    lag.Check(test, variance * std::exp(-config.m_RelaxationRate * .5), variance, variance, "Langevin lag covariance");
    return std::abs(displacementVariance - continuous);
}

void TestTransient(Tests::TestContext& test, const Physics::LangevinParticleConfig& config)
{
    constexpr double step = .125;
    Math::Pcg32 engine(20261221, 403);
    std::array<Math::RunningStatistics<double>, 3> exact;
    std::array<Math::RunningStatistics<double>, 3> em;
    for (std::size_t p = 0; p < Tests::SampleCount; ++p)
    {
        Physics::LangevinParticleState exactState{{}, {1, 0, -1}};
        auto emState = exactState;
        for (int k = 0; k < 16; ++k)
        {
            const auto normal = DrawNormals(engine);
            Stochastic::WienerIncrement<double, 3> increment{step, {}};
            for (std::size_t i = 0; i < 3; ++i)
            {
                increment.m_DeltaW[i] = std::sqrt(step) * normal[i];
            }
            // 分布を比較する実験です。同じ Z の再利用を exact/EM の強誤差として扱いません。
            const auto exactResult = Physics::StepLangevinExactVelocityTrapezoid(config, exactState, step, normal);
            const auto emResult = Physics::StepLangevinEulerMaruyama(config, emState, increment);
            test.Check(exactResult.m_Status == Stochastic::StochasticStatus::Success && emResult.m_Status == Stochastic::StochasticStatus::Success, "Langevin transient steps");
            exactState = exactResult.m_Value;
            emState = emResult.m_Value;
        }
        for (std::size_t i = 0; i < 3; ++i)
        {
            exact[i].Add(exactState.m_Velocity[i]);
            em[i].Add(emState.m_Velocity[i]);
        }
    }
    const double b = 1 - config.m_RelaxationRate * step;
    double emVariance = 0;
    for (int k = 0; k < 16; ++k)
    {
        emVariance = b * b * emVariance + 2 * config.m_RelaxationRate * (config.m_ThermalEnergy / config.m_Mass) * step;
    }
    for (std::size_t i = 0; i < 3; ++i)
    {
        const double initial = 1 - double(i);
        Tests::CheckNormal(test, exact[i], initial * std::exp(-4.), .25 * -std::expm1(-8.), "exact transient velocity");
        Tests::CheckNormal(test, em[i], initial * std::pow(b, 16), emVariance, "EM transient velocity");
    }
}
}

int main()
{
    Tests::TestContext test;
    const Physics::LangevinParticleConfig config{2, 2, .5};
    TestStationary(test, config, 401, .125, false);
    TestStationary(test, config, 402, .125, true);
    const std::array errors{TestStationary(test, config, 405, .25, false),
        TestStationary(test, config, 406, .125, false), TestStationary(test, config, 407, .0625, false)};
    for (std::size_t i = 1; i < errors.size(); ++i)
    {
        const double ratio = errors[i - 1] / errors[i];
        test.Check(ratio >= 3 && ratio <= 5, "MSD trapezoid convergence");
        std::cout << "MSD bias ratio=" << ratio << '\n';
    }
    TestTransient(test, config);
    TestStationary(test, Physics::LangevinParticleConfig{4, 2, .5}, 404, .125, false);
    TestStationary(test, Physics::LangevinParticleConfig{2, 2, 1}, 408, .125, false);
    TestStationary(test, Physics::LangevinParticleConfig{2, 1, .5}, 409, .125, false);
    TestStationary(test, Physics::LangevinParticleConfig{2, 4, .5}, 410, .125, false);
    const Physics::LangevinParticleState initial{{1, 2, 3}, {2, -1, .5}};
    const auto ballistic = Physics::StepLangevinExactVelocityTrapezoid({2, 0, .5}, initial, .1, {});
    test.Check(ballistic.m_Status == Stochastic::StochasticStatus::Success && ballistic.m_Value.m_Velocity == initial.m_Velocity && Tests::Near(ballistic.m_Value.m_Position[0], 1.2), "ballistic exact");
    const auto ballisticEM = Physics::StepLangevinEulerMaruyama({2, 0, .5}, initial, {.1, {}});
    test.Check(ballisticEM.m_Status == Stochastic::StochasticStatus::Success && ballisticEM.m_Value.m_Velocity == initial.m_Velocity && Tests::Near(ballisticEM.m_Value.m_Position[0], 1.2), "ballistic EM");
    const auto damped = Physics::StepLangevinExactVelocityTrapezoid({2, 2, 0}, initial, .1, {});
    test.Check(damped.m_Status == Stochastic::StochasticStatus::Success && Tests::Near(damped.m_Value.m_Velocity[0], 2 * std::exp(-.2)), "zero thermal energy");
    test.Check(Physics::StepLangevinEulerMaruyama({2, 2, 0}, initial, {.1, {}}).m_Value.m_Velocity[0] == 1.6, "deterministic EM");
    test.Check(Physics::StepLangevinEulerMaruyama(config, initial, {1, {}}).m_Status == Stochastic::StochasticStatus::InvalidInput, "EM stability guard");
    test.Check(Physics::StepLangevinExactVelocityTrapezoid({0, 2, .5}, initial, .1, {}).m_Status == Stochastic::StochasticStatus::InvalidInput, "invalid mass");
    test.Check(Physics::StepLangevinExactVelocityTrapezoid({2, -1, .5}, initial, .1, {}).m_Status == Stochastic::StochasticStatus::InvalidInput, "invalid rate");
    test.Check(Physics::StepLangevinExactVelocityTrapezoid({2, 2, -1}, initial, .1, {}).m_Status == Stochastic::StochasticStatus::InvalidInput, "invalid energy");
    return test.Finish("StochasticLangevinTests");
}
