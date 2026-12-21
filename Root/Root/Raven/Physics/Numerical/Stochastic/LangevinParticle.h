#pragma once

#include "Raven/Math/Stochastic/EulerMaruyama.h"

namespace Raven::ph::numerical
{
// 自由粒子。SI 単位で質量 [kg]、緩和率 [1/s]、熱エネルギー kBT [J] を指定します。
struct LangevinParticleConfig
{
    double m_Mass = 1;
    double m_RelaxationRate = 0;
    double m_ThermalEnergy = 0;
};

struct LangevinParticleState
{
    math::DenseVector<double, 3> m_Position{};
    math::DenseVector<double, 3> m_Velocity{};
};

// 速度は厳密 OU 遷移、位置は台形則です。noise は標準正規変数です。
[[nodiscard]] math::stochastic::StochasticResult<LangevinParticleState> StepLangevinExactVelocityTrapezoid(
    const LangevinParticleConfig& config, const LangevinParticleState& state, double deltaTime,
    const math::DenseVector<double, 3>& standardNormal);

// 位置・速度とも更新前の状態を使う Euler–Maruyama。noise は Wiener 増分です。
[[nodiscard]] math::stochastic::StochasticResult<LangevinParticleState> StepLangevinEulerMaruyama(
    const LangevinParticleConfig& config, const LangevinParticleState& state,
    const math::stochastic::WienerIncrement<double, 3>& increment);
}
