#include "Raven/Physics/Astro/AstroGravityWorld.h"
#include "Raven/Physics/Collision/Geometry/ShapeContact.h"
#include "Raven/Physics/Collision/Geometry/TriangleMeshQuery.h"
#include "Raven/Physics/Collision/ProxyBroadPhase.h"
#include "Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h"
#include "Raven/Physics/Continuum/LinearElasticStatic.h"
#include "Raven/Physics/Electromagnetism/ElectromagneticWorld.h"
#include "Raven/Physics/Field/DenseSDFGrid.h"
#include "Raven/Physics/Field/DenseSDFSource.h"
#include "Raven/Physics/Fluid/FluidCouplingBinding.h"
#include "Raven/Physics/Fluid/FluidSimulationParticipant.h"
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Physics/Numerical/Execution/CPU/CpuDotProduct.h"
#include "Raven/Physics/Numerical/Grid/FieldView.h"
#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"
#include "Raven/Physics/Numerical/Linear/PoissonOperator.h"
#include "Raven/Physics/RigidBody/RigidBodyWorld.h"
#include "Raven/Physics/SoftBody/SoftBodyCloth.h"
#include "Raven/Physics/Standalone/SimulationWorld.h"
#include "Raven/Physics/Thermal/ThermalWorld.h"
#if RAVEN_PHYSICS_ENABLE_JOBS
#include "Raven/Core/Jobs/JobSystem.h"
#include <barrier>
#endif

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <limits>
#include <vector>

namespace Conservation = Raven::ph::conservation;
namespace Continuum = Raven::ph::continuum;
namespace Numerical = Raven::ph::numerical;

