// 流体・柔体・連続体のCPU公開ヘッダーだけをincludeする。Scene、RHI、PhysicsWorldは使わない。
#include "Raven/Physics/Continuum/ContinuumWorld.h"
#include "Raven/Physics/Fluid/FluidSimulationParticipant.h"
#include "Raven/Physics/Fluid/MacFluidReference.h"
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Physics/Numerical/Grid/GridLayout.h"
#include "Raven/Physics/SoftBody/SoftBodyCloth.h"
#include "Raven/Physics/SoftBody/SoftBodyJelly.h"
#include "Raven/Physics/SoftBody/SoftBodyParticleTriangleSelfCollision.h"
#include "Raven/Physics/SoftBody/SoftBodySelfCollision.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace Continuum = Raven::ph::continuum;
namespace Numerical = Raven::ph::numerical;
namespace Physics = Raven::ph;
using FluidParticle = Physics::FluidParticle;
using MathDVec3 = Raven::math::DVec3;
using MathVec3 = Raven::math::Vec3;
using SoftBodySolver = Physics::SoftBodySolver;
using SPHSolver = Physics::SPHSolver;

namespace
{
constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
constexpr float Infinity = std::numeric_limits<float>::infinity();
constexpr float TimeStep = 1.0f / 60.0f;

// NDEBUG でもチェックを無効にしない。
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

bool IsFinite(const MathVec3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool IsSame(const MathVec3& a, const MathVec3& b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

std::vector<FluidParticle> MakeFluidBlock()
{
    std::vector<FluidParticle> particles;
    constexpr float Spacing = 0.05f;
    for (int z = 0; z < 6; ++z)
    {
        for (int y = 0; y < 6; ++y)
        {
            for (int x = 0; x < 6; ++x)
            {
                FluidParticle particle{};
                particle.Position = { x * Spacing - 0.15f, y * Spacing + 0.1f, z * Spacing - 0.15f };
                particle.Mass = 1000.0f * Spacing * Spacing * Spacing;
                particles.push_back(particle);
            }
        }
    }
    return particles;
}

Physics::SPHSettings MakeFluidSettings()
{
    Physics::SPHSettings settings{};
    settings.BoundaryEnabled = true;
    settings.BoundaryMinimum = { -0.3f, 0.0f, -0.3f };
    settings.BoundaryMaximum = { 0.3f, 1.0f, 0.3f };
    return settings;
}

// 利用側が持つ流体の参加口。連成の設定とSceneの巻き戻しは使わない。
class FluidOwner final : public Physics::FluidSimulationParticipant
{
public:
    FluidOwner() : m_Solver(MakeFluidSettings()), m_Particles(MakeFluidBlock()) {}

    void SimulateFluid(float fixedDeltaTime) override
    {
        m_Solver.Step(m_Particles, fixedDeltaTime);
    }

    SPHSolver m_Solver;
    std::vector<FluidParticle> m_Particles;
};

void TestFluid()
{
    FluidOwner first;
    FluidOwner second;
    Check(first.GetFluidCouplingBinding() == nullptr && first.GetRewindParticipant() == nullptr, "fluid participant defaults");

    // 立方体の中央の粒子では、密度が静止密度に近い。
    first.m_Solver.ComputeDensityAndPressure(first.m_Particles);
    const float density = first.m_Particles[3u * 36u + 3u * 6u + 3u].Density;
    Check(density > 850.0f && density < 1150.0f, "sph density");

    // 落下した流体は境界の中に留まる。独立した2つの解は一致する。
    for (int step = 0; step < 120; ++step)
    {
        first.SimulateFluid(TimeStep);
        second.SimulateFluid(TimeStep);
    }
    Check(first.m_Solver.GetLastSubstepCount() > 1u && first.m_Solver.GetLastMinimumSubstepDeltaTime() < TimeStep, "cfl substeps");
    float height = 0.0f;
    for (std::size_t index = 0; index < first.m_Particles.size(); ++index)
    {
        const MathVec3& position = first.m_Particles[index].Position;
        Check(IsFinite(position) && position.y >= 0.0f && std::abs(position.x) <= 0.3f && std::abs(position.z) <= 0.3f, "fluid boundary");
        Check(IsSame(position, second.m_Particles[index].Position), "independent fluid instances");
        height += position.y / static_cast<float>(first.m_Particles.size());
    }
    Check(height < 0.15f, "fluid settles");

    // 空の配列と不正な刻みでは何も変えない。
    std::vector<FluidParticle> empty;
    first.m_Solver.Step(empty, TimeStep);
    for (const bool isAdaptive : { true, false })
    {
        Physics::SPHSettings settings = MakeFluidSettings();
        settings.StableTimeStepEnabled = isAdaptive;
        SPHSolver solver(settings);
        for (const float timeStep : { 0.0f, -TimeStep, NaN, Infinity })
        {
            std::vector<FluidParticle> particles = first.m_Particles;
            solver.Step(particles, timeStep);
            Check(solver.GetLastSubstepCount() == 0u && std::memcmp(particles.data(), first.m_Particles.data(),
                particles.size() * sizeof(FluidParticle)) == 0, "invalid fluid time step");
        }
    }

    // 粒子の順序を保ったまま、利用側が配列を再確保して続けられる。
    std::vector<FluidParticle> moved;
    moved.reserve(first.m_Particles.size() * 2u);
    moved.assign(first.m_Particles.begin(), first.m_Particles.end());
    first.m_Particles = std::move(moved);
    first.SimulateFluid(TimeStep);
    second.SimulateFluid(TimeStep);
    Check(IsSame(first.m_Particles.back().Position, second.m_Particles.back().Position), "fluid storage reallocation");
}

void TestMacFluid()
{
    // 壁で囲んだ格子の発散を、投影で取り除く。
    const auto geometry = Numerical::GridGeometry::Create({}, { 0.25, 0.25, 0.25 }, { 4, 4, 4 });
    Check(geometry.has_value(), "mac geometry");
    Physics::MacVelocity velocity{};
    constexpr std::array Axes{ Numerical::GridAxis::X, Numerical::GridAxis::Y, Numerical::GridAxis::Z };
    for (std::size_t axis = 0; axis < Axes.size(); ++axis)
    {
        const auto layout = Numerical::GridLayout::Create(*geometry, Numerical::GridPlacement::FaceCentered, Axes[axis]);
        Check(layout.has_value(), "mac layout");
        for (std::size_t index = 0; index < layout->GetSampleCount(); ++index)
        {
            velocity[axis].push_back(std::sin(static_cast<double>(index + axis)));
        }
    }
    Numerical::LinearWorkspace workspace;
    const auto projection = Physics::ProjectMacVelocity(*geometry, {}, velocity, {}, workspace);
    Check(projection.has_value() && projection->m_DivergenceBefore > 1.0 && projection->m_DivergenceAfter < 1e-6, "mac projection");
    velocity[0].pop_back();
    Check(Physics::ProjectMacVelocity(*geometry, {}, velocity, {}, workspace).has_value() == false, "mac velocity size");
}

void TestCloth()
{
    // 上辺の両端を固定した布を、自己衝突と球を含めて進める。Heapと内蔵Arenaの結果は一致する。
    Physics::SoftBodySolverSettings settings{};
    SoftBodySolver frame(settings);
    settings.TemporaryAllocatorMode = Physics::SoftBodyTemporaryAllocatorMode::Heap;
    SoftBodySolver heap(settings);
    Physics::SoftBodyClothSettings clothSettings{};
    clothSettings.Rows = 8u;
    clothSettings.Columns = 8u;
    const Physics::SoftBodyCloth cloth = Physics::SoftBodyClothBuilder::Build(frame, clothSettings);
    const Physics::SoftBodyCloth heapCloth = Physics::SoftBodyClothBuilder::Build(heap, clothSettings);
    const MathVec3 pinned = frame.GetParticles()[cloth.GetParticleIndex(0u, 0u)].Position;
    for (SoftBodySolver* pSolver : { &frame, &heap })
    {
        pSolver->AddSphereCollider(pinned + MathVec3{ 0.5f, -0.6f, 0.05f }, 0.2f);
    }
    const Physics::SoftBodySelfCollisionSettings particleSettings{};
    const Physics::SoftBodyParticleTriangleSelfCollisionSettings triangleSettings{};
    for (int step = 0; step < 120; ++step)
    {
        frame.StepWithSelfCollisions(TimeStep, cloth, particleSettings, triangleSettings);
        heap.StepWithSelfCollisions(TimeStep, heapCloth, particleSettings, triangleSettings);
    }
    Check(IsSame(frame.GetParticles()[cloth.GetParticleIndex(0u, 0u)].Position, pinned), "pinned particle");
    for (std::size_t index = 0; index < frame.GetParticles().size(); ++index)
    {
        Check(IsFinite(frame.GetParticles()[index].Position)
            && IsSame(frame.GetParticles()[index].Position, heap.GetParticles()[index].Position), "cloth allocator modes");
    }
    for (const Physics::XPBDDistanceConstraint& constraint : frame.GetDistanceConstraints())
    {
        const float length = (frame.GetParticles()[constraint.ParticleA].Position
            - frame.GetParticles()[constraint.ParticleB].Position).Length();
        Check(length < constraint.RestLength * 1.2f, "cloth stretch");
    }

    const std::vector<Physics::SoftBodyParticle> before = frame.GetParticles();
    for (const float timeStep : { 0.0f, -TimeStep, NaN, Infinity })
    {
        frame.Step(timeStep);
        frame.StepWithSelfCollisions(timeStep, cloth, particleSettings, triangleSettings);
        Check(IsSame(frame.GetParticles().back().Position, before.back().Position)
            && IsSame(frame.GetParticles().back().Velocity, before.back().Velocity), "invalid cloth time step");
    }
}

void TestJelly()
{
    SoftBodySolver solver;
    Physics::SoftBodyJellySettings settings{};
    Physics::SoftBodyJelly jelly = Physics::SoftBodyJellyBuilder::Build(solver, settings);
    const float restVolume = Physics::ComputeSoftBodyJellyVolume(solver, jelly);
    solver.AddPlaneCollider({ 0.0f, 1.0f, 0.0f }, -1.0f);
    for (int step = 0; step < 240; ++step)
    {
        Physics::StepSoftBodyJelly(solver, jelly, TimeStep);
    }
    const float volume = Physics::ComputeSoftBodyJellyVolume(solver, jelly);
    Check(std::abs(volume / restVolume - 1.0f) < 0.05f, "jelly volume");
    for (const Physics::SoftBodyParticle& particle : solver.GetParticles())
    {
        Check(IsFinite(particle.Position) && particle.Position.y > -1.01f, "jelly stays above the plane");
    }
    const MathVec3 position = solver.GetParticles().front().Position;
    for (const float timeStep : { 0.0f, NaN, Infinity })
    {
        Physics::StepSoftBodyJelly(solver, jelly, timeStep);
        solver.StepWithVolumeConstraints(timeStep, jelly.VolumeConstraints);
        Check(IsSame(solver.GetParticles().front().Position, position), "invalid jelly time step");
    }
}

void TestContinuum()
{
    // 1つの四面体の底面を固定し、頂点へ荷重をかける。
    const std::vector<MathDVec3> points{ { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    const std::vector<Continuum::TetCell> cells{ { 0, 1, 2, 3 } };
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < 3u; ++node)
    {
        for (std::uint32_t axis = 0; axis < 3u; ++axis)
        {
            conditions.push_back({ node, axis, 0.0 });
        }
    }
    const auto material = Continuum::MakeLinearElasticMaterial(1e5, 0.3);
    Check(material.HasValue(), "continuum material");
    std::vector<double> load(12u, 0.0);
    load[11] = -10.0;
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(points, cells, *material);
    Check(stiffness.HasValue(), "continuum stiffness");
    const auto equilibrium = Continuum::SolveLinearElasticStatic(*stiffness, cells, load, conditions);
    // 頂点の剛性は V (lambda + 2 mu)。反力の合計は荷重とつり合う。
    const double modulus = 1e5 * 0.7 / (1.3 * 0.4);
    Check(equilibrium.HasValue() && std::abs(equilibrium->m_Displacement[11] + 10.0 * 6.0 / modulus) < 1e-9, "static displacement");
    Check(std::abs(equilibrium->m_Reaction[2] + equilibrium->m_Reaction[5] + equilibrium->m_Reaction[8] - 10.0) < 1e-9, "static reaction");

    Continuum::ContinuumDynamicsDefinition definition{};
    definition.m_RestPositions = points;
    definition.m_Cells = cells;
    definition.m_Material = *material;
    definition.m_Density = 1000.0;
    definition.m_Conditions = conditions;
    definition.m_TimeStep = static_cast<double>(TimeStep);
    const std::vector<double> zero(12u, 0.0);
    Continuum::ContinuumDynamicsParticipant first;
    Continuum::ContinuumDynamicsParticipant second;
    Check(first.Prepare(definition, load, zero, zero).HasValue() && second.Prepare(definition, load, zero, zero).HasValue(), "continuum prepare");
    Continuum::ContinuumWorld world;
    Continuum::ContinuumWorld other;
    Check(world.RegisterParticipant(first) && other.RegisterParticipant(second)
        && other.RegisterParticipant(first) == false, "continuum registration");
    for (std::uint64_t tick = 1; tick <= 60u; ++tick)
    {
        const Continuum::ContinuumStepInput input{ definition.m_TimeStep, tick, static_cast<double>(tick) * definition.m_TimeStep };
        world.StepSimulation(input);
        other.StepSimulation(input);
        Check(first.GetLastReport().m_Outcome == Continuum::ContinuumStepOutcome::Accepted, "continuum step");
    }
    Check(first.GetAcceptedState()->m_Displacement == second.GetAcceptedState()->m_Displacement
        && first.GetAcceptedState()->m_Displacement[11] < 0.0, "independent continuum worlds");
    world.SynchronizeOutputs();
    Check(first.GetOutput() != nullptr && first.GetOutput()->m_Stamp.m_Tick == 60u, "continuum output");

    // 拒否したStepは、採用済みの状態を変えない。
    const Continuum::ContinuumDynamicsStamp stamp = first.GetStamp();
    world.StepSimulation({ 0.5 * definition.m_TimeStep, 61u, 1.0 });
    Check(first.GetLastReport().m_Outcome == Continuum::ContinuumStepOutcome::TimeStepMismatch && first.GetStamp() == stamp, "continuum time step");
    load[11] = NaN;
    Check(first.SetLoad(load) == false && first.SetLoad(zero), "continuum load");
}
} // namespace

int main()
{
    TestFluid();
    TestMacFluid();
    TestCloth();
    TestJelly();
    TestContinuum();
    std::puts("PHS06B fluid, soft body and continuum PASS");
    return EXIT_SUCCESS;
}
