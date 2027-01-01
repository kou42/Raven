// 熱・電磁気・天体のCPU公開ヘッダーだけをincludeする。Scene、Entity、PhysicsWorldは使わない。
#include "Raven/Physics/Astro/AstroGravityWorld.h"
#include "Raven/Physics/Coupling/ThermalExchange.h"
#include "Raven/Physics/Electromagnetism/ElectromagneticWorld.h"
#include "Raven/Physics/Electromagnetism/YeeFDTD.h"
#include "Raven/Physics/Thermal/ThermalWorld.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <utility>
#include <vector>

namespace Numerical = Raven::ph::numerical;
namespace Physics = Raven::ph;
using AstroBodyState = Physics::AstroBodyState;
using AstroGravityWorld = Physics::AstroGravityWorld;
using AstroVector3 = Physics::AstroVector3;
using ChargedBodyState = Physics::ChargedBodyState;
using ElectromagneticWorld = Physics::ElectromagneticWorld;
using MathVec3 = Raven::math::Vec3;
using ThermalBody = Physics::ThermalBody;
using ThermalWorld = Physics::ThermalWorld;

namespace
{
constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
constexpr float Infinity = std::numeric_limits<float>::infinity();

// NDEBUG でもチェックを無効にしない。
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

bool IsNear(double value, double expected, double tolerance)
{
    return std::abs(value - expected) <= tolerance;
}

ThermalBody MakeThermalBody(float temperature, float mass)
{
    ThermalBody body{};
    body.Temperature = temperature;
    body.Mass = mass;
    return body;
}

void TestThermalConduction()
{
    // 2物体の温度差は exp(-G(1/Ca+1/Cb)t) で減る。熱量の合計は変わらない。
    ThermalBody hot = MakeThermalBody(400.0f, 1.0f);
    ThermalBody cold = MakeThermalBody(300.0f, 3.0f);
    ThermalWorld world;
    Check(world.RegisterBody(hot) && world.RegisterBody(cold) && world.RegisterBody(hot) == false, "register thermal bodies");
    Physics::ThermalContact contact{};
    contact.BodyA = &hot;
    contact.BodyB = &cold;
    contact.ThermalConductance = 5.0f;
    Check(world.RegisterContact(contact), "register contact");

    Physics::ThermalBodyExchangeLog log(64u, 64u);
    world.SetExchangeLog(&log);
    for (int step = 0; step < 600; ++step)
    {
        world.Step(0.1f);
    }
    const double rate = 5.0 * (1.0 / 500.0 + 1.0 / 1500.0);
    Check(IsNear(hot.Temperature - cold.Temperature, 100.0 * std::exp(-rate * 60.0), 0.1), "conduction decay");
    Check(IsNear(500.0 * hot.Temperature + 1500.0 * cold.Temperature, 650000.0, 20.0), "conduction energy");
    Check(log.m_Heats.IsComplete() && log.m_Heats.GetStep() == 600u && log.m_Heats.GetSamples().size() == 1u
        && log.m_Heats.GetSamples()[0].m_HeatToA < 0.0f, "exchange log");
    world.SetExchangeLog(nullptr);

    const float before = hot.Temperature;
    for (const float timeStep : { 0.0f, -0.1f, NaN, Infinity })
    {
        world.Step(timeStep);
        Check(hot.Temperature == before && world.GetLastSubstepCount() == 0u, "invalid thermal time step");
    }

    // 登録を外すと、その物体を参照する境界も外れる。
    Check(world.UnregisterBody(cold) && world.UnregisterBody(cold) == false && world.GetContactCount() == 0u, "unregister thermal body");
    Check(world.RegisterContact(contact) == false, "contact with an unregistered body");
}

void TestThermalEnvironment()
{
    ThermalBody body = MakeThermalBody(400.0f, 1.0f);
    ThermalWorld world;
    Check(world.RegisterBody(body), "register body");
    Physics::ThermalEnvironmentContact convection{};
    convection.Body = &body;
    convection.AmbientTemperature = 300.0f;
    convection.HeatTransferCoefficient = 10.0f;
    convection.SurfaceArea = 0.5f;
    Check(world.RegisterEnvironmentContact(convection), "register convection");
    for (int step = 0; step < 1000; ++step)
    {
        world.Step(0.1f);
    }
    Check(IsNear(body.Temperature, 300.0 + 100.0 * std::exp(-5.0 / 500.0 * 100.0), 0.05), "newton cooling");

    // 黒体 1 m^2 が絶対零度の環境へ放射する熱流は sigma T^4。
    Check(IsNear(ThermalWorld::CalculateRadiationHeatFlow(300.0f, 0.0f, 1.0f, 1.0f), -459.30, 0.05), "radiation heat flow");
    world.ClearContacts();
    Check(world.RegisterRadiationContact({ &body, 1000.0f, 0.9f, 1.0f }), "register radiation");
    const float before = body.Temperature;
    world.Step(1.0f);
    Check(body.Temperature > before && body.Temperature < 1000.0f, "radiation heats the body");

    // 融解中は温度が変わらず、液相率だけが増える。
    ThermalBody ice = MakeThermalBody(273.15f, 1.0f);
    ice.LatentHeatOfFusion = 1000.0f;
    ice.ApplyHeat(400.0f);
    Check(ice.Temperature == 273.15f && IsNear(ice.MeltFraction, 0.4, 1e-6), "phase change");
}

void TestTemperatureField()
{
    ThermalWorld world;
    Physics::GradientTemperatureField gradient({ 0.0f, 0.0f, 0.0f }, 300.0f, { 10.0f, 0.0f, 0.0f });
    Physics::TemperatureFieldRegistry& registry = world.GetTemperatureFieldRegistry();
    Check(registry.Evaluate({ 2.0f, 0.0f, 0.0f }, 250.0f) == 250.0f, "temperature fallback");
    Check(registry.RegisterField(gradient) && registry.RegisterField(gradient) == false, "register temperature field");
    Check(IsNear(registry.Evaluate({ 2.0f, 0.0f, 0.0f }, 250.0f), 320.0, 1e-4), "temperature gradient");
    // Stepで使う登録を消しても、外部が登録した場は残る。
    world.Clear();
    Check(registry.GetRegisteredFieldCount() == 1u && registry.UnregisterField(gradient)
        && registry.UnregisterField(gradient) == false, "temperature field lifetime");
}

ChargedBodyState MakeCharge(const MathVec3& position, double charge)
{
    ChargedBodyState body{};
    body.Position = position;
    body.ChargeCoulombs = charge;
    body.InverseMass = 1.0f;
    return body;
}

void TestElectromagneticFields()
{
    ElectromagneticWorld world;
    const Physics::UniformElectricField electric({ 2.0f, 0.0f, 0.0f });
    const Physics::UniformElectricField second({ 0.0f, 3.0f, 0.0f });
    const Physics::UniformMagneticField magnetic({ 0.0f, 0.0f, 2.0f });
    ChargedBodyState body = MakeCharge({}, -3.0);
    body.Velocity = { 1.0f, 0.0f, 0.0f };
    Check(world.ComputeElectricFieldForce(body).LengthSq() == 0.0f, "no electric field");
    Check(world.RegisterElectricField(electric) && world.RegisterElectricField(electric) == false
        && world.RegisterElectricField(second) && world.RegisterMagneticField(magnetic), "register fields");
    const MathVec3 electricForce = world.ComputeElectricFieldForce(body);
    Check(electricForce.x == -6.0f && electricForce.y == -9.0f && electricForce.z == 0.0f, "superposed F = qE");
    const MathVec3 magneticForce = world.ComputeMagneticFieldForce(body);
    Check(magneticForce.x == 0.0f && magneticForce.y == 6.0f && magneticForce.z == 0.0f, "F = q(v x B)");
    Check(world.UnregisterElectricField(second) && world.UnregisterElectricField(second) == false
        && world.ComputeElectricFieldForce(body).y == 0.0f, "unregister field");
}

void TestBoris()
{
    // 一様磁場の円運動。速さは変わらず、q B / m = 1 なので 1 周期は 2 pi 秒になる。
    ElectromagneticWorld world;
    const Physics::UniformMagneticField magnetic({ 0.0f, 0.0f, 1.0f });
    Check(world.RegisterMagneticField(magnetic), "register magnetic field");
    constexpr int StepsPerTurn = 1000;
    const float timeStep = static_cast<float>(2.0 * std::numbers::pi / StepsPerTurn);
    ChargedBodyState body = MakeCharge({}, 1.0);
    body.Velocity = { 1.0f, 0.0f, 0.0f };
    ChargedBodyState explicitBody = body;
    for (int step = 0; step < 10 * StepsPerTurn; ++step)
    {
        MathVec3 force{};
        Check(ElectromagneticWorld::TryComputeBorisForce(
            body, world.EvaluateMagneticField(body.Position), {}, timeStep, force), "boris force");
        body.Velocity += force * timeStep;
        body.Position += body.Velocity * timeStep;
        explicitBody.Velocity += world.ComputeMagneticFieldForce(explicitBody) * timeStep;
    }
    Check(IsNear(body.Velocity.Length(), 1.0, 1e-3), "boris keeps the speed");
    Check(body.Position.Length() < 0.05f, "boris closes the orbit");
    Check(explicitBody.Velocity.Length() > 1.1f, "step start velocity gains speed");

    MathVec3 force{ 7.0f, 0.0f, 0.0f };
    const MathVec3 field{ 0.0f, 0.0f, 1.0f };
    for (const float invalid : { 0.0f, -1.0f, NaN, Infinity })
    {
        Check(ElectromagneticWorld::TryComputeBorisForce(body, field, {}, invalid, force) == false && force.x == 7.0f, "invalid boris time step");
        ChargedBodyState fixedBody = body;
        fixedBody.InverseMass = invalid;
        Check(ElectromagneticWorld::TryComputeBorisForce(fixedBody, field, {}, timeStep, force) == false, "invalid boris mass");
    }
    Check(ElectromagneticWorld::TryComputeBorisForce(body, field, { NaN, 0.0f, 0.0f }, timeStep, force) == false
        && force.x == 7.0f, "non-finite boris result");
}

void TestCoulomb()
{
    ElectromagneticWorld world;
    std::vector<MathVec3> forces;
    const std::vector<ChargedBodyState> pair{ MakeCharge({}, 1e-5), MakeCharge({ 2.0f, 0.0f, 0.0f }, -2e-5) };
    Check(world.ComputeCoulombForces(pair, forces) && forces.size() == 2u, "coulomb pair");
    const double expected = 8.9875517923e9 * 2e-10 / 4.0;
    Check(IsNear(forces[0].x, expected, 1e-6) && forces[1].x == -forces[0].x, "opposite charges attract equally");
    const std::vector<ChargedBodyState> same{ pair[0], MakeCharge({ 2.0f, 0.0f, 0.0f }, 1e-5) };
    Check(world.ComputeCoulombForces(same, forces) && forces[0].x < 0.0f && forces[1].x > 0.0f, "like charges repel");
    const std::vector<ChargedBodyState> coincident{ pair[0], pair[0] };
    Check(world.ComputeCoulombForces(coincident, forces) && forces[0].LengthSq() == 0.0f, "coincident charges");
    Check(world.ComputeCoulombForces({}, forces) && forces.empty(), "no charges");

    // 不正な入力は計算せず、直前の統計を残す。
    Check(world.ComputeCoulombForces(pair, forces), "coulomb before invalid input");
    std::vector<ChargedBodyState> invalid = pair;
    invalid[1].Position.y = NaN;
    Check(world.ComputeCoulombForces(invalid, forces) == false && forces.empty()
        && world.GetStatistics().ActiveChargedBodyCount == 2u, "non-finite position");
    invalid = pair;
    invalid[0].ChargeCoulombs = Infinity;
    Check(world.ComputeCoulombForces(invalid, forces) == false, "non-finite charge");

    // Barnes-HutをDirectと比べる。Automaticは上側と下側の閾値の間で、選んだSolverを維持する。
    std::mt19937 random(7);
    std::uniform_real_distribution<float> coordinate(-10.0f, 10.0f);
    std::vector<ChargedBodyState> cloud;
    for (int index = 0; index < 256; ++index)
    {
        cloud.push_back(MakeCharge({ coordinate(random), coordinate(random), coordinate(random) }, index % 2 == 0 ? 1e-6 : -1e-6));
    }
    std::vector<MathVec3> reference;
    Check(world.ComputeCoulombForces(cloud, reference)
        && world.GetStatistics().CoulombSolver == Physics::CoulombSolverKind::Direct, "direct cloud");
    Physics::CoulombSolverSelectionSettings selection{};
    selection.BarnesHutBodyThreshold = 200u;
    selection.DirectBodyThreshold = 100u;
    world.SetCoulombSolverSelectionSettings(selection);
    Check(world.ComputeCoulombForces(cloud, forces)
        && world.GetStatistics().CoulombSolver == Physics::CoulombSolverKind::BarnesHut, "barnes-hut cloud");
    double error = 0.0;
    double magnitude = 0.0;
    for (std::size_t index = 0; index < forces.size(); ++index)
    {
        error += (forces[index] - reference[index]).LengthSq();
        magnitude += reference[index].LengthSq();
    }
    Check(std::sqrt(error / magnitude) < 0.01, "barnes-hut error");
    const std::span<const ChargedBodyState> all(cloud);
    Check(world.ComputeCoulombForces(all.first(150), forces)
        && world.GetStatistics().CoulombSolver == Physics::CoulombSolverKind::BarnesHut, "hysteresis keeps barnes-hut");
    Check(world.ComputeCoulombForces(all.first(50), forces)
        && world.GetStatistics().CoulombSolver == Physics::CoulombSolverKind::Direct, "hysteresis returns to direct");
}

void TestYee()
{
    // 周期境界の1次元波。許容される刻みでは発散せず、上限を超える刻みは拒否する。
    constexpr std::uint32_t CellCount = 32;
    const auto geometry = Numerical::GridGeometry::Create({}, { 1.0 / CellCount, 1.0, 1.0 }, { CellCount, 1, 1 });
    Check(geometry.has_value(), "yee geometry");
    Physics::YeeField electric{};
    Physics::YeeField magnetic{};
    constexpr std::array Axes{ Numerical::GridAxis::X, Numerical::GridAxis::Y, Numerical::GridAxis::Z };
    for (std::size_t axis = 0; axis < Axes.size(); ++axis)
    {
        const auto edge = Numerical::GridLayout::Create(*geometry, Numerical::GridPlacement::EdgeCentered, Axes[axis]);
        const auto face = Numerical::GridLayout::Create(*geometry, Numerical::GridPlacement::FaceCentered, Axes[axis]);
        Check(edge.has_value() && face.has_value(), "yee layouts");
        electric[axis].assign(edge->GetSampleCount(), 0.0);
        magnetic[axis].assign(face->GetSampleCount(), 0.0);
    }
    const auto layout = Numerical::GridLayout::Create(*geometry, Numerical::GridPlacement::EdgeCentered, Numerical::GridAxis::Y);
    const auto view = Numerical::FieldView<double>::Create(electric[1], *layout);
    Check(view.has_value(), "yee view");
    for (std::uint32_t z = 0; z < layout->GetExtent()[2]; ++z)
    {
        for (std::uint32_t x = 0; x < layout->GetExtent()[0]; ++x)
        {
            *view->TryGet({ x, 0, z }) = std::sin(2.0 * std::numbers::pi * x / CellCount);
        }
    }
    auto solver = Physics::YeeFDTD::Create(*geometry, {}, {}, electric, magnetic);
    Check(solver.has_value(), "yee create");
    const double limit = solver->GetMaximumTimeStep();
    Check(IsNear(limit, 1.0 / CellCount, 1e-12), "yee time step limit");
    Check(solver->Step(limit * 1.01) == false && solver->Step(0.0) == false && solver->Step(NaN) == false
        && solver->GetTime() == 0.0, "yee rejects unstable steps");
    double peak = 0.0;
    for (int step = 0; step < 2000; ++step)
    {
        Check(solver->Step(limit * 0.5), "yee step");
        for (const double value : solver->GetElectric()[1])
        {
            peak = std::max(peak, std::abs(value));
        }
    }
    Check(peak < 1.01, "yee stays bounded");
    electric[0].pop_back();
    Check(Physics::YeeFDTD::Create(*geometry, {}, {}, electric, magnetic).has_value() == false, "yee field size");
}

std::vector<AstroBodyState> MakeOrbit()
{
    // 等しい質量の2体が、重心のまわりを半径1で回る。G = 1、質量4、速さ1、周期2 pi。
    AstroBodyState first{};
    first.Id = { 0u, 1u };
    first.Position = { 1.0, 0.0, 0.0 };
    first.Velocity = { 0.0, 1.0, 0.0 };
    first.Mass = 4.0;
    AstroBodyState second = first;
    second.Id = { 1u, 1u };
    second.Position = { -1.0, 0.0, 0.0 };
    second.Velocity = { 0.0, -1.0, 0.0 };
    return { first, second };
}

void TestAstroOrbit()
{
    AstroGravityWorld world;
    world.SetGravitySolverSettings({ 1.0, 0.01 });
    std::vector<AstroBodyState> bodies = MakeOrbit();
    Check(world.ComputeGravityForces(bodies), "orbit forces");
    Check(IsNear(world.GetForces()[0].x, -4.0, 1e-12) && world.GetForces()[1].x == -world.GetForces()[0].x, "newton gravity");
    const double energy = world.GetLastDiagnostics().TotalEnergy;
    Check(IsNear(energy, 4.0 - 8.0, 1e-12), "orbital energy");
    const double timeStep = 2.0 * std::numbers::pi / 1000.0;
    for (int step = 0; step < 10000; ++step)
    {
        for (std::size_t index = 0; index < bodies.size(); ++index)
        {
            bodies[index].Velocity += world.GetForces()[index] * (0.5 * timeStep / bodies[index].Mass);
            bodies[index].Position += bodies[index].Velocity * timeStep;
        }
        Check(world.ComputeGravityForces(bodies), "orbit step");
        for (std::size_t index = 0; index < bodies.size(); ++index)
        {
            bodies[index].Velocity += world.GetForces()[index] * (0.5 * timeStep / bodies[index].Mass);
        }
    }
    Check(world.ComputeGravityForces(bodies) && IsNear(world.GetLastDiagnostics().TotalEnergy, energy, 1e-4), "orbit energy drift");
    Check(IsNear(bodies[0].Position.Length(), 1.0, 1e-4), "orbit radius");

    // 最小距離より近い組は、その距離での力に抑える。同一点では方向が決まらないため0にする。
    world.SetGravitySolverSettings({ 1.0, 4.0 });
    Check(world.ComputeGravityForces(MakeOrbit()) && IsNear(world.GetForces()[0].x, -1.0, 1e-12), "minimum distance");
    bodies[1].Position = bodies[0].Position;
    Check(world.ComputeGravityForces(bodies) && world.GetForces()[0].LengthSq() == 0.0, "coincident bodies");
}

void TestAstroCache()
{
    AstroGravityWorld world;
    world.SetGravitySolverSettings({ 1.0, 0.01 });
    Physics::AstroMultiRateSettings multiRate{};
    multiRate.GravityUpdateIntervalSteps = 4u;
    world.SetMultiRateSettings(multiRate);
    std::vector<AstroBodyState> bodies = MakeOrbit();
    Check(world.ComputeGravityForces(bodies) && world.GetStatistics().GravitySolveExecuted, "first solve");
    const double first = world.GetForces()[0].x;
    bodies[0].Position.x = 3.0;
    Check(world.ComputeGravityForces(bodies) && world.GetStatistics().CachedGravityForceUsed
        && world.GetForces()[0].x == first, "cached force");

    // 不正な入力は拒否し、Cacheを保つ。
    std::vector<AstroBodyState> invalid = bodies;
    invalid[1].Id = invalid[0].Id;
    Check(world.ComputeGravityForces(invalid) == false && world.GetForces().empty(), "duplicate astro id");
    invalid = bodies;
    invalid[0].Id = {};
    Check(world.ComputeGravityForces(invalid) == false, "invalid astro id");
    invalid = bodies;
    invalid[0].Mass = -1.0;
    Check(world.ComputeGravityForces(invalid) == false, "negative astro mass");
    invalid = bodies;
    invalid[0].Velocity.z = NaN;
    Check(world.ComputeGravityForces(invalid) == false, "non-finite astro velocity");
    Check(world.ComputeGravityForces(bodies) && world.GetStatistics().CachedGravityForceUsed, "cache survives rejection");

    // 番号が同じでも世代が違えば別の天体なので、古い力を使わない。
    bodies[0].Id.Generation = 2u;
    Check(world.ComputeGravityForces(bodies) && world.GetStatistics().GravitySolveExecuted
        && world.GetForces()[0].x != first, "generation invalidates cache");
    std::swap(bodies[0], bodies[1]);
    Check(world.ComputeGravityForces(bodies) && world.GetStatistics().GravitySolveExecuted, "order invalidates cache");

    // 保存した状態へ戻すと、続きの計算が一致する。設定を変えた後は古い力を使わない。
    AstroGravityWorld::RuntimeState saved;
    world.CaptureRuntimeState(saved);
    AstroGravityWorld::RuntimeState restored = saved;
    bodies[0].Position.x = -5.0;
    Check(world.ComputeGravityForces(bodies) && world.ComputeGravityForces(bodies), "advance cache");
    const double expected = world.GetForces()[0].x;
    world.RestoreRuntimeState(restored);
    Check(world.ComputeGravityForces(bodies) && world.ComputeGravityForces(bodies)
        && world.GetForces()[0].x == expected, "restore cache");
    world.SetGravitySolverSettings({ 2.0, 0.01 });
    world.RestoreRuntimeState(saved);
    Check(world.ComputeGravityForces(bodies) && world.GetStatistics().GravitySolveExecuted, "restore after settings change");
}

// 力の個数を誤って返す外部Solver。
class BrokenGravitySolver final : public Physics::GravitySolver
{
public:
    void ComputeForces(const std::vector<AstroBodyState>&, const Physics::GravitySolverSettings&,
        std::vector<AstroVector3>& outForces, Physics::AstroStatistics*) const override
    {
        outForces.assign(1u, AstroVector3{});
    }
};

void TestAstroSolvers()
{
    std::mt19937 random(11);
    std::uniform_real_distribution<double> coordinate(-10.0, 10.0);
    std::vector<AstroBodyState> bodies(300u);
    for (std::size_t index = 0; index < bodies.size(); ++index)
    {
        bodies[index].Id = { static_cast<std::uint32_t>(index), 0u };
        bodies[index].Position = { coordinate(random), coordinate(random), coordinate(random) };
        bodies[index].Mass = 1.0 + 0.01 * static_cast<double>(index);
    }
    AstroGravityWorld direct;
    AstroGravityWorld tree;
    direct.SetGravitySolverSettings({ 1.0, 0.01 });
    tree.SetGravitySolverSettings({ 1.0, 0.01 });
    Physics::AstroGravitySolverSelectionSettings selection{};
    selection.Mode = Physics::AstroGravitySolverMode::BarnesHut;
    tree.SetGravitySolverSelectionSettings(selection);
    Check(direct.ComputeGravityForces(bodies) && tree.ComputeGravityForces(bodies), "gravity solvers");
    Check(direct.GetStatistics().SolverKind == Physics::AstroGravitySolverKind::Direct
        && tree.GetStatistics().SolverKind == Physics::AstroGravitySolverKind::BarnesHut, "gravity solver kinds");
    double error = 0.0;
    double magnitude = 0.0;
    for (std::size_t index = 0; index < bodies.size(); ++index)
    {
        error += (tree.GetForces()[index] - direct.GetForces()[index]).LengthSq();
        magnitude += direct.GetForces()[index].LengthSq();
    }
    Check(std::sqrt(error / magnitude) < 0.02, "gravity barnes-hut error");

    BrokenGravitySolver broken;
    direct.SetGravitySolver(&broken);
    Check(direct.ComputeGravityForces(bodies) == false && direct.GetForces().empty(), "broken gravity solver");
    direct.SetGravitySolver(nullptr);
    Check(direct.ComputeGravityForces(bodies) && direct.GetForces().size() == bodies.size(), "recover from a broken solver");
    Check(direct.ComputeGravityForces({}) && direct.GetForces().empty(), "no astro bodies");
}
} // namespace

int main()
{
    TestThermalConduction();
    TestThermalEnvironment();
    TestTemperatureField();
    TestElectromagneticFields();
    TestBoris();
    TestCoulomb();
    TestYee();
    TestAstroOrbit();
    TestAstroCache();
    TestAstroSolvers();
    std::puts("PHS06A thermal, electromagnetism and astro PASS");
    return EXIT_SUCCESS;
}