namespace
{
// NDEBUG でもチェックを無効にしない。失敗時は CTest に非ゼロ終了を返す。
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

void TestMassAndMaterial()
{
    const auto sphere = Conservation::ComputeSphereMassProperties(2.0, {Conservation::MassInputKind::Mass, 5.0});
    Check(sphere.m_Validity == Conservation::ConservationValidity::Valid && sphere.m_Value.has_value(), "sphere");
    Check(std::abs(sphere.m_Value->m_InertiaAtCenter.m_XX - 8.0) < 1e-12, "sphere inertia");
    Check(Conservation::ComputeSphereMassProperties(-2.0, {Conservation::MassInputKind::Mass, 5.0}).m_Value.has_value() == false, "invalid radius");

    const auto material = Continuum::MakeLinearElasticMaterial(100000.0, 0.3);
    Check(material.HasValue(), "material");
    Check(Continuum::MakeLinearElasticMaterial(100000.0, 0.5).HasValue() == false, "invalid poisson ratio");
}

void TestGridAndView()
{
    const auto geometry = Numerical::GridGeometry::Create({}, {0.5, 0.5, 0.5}, {2, 2, 2});
    Check(geometry.has_value(), "geometry");
    Check(geometry->FindCell({0.99, 0.1, 0.1}) == Numerical::GridIndex{1, 0, 0}, "cell");
    Check(geometry->FindCell({1.0, 0.1, 0.1}).has_value() == false, "upper bound");

    const auto layout = Numerical::GridLayout::Create(*geometry, Numerical::GridPlacement::CellCentered);
    Check(layout.has_value(), "layout");
    std::array<double, 8> storage{};
    const auto view = Numerical::FieldView<double>::Create(storage, *layout);
    Check(view.has_value(), "view");
    double* pSample = view->TryGet({1, 1, 1});
    Check(pSample != nullptr, "view sample");
    *pSample = 3.0;
    Check(storage[7] == 3.0, "borrowed storage write");
    Check(view->TryGet({2, 0, 0}) == nullptr, "view out of range");
    Check(Numerical::FieldView<double>::Create(std::span(storage).first(7), *layout).has_value() == false, "short storage");

    const std::array<Numerical::GridIndex, 1> tiles{{{0, 0, 0}}};
    auto grid = Numerical::SparseTileGrid::Create({16, 8, 8}, tiles);
    Check(grid.has_value(), "sparse grid");
    Check(grid->Set({7, 2, 3}, 2.0) && grid->Sample({7, 2, 3}) == 2.0, "sparse sample");
    Check(grid->AddTile({1, 0, 0}), "add tile");
    Check(grid->GetActiveTiles().size() == 2, "tile count");
    Check(grid->RemoveTile({0, 0, 0}) && grid->Sample({7, 2, 3}) == 0.0, "remove tile");
}

void TestSignedDistance()
{
    // 外部で用意した形状と格子から、GPU資源なしで距離配列と法線を得る。
    const auto sphere = Raven::ph::DenseSDFSource::CreateSphere({0.0f, 0.0f, 0.0f}, 1.0f);
    Check(sphere.has_value(), "sdf sphere");
    const Raven::ph::DenseSDFGrid grid{{-1.5f, -1.5f, -1.5f}, {1.0f, 1.0f, 1.0f}, {3, 3, 3}};
    std::vector<float> distances;
    for (std::uint32_t z = 0; z < grid.Size[2]; ++z)
    {
        for (std::uint32_t y = 0; y < grid.Size[1]; ++y)
        {
            for (std::uint32_t x = 0; x < grid.Size[0]; ++x)
            {
                distances.push_back(sphere->Evaluate(grid.GetCellCenter(x, y, z)));
            }
        }
    }
    const auto view = grid.TryGetDistanceView(distances);
    Check(view.has_value() && *view->TryGet({1, 1, 1}) == -1.0f && *view->TryGet({2, 1, 1}) == 0.0f, "sdf distance view");
    Raven::math::Vec3 normal{};
    Check(grid.TryGetNormal(distances, {1, 1, 1}, normal) == false, "sdf normal is undefined at the sphere center");
}

void TestCollision()
{
    // 候補の組から接触までを、Scene・Entity・MeshGeometryなしで求める。
    const std::array<Raven::ph::SphereGeometry, 3> spheres{{
        {{0.0f, 0.0f, 0.0f}, 1.0f}, {{1.5f, 0.0f, 0.0f}, 1.0f}, {{9.0f, 0.0f, 0.0f}, 1.0f}}};
    Raven::ph::ProxyBroadPhase broadPhase;
    for (std::size_t index = 0; index < spheres.size(); ++index)
    {
        Raven::ph::ProxyDescription description{};
        description.Bounds = Raven::ph::ComputeBounds(spheres[index]);
        description.UserValue = index;
        Check(broadPhase.CreateProxy(description).IsValid(), "create proxy");
    }
    std::vector<Raven::ph::ProxyPair> pairs;
    broadPhase.ComputePairs(pairs);
    Check(pairs.size() == 1, "broad phase pair");
    Raven::ph::ContactGeometry contact{};
    Check(Raven::ph::GenerateSphereSphereContact(
        spheres[broadPhase.GetUserValue(pairs[0].A)], spheres[broadPhase.GetUserValue(pairs[0].B)], contact), "narrow phase contact");
    Check(contact.PointCount == 1 && std::abs(contact.Points[0].Penetration - 0.5f) < 1e-6f, "contact depth");

    const std::array<Raven::math::Vec3, 4> positions{{
        {-2.0f, 0.0f, -2.0f}, {2.0f, 0.0f, -2.0f}, {2.0f, 0.0f, 2.0f}, {-2.0f, 0.0f, 2.0f}}};
    const std::array<std::uint32_t, 6> indices{{0, 2, 1, 0, 3, 2}};
    const Raven::ph::TriangleMeshInstance mesh{{positions, indices}, {{0.0f, 1.0f, 0.0f}}};
    Raven::ph::TriangleBVH bvh;
    Check(bvh.Build(mesh.Mesh), "triangle bvh");
    std::vector<std::uint32_t> candidates;
    const Raven::math::Vec3 origin{0.5f, 5.0f, 0.25f};
    const Raven::math::Vec3 direction{0.0f, -1.0f, 0.0f};
    Check(Raven::ph::QueryTriangleBVHByWorldRay(origin, direction, 10.0f, mesh.Pose, mesh.Offset, bvh, candidates), "ray query");
    float fraction = 0.0f;
    Raven::math::Vec3 normal{};
    Check(Raven::ph::RayCastTriangleMesh(origin, direction, 10.0f, mesh, bvh, candidates, fraction, normal), "mesh ray");
    Check(std::abs(fraction - 4.0f) < 1e-5f && normal.y > 0.99f, "mesh ray hit");
}

void TestRigidBodyWorld()
{
    // Worldの作成から剛体、重力、接触、Query、破棄までを、Sceneなしで行う。
    Raven::ph::RigidBodyWorld world;
    Raven::ph::RigidBodyDescription floor{};
    floor.Shape.Type = Raven::ColliderType::Plane;
    floor.Type = Raven::BodyType::Static;
    Raven::ph::RigidBodyDescription ball{};
    ball.Shape.Type = Raven::ColliderType::Sphere;
    ball.Shape.Radius = 0.5f;
    ball.Pose.Position = {0.0f, 2.0f, 0.0f};
    const auto floorId = world.CreateBody(floor);
    const auto ballId = world.CreateBody(ball);
    Check(floorId.IsValid() && ballId.IsValid(), "create rigid bodies");
    for (int step = 0; step < 180; ++step)
    {
        Check(world.Step(1.0f / 60.0f) == Raven::ph::RigidBodyStepResult::Completed, "rigid body step");
    }
    Raven::ph::ShapePose pose{};
    Check(world.TryGetPose(ballId, pose) && std::abs(pose.Position.y - 0.5f) < 0.01f, "ball rests on the floor");
    Check(world.GetContacts().size() == 1, "rigid body contact");
    Raven::ph::RigidBodyRayHit hit{};
    Check(world.RayCast({0.0f, 5.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 10.0f, {}, hit) && hit.Body == ballId, "rigid body ray");
    Check(world.DestroyBody(ballId) && world.IsAlive(ballId) == false && world.DestroyBody(ballId) == false, "destroy rigid body");
}

void TestForceDomains()
{
    // 重力と電場の力を、利用側が剛体Worldへ渡す。2体は引き合い、正電荷だけが電場の向きへ押される。
    Raven::ph::RigidBodyWorld world;
    world.SetGravity({});
    std::array<Raven::ph::RigidBodyId, 2> ids{};
    std::array<Raven::ph::AstroBodyState, 2> bodies{};
    for (std::uint32_t index = 0; index < ids.size(); ++index)
    {
        Raven::ph::RigidBodyDescription description{};
        description.Shape.Type = Raven::ColliderType::Sphere;
        description.Pose.Position = {index == 0 ? -2.0f : 2.0f, 0.0f, 0.0f};
        ids[index] = world.CreateBody(description);
        bodies[index].Id = {ids[index].Index, ids[index].Generation};
        bodies[index].Mass = 1.0;
    }
    Raven::ph::AstroGravityWorld gravity;
    gravity.SetGravitySolverSettings({1.0, 0.01});
    Raven::ph::ElectromagneticWorld electromagnetism;
    const Raven::ph::UniformElectricField field({0.0f, 1.0f, 0.0f});
    Check(electromagnetism.RegisterElectricField(field), "register electric field");
    for (int step = 0; step < 30; ++step)
    {
        for (std::size_t index = 0; index < ids.size(); ++index)
        {
            Raven::ph::ShapePose pose{};
            Check(world.TryGetPose(ids[index], pose), "domain pose");
            bodies[index].Position = Raven::ph::AstroVector3(pose.Position);
        }
        Check(gravity.ComputeGravityForces(bodies), "gravity forces");
        for (std::size_t index = 0; index < ids.size(); ++index)
        {
            Check(world.AddForce(ids[index], gravity.GetForces()[index].ToSceneVector()), "apply gravity");
        }
        Raven::ph::ChargedBodyState charge{};
        charge.ChargeCoulombs = 1.0;
        Check(world.AddForce(ids[0], electromagnetism.ComputeElectricFieldForce(charge)), "apply electric force");
        Check(world.Step(1.0f / 60.0f) == Raven::ph::RigidBodyStepResult::Completed, "domain step");
    }
    Raven::ph::ShapePose first{};
    Raven::ph::ShapePose second{};
    Check(world.TryGetPose(ids[0], first) && world.TryGetPose(ids[1], second), "domain result");
    Check(first.Position.x > -2.0f && std::abs(first.Position.x + second.Position.x) < 1e-5f, "mutual gravity");
    Check(first.Position.y > 0.1f && std::abs(second.Position.y) < 0.001f, "electric force");
}

void TestStateDomains()
{
    Raven::ph::ThermalBody hot{};
    hot.Temperature = 400.0f;
    Raven::ph::ThermalBody cold{};
    Raven::ph::ThermalWorld thermal;
    Check(thermal.RegisterBody(hot) && thermal.RegisterBody(cold), "register thermal bodies");
    Check(thermal.RegisterContact({&hot, &cold, 50.0f}), "thermal contact");
    thermal.Step(1.0f);
    Check(hot.Temperature < 400.0f && cold.Temperature > 293.15f, "thermal step");

    std::vector<Raven::ph::FluidParticle> particles(2);
    particles[1].Position = {0.05f, 0.0f, 0.0f};
    Raven::ph::SPHSolver fluid;
    fluid.Step(particles, 1.0f / 60.0f);
    Check(particles[0].Position.y < 0.0f && particles[1].Density > 0.0f, "fluid step");

    Raven::ph::SoftBodySolver softBody;
    const auto cloth = Raven::ph::SoftBodyClothBuilder::Build(softBody, {});
    softBody.Step(1.0f / 60.0f);
    Check(cloth.ParticleIndices.size() == softBody.GetParticles().size(), "soft body step");

    const std::array<Raven::math::DVec3, 4> points{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    const std::array<Continuum::TetCell, 1> cells{{{0, 1, 2, 3}}};
    const auto material = Continuum::MakeLinearElasticMaterial(100000.0, 0.3);
    Check(Continuum::AssembleLinearElasticStiffness(points, cells, *material).HasValue(), "continuum stiffness");
}

// 利用側が粒子と計算方法を所有し、SimulationWorldへ1回のStepとして組み込む例。
class ConsumerFluid final : public Raven::ph::FluidSimulationParticipant
{
public:
    ConsumerFluid()
    {
        m_Binding.Particles = &m_Particles;
        m_Binding.RigidBodySettings.ParticleRadius = 0.1f;
        Raven::ph::FluidParticle particle{};
        particle.Position = { 0.0f, 0.55f, 0.0f };
        particle.Velocity = { 0.0f, -2.0f, 0.0f };
        particle.Mass = 1.0f;
        m_Particles.push_back(particle);
    }

    void SimulateFluid(float fixedDeltaTime) override { m_Solver.Step(m_Particles, fixedDeltaTime); }
    Raven::ph::FluidCouplingBinding* GetFluidCouplingBinding() override { return &m_Binding; }
    void SynchronizeFluidOutput() override {}

private:
    Raven::ph::SPHSolver m_Solver{ Raven::ph::SPHSettings{} };
    std::vector<Raven::ph::FluidParticle> m_Particles;
    Raven::ph::FluidCouplingBinding m_Binding{};
};

void TestCoupledWorld()
{
    Raven::ph::SimulationWorld world;
    Raven::ph::RigidBodyDescription sphere{};
    sphere.Shape.Type = Raven::ColliderType::Sphere;
    sphere.Shape.Radius = 0.5f;
    sphere.UseGravity = false;
    const Raven::ph::RigidBodyId body = world.GetRigidBodyWorld().CreateBody(sphere);
    ConsumerFluid fluid;
    Check(world.RegisterFluid(fluid), "register consumer fluid");
    const auto advanced = world.Advance(1.0f / 64.0f, 1.0f / 64.0f, 4);
    Check(advanced.Result == Raven::ph::SimulationStepResult::Completed && advanced.CompletedSteps == 1, "coupled step");
    Raven::ph::RigidBodyState state{};
    Check(world.GetRigidBodyWorld().TryGetState(body, state) && state.LinearVelocity.y < 0.0f, "fluid pushes the body");
}

void TestLinearSolve()
{
    // 2セルの Neumann Poisson。x0=0 の基準値に対し source=(-2,2) の解は (0,2)。
    const auto geometry = Numerical::GridGeometry::Create({}, {1.0, 1.0, 1.0}, {2, 1, 1});
    Check(geometry.has_value(), "poisson geometry");
    const auto xLayout = Numerical::GridLayout::Create(*geometry, Numerical::GridPlacement::FaceCentered, Numerical::GridAxis::X);
    const auto yLayout = Numerical::GridLayout::Create(*geometry, Numerical::GridPlacement::FaceCentered, Numerical::GridAxis::Y);
    const auto zLayout = Numerical::GridLayout::Create(*geometry, Numerical::GridPlacement::FaceCentered, Numerical::GridAxis::Z);
    Check(xLayout.has_value() && yLayout.has_value() && zLayout.has_value(), "face layouts");
    const std::vector<double> xWeights(xLayout->GetSampleCount(), 1.0);
    const std::vector<double> yWeights(yLayout->GetSampleCount(), 1.0);
    const std::vector<double> zWeights(zLayout->GetSampleCount(), 1.0);
    const auto x = Numerical::ScalarGridView::Create(xWeights, *xLayout);
    const auto y = Numerical::ScalarGridView::Create(yWeights, *yLayout);
    const auto z = Numerical::ScalarGridView::Create(zWeights, *zLayout);
    Check(x.has_value() && y.has_value() && z.has_value(), "face views");
    const Numerical::VectorGridView coefficients{*x, *y, *z};
    const auto op = Numerical::PoissonOperator::Create(*geometry, coefficients, {}, 0.0);
    Check(op.has_value(), "poisson operator");
    const std::array<double, 2> source{-2.0, 2.0};
    const auto rhs = op->PrepareRhs(source);
    Check(rhs.has_value(), "poisson rhs");
    std::array<double, 2> solution{};
    Numerical::LinearWorkspace workspace;
    const auto result = Numerical::Solve(*op, Numerical::LinearMethod::ConjugateGradient, *rhs, solution, {}, workspace);
    Check(result.m_Status == Numerical::LinearStatus::Converged, "linear solve");
    Check(std::abs(solution[0]) < 1e-10 && std::abs(solution[1] - 2.0) < 1e-10, "linear solution");
}

void TestExecution()
{
    const std::array<double, 5> a{1, 2, 3, 4, 5};
    const std::array<double, 5> b{2, 3, 4, 5, 6};
    Numerical::DotWorkspace workspace;
    Check(Numerical::DotProduct(a, b, {}, workspace) == 70.0, "serial without jobs");
    Raven::JobSystem* pJobs = nullptr;
#if RAVEN_PHYSICS_ENABLE_JOBS
    Raven::JobSystem jobs(2);
    pJobs = &jobs;
#endif
    Check(Numerical::IsCpuExecutionModeAvailable(Numerical::CpuExecutionMode::Jobs) == (RAVEN_PHYSICS_ENABLE_JOBS != 0), "Jobs availability");
    Check(Numerical::IsCpuExecutionModeAvailable(Numerical::CpuExecutionMode::JobGraph) == (RAVEN_PHYSICS_ENABLE_JOBS != 0), "JobGraph availability");
    for (const auto mode : {Numerical::CpuExecutionMode::Serial, Numerical::CpuExecutionMode::Simd,
                            Numerical::CpuExecutionMode::Jobs, Numerical::CpuExecutionMode::JobGraph})
    {
        Check(Numerical::DotProduct(a, b, {mode, pJobs}, workspace) == 70.0, "dot mode");
    }
    Check(std::isnan(Numerical::DotProduct(a, std::span(b).first(2), {}, workspace)), "invalid dot length");
    Check(Numerical::DotProduct(a, b, {Numerical::CpuExecutionMode::Jobs, nullptr}, workspace) == 70.0, "null jobs fallback");
    const std::vector<double> large(65537, 2.0);
    const auto values = std::span(large).subspan(1);
    for (const auto mode : {Numerical::CpuExecutionMode::Serial, Numerical::CpuExecutionMode::Simd,
                            Numerical::CpuExecutionMode::Jobs, Numerical::CpuExecutionMode::JobGraph})
    {
        Check(Numerical::DotProduct(values, values, {mode, pJobs}, workspace) == 262144.0, "large dot");
        Check(Numerical::DotProduct({}, {}, {mode, pJobs}, workspace) == 0.0, "empty dot");
        const std::array<double, 3> nonFinite{1.0, std::numeric_limits<double>::infinity(), 2.0};
        Check(std::isinf(Numerical::DotProduct(nonFinite, nonFinite, {mode, pJobs}, workspace)), "infinite dot");
        const std::array<double, 2> nan{std::numeric_limits<double>::quiet_NaN(), 1.0};
        Check(std::isnan(Numerical::DotProduct(nan, nan, {mode, pJobs}, workspace)), "NaN dot");
    }
#if RAVEN_PHYSICS_ENABLE_JOBS
    for (const auto mode : {Numerical::CpuExecutionMode::Jobs, Numerical::CpuExecutionMode::JobGraph})
    {
        std::barrier gate(2);
        auto nested = [&]()
        {
            Numerical::DotWorkspace ownWorkspace;
            gate.arrive_and_wait();
            return Numerical::DotProduct(values, values, {mode, pJobs}, ownWorkspace);
        };
        auto first = jobs.Submit(nested);
        auto second = jobs.Submit(nested);
        Check(first.get() == 262144.0 && second.get() == 262144.0, "same-pool nested dot");
    }
    // ParallelForはヘッダーのテンプレートで、ライブラリ側のJobGroupをリンクする必要がある。
    std::vector<int> visits(1000, 0);
    jobs.ParallelFor(0, visits.size(), 64, [&visits](std::size_t index) { ++visits[index]; });
    Check(visits == std::vector<int>(1000, 1), "parallel for");
    Check(jobs.Stop(), "stop jobs");
    Check(Numerical::DotProduct(values, values, {Numerical::CpuExecutionMode::Jobs, pJobs}, workspace) == 262144.0, "stopped jobs fallback");
    Check(Numerical::DotProduct(values, values, {Numerical::CpuExecutionMode::JobGraph, pJobs}, workspace) == 262144.0, "stopped graph fallback");
#endif
}
} // namespace

int main()
{
    TestMassAndMaterial();
    TestGridAndView();
    TestSignedDistance();
    TestCollision();
    TestRigidBodyWorld();
    TestForceDomains();
    TestStateDomains();
    TestCoupledWorld();
    TestLinearSolve();
    TestExecution();
    std::puts("Physics standalone external consumer PASS");
    return EXIT_SUCCESS;
}
