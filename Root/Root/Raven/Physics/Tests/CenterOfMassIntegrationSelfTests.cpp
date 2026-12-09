#include "Raven/Physics/Tests/CenterOfMassIntegrationSelfTests.h"

#include "Raven/Physics/Astro/CelestialBody.h"
#include "Raven/Physics/Coupling/FluidRigidBodyCoupling.h"
#include "Raven/Physics/Electromagnetism/ElectricCharge.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Physics/SoftBody/SoftBodySolver.h"
#include "Raven/Scene/Scene.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <numbers>

namespace Raven::ph::tests
{
namespace
{
constexpr float StepSeconds = 1.0f / 60.0f;

class SolverParticipant final : public SoftBodySimulationParticipant
{
public:
    explicit SolverParticipant(SoftBodySolver& solver) : m_Solver(solver) {}
    void SimulateSoftBody(float dt) override { m_Solver.Step(dt); }
    void SynchronizeSoftBodyOutput() override {}

private:
    SoftBodySolver& m_Solver;
};

bool Near(float actual, float expected)
{
    return std::isfinite(actual) && std::abs(actual - expected) <= 1e-5f + 1e-5f * std::abs(expected);
}

bool Near(const math::Vec3& actual, const math::Vec3& expected)
{
    return Near(actual.x, expected.x) && Near(actual.y, expected.y) && Near(actual.z, expected.z);
}

Entity CreateBody(Scene& scene, ColliderType type, math::Vec3 origin, math::Vec3 offset, float angle = 0.0f)
{
    TransformComponent transform{};
    transform.Position = origin;
    transform.Rotation.z = angle;
    RigidBodyComponent body{};
    body.SetMass(2.0f);
    body.UseGravity = false;
    body.AllowSleep = false;
    body.LinearDamping = 0.0f;
    body.AngularDamping = 0.0f;
    ColliderComponent collider{};
    collider.Type = type;
    collider.Offset = offset;
    collider.Radius = 1.0f;
    collider.HalfExtents = { 1.0f, 1.0f, 1.0f };
    return scene.GetPhysicsWorld().CreateCenterOfMassBody(scene, transform, body, collider);
}

math::Vec3 Center(Entity entity)
{
    return GetWorldCenterOfMass(&entity.GetComponent<RigidBodyComponent>(),
        entity.GetComponent<TransformComponent>(), &entity.GetComponent<ColliderComponent>());
}

bool Activate(Scene& scene, Entity entity)
{
    return scene.GetPhysicsWorld().SetCenterOfMassMode(scene, entity, CenterOfMassMode::ShapeCenter)
        == CenterOfMassChangeResult::Applied;
}
}

bool RunCenterOfMassIntegrationSelfTests()
{
    bool passed = true;
    const auto check = [&passed](bool result, const char* pName)
    {
        if (result == false)
        {
            std::cerr << "Center of Mass Integration failed: " << pName << '\n';
            passed = false;
        }
    };

    Scene scene;
    auto& world = scene.GetPhysicsWorld();
    constexpr float QuarterTurn = std::numbers::pi_v<float> / 2.0f;
    Entity box = CreateBody(scene, ColliderType::Box, { 2, 3, 0 }, { 1, 0, 0 }, QuarterTurn);
    Entity sphere = CreateBody(scene, ColliderType::Sphere, { 2, 3, 0 }, { 1, 0, 0 }, QuarterTurn);
    Entity capsule = CreateBody(scene, ColliderType::Capsule, { 12, 3, 0 }, { 1, 0, 0 }, QuarterTurn);
    if (!box || !sphere || !capsule)
    {
        check(false, "managed creation");
        return false;
    }
    check(Near(Center(box), { 2, 3, 0 }) && Near(Center(sphere), { 2, 3, 0 }) && Near(Center(capsule), { 12, 3, 0 }),
        "MP03-T01 Legacy centers");
    check(Activate(scene, box) && Activate(scene, sphere) && Activate(scene, capsule), "MP03-T02 activation");
    box.GetComponent<TransformComponent>().Scale = { 2, 3, 4 };
    check(Near(Center(box), { 2, 4, 0 }) && Near(Center(sphere), { 3, 3, 0 })
        && Near(Center(capsule), { 12, 4, 0 }), "MP03-T02 rotated offsets and Scale");

    auto& rigid = box.GetComponent<RigidBodyComponent>();
    rigid.LinearVelocity = { 1, 2, 0 };
    rigid.AngularVelocity = { 0, 0, 3 };
    check(Near(GetVelocityAtPoint(&rigid, Center(box), Center(box) + math::Vec3{ 2, 0, 0 }), { 1, 8, 0 }),
        "MP03-T03 point velocity");
    rigid.LinearVelocity = {};
    rigid.AngularVelocity = {};
    world.AddImpulseAtPoint(scene, box, { 0, 4, 0 }, Center(box));
    check(Near(rigid.LinearVelocity, { 0, 2, 0 }) && Near(rigid.AngularVelocity, {}), "MP03-T04 centered impulse");
    world.AddImpulseAtPoint(scene, box, { 0, 4, 0 }, Center(box) + math::Vec3{ 1, 0, 0 });
    check(Near(rigid.LinearVelocity, { 0, 4, 0 }) && Near(rigid.AngularVelocity.z * (4.0f / 3.0f), 4.0f),
        "MP03-T04 eccentric angular impulse");

    Scene orbit;
    Entity spinningBox = CreateBody(orbit, ColliderType::Box, {}, { 1, 0, 0 });
    Entity spinningCapsule = CreateBody(orbit, ColliderType::Capsule, { 10, 0, 0 }, { 1, 0, 0 });
    Entity spinningSphere = CreateBody(orbit, ColliderType::Sphere, { 20, 0, 0 }, { 1, 0, 0 });
    for (Entity entity : { spinningBox, spinningCapsule, spinningSphere })
    {
        if (Activate(orbit, entity) == false)
        {
            check(false, "MP03-T05 activation");
            return false;
        }
        entity.GetComponent<RigidBodyComponent>().AngularVelocity = { 0, 0, 2 };
    }
    const auto boxStart = Center(spinningBox);
    const auto capsuleStart = Center(spinningCapsule);
    const auto sphereStart = Center(spinningSphere);
    spinningCapsule.GetComponent<RigidBodyComponent>().LinearVelocity = { 0, 2, 0 };
    for (int i = 0; i < 30; ++i)
    {
        orbit.GetPhysicsWorld().Step(orbit, StepSeconds);
    }
    check(Near(Center(spinningBox), boxStart) && Near(Center(spinningCapsule), capsuleStart + math::Vec3{ 0, 1, 0 })
        && Near(Center(spinningSphere), sphereStart)
        && Near(spinningSphere.GetComponent<TransformComponent>().Position, { 20, 0, 0 }), "MP03-T05 integration");

    Scene contactScene;
    Entity a = CreateBody(contactScene, ColliderType::Sphere, { -1, 0, 0 }, { 1, 0, 0 });
    Entity b = CreateBody(contactScene, ColliderType::Box, { 2, 0, 0 }, {});
    if (Activate(contactScene, a) == false || !b)
    {
        return false;
    }
    auto& aBody = a.GetComponent<RigidBodyComponent>();
    auto& bBody = b.GetComponent<RigidBodyComponent>();
    aBody.LinearVelocity = { 2, 0, 0 };
    bBody.LinearVelocity = { -1, 0, 0 };
    aBody.Orientation = PhysicsOrientationFromEuler({ 0, 0, QuarterTurn });
    aBody.OrientationInitialized = true;
    ContactManifold contact{};
    contact.A = a;
    contact.B = b;
    contact.Normal = { 1, 0, 0 };
    contact.StaticFriction = 0.5f;
    contact.DynamicFriction = 0.4f;
    contact.PointCount = 1;
    contact.Points[0].Position = { 1, 0.25f, 0 };
    contact.Points[0].Penetration = 0.15f;
    const auto momentum = [&]()
    {
        return (aBody.LinearVelocity + bBody.LinearVelocity) * 2.0f;
    };
    const auto angularMomentum = [&]()
    {
        return math::Vec3::Cross(Center(a), aBody.LinearVelocity * 2.0f)
            + math::Vec3::Cross(Center(b), bBody.LinearVelocity * 2.0f)
            + aBody.AngularVelocity * 0.8f + bBody.AngularVelocity * (4.0f / 3.0f);
    };
    const auto beforeP = momentum();
    const auto beforeL = angularMomentum();
    std::vector<ContactManifold> contacts{ contact };
    ContactSolverSettings settings{};
    // Solverは位置反復を最低1回実行するため、固定姿勢の収支比較は補正係数をゼロにする。
    settings.PositionCorrectionPercent = 0.0f;
    SolveContactManifolds(contactScene, contacts, StepSeconds, settings);
    check(contacts[0].Points[0].AccumulatedNormalImpulse > 0.0f
        && Near(momentum(), beforeP) && Near(angularMomentum(), beforeL), "MP03-T06 mixed contact momentum");
    settings.PositionIterations = 3;
    settings.PositionCorrectionPercent = ContactSolverSettings{}.PositionCorrectionPercent;
    const auto initialCenter = Center(a);
    SolveContactManifolds(contactScene, contacts, StepSeconds, settings);
    check(contacts[0].Points[0].PositionAnchorsInitialized
        && Near(contacts[0].Points[0].LocalAnchorA, { 1, 0.25f, 0 })
        && Near(Center(a), a.GetComponent<TransformComponent>().Position + math::Vec3{ 1, 0, 0 })
        && Center(a).x < initialCenter.x, "MP03-T07 positional correction and fixed sphere anchor");

    Scene fluidScene;
    Entity fluidBox = CreateBody(fluidScene, ColliderType::Box, { -2, 0, 0 }, { 2, 0, 0 });
    if (Activate(fluidScene, fluidBox) == false)
    {
        return false;
    }
    std::vector<FluidParticle> particles(1);
    particles[0].Position = { 0.5f, 1.05f, 0 };
    particles[0].Velocity = { 0, -1, 0 };
    particles[0].Mass = 1;
    FluidRigidBodyCouplingSettings fluidSettings{};
    fluidSettings.ParticleRadius = 0.1f;
    FluidRigidBodyCoupling coupling(fluidSettings);
    coupling.ResolveScene(fluidScene, fluidScene.GetPhysicsWorld(), particles);
    const auto& fluidRigid = fluidBox.GetComponent<RigidBodyComponent>();
    const float impulse = 1.0f / (1.5f + 0.1875f);
    check(Near(particles[0].Velocity.y, -1.0f + impulse)
        && Near(fluidRigid.LinearVelocity.y, -impulse * 0.5f)
        && Near(fluidRigid.AngularVelocity.z, -0.375f * impulse), "MP03-T08 Fluid effective mass");

    Scene softScene;
    Entity source = CreateBody(softScene, ColliderType::Sphere, { -2, 0, 0 }, { 2, 0, 0 });
    Entity softEntity = softScene.CreateEntity("Soft reaction");
    if (Activate(softScene, source) == false)
    {
        return false;
    }
    SoftBodySolver softSolver;
    softSolver.SetGravity({});
    softSolver.AddParticle({ 0, 0.5f, 0 }, 1.0f);
    const auto colliderIndex = softSolver.AddSphereCollider({}, 1.0f);
    SolverParticipant participant(softSolver);
    auto& simulation = softScene.GetPhysicsSimulationWorld();
    RigidSoftSphereColliderBinding binding{};
    binding.SourceRigidEntity = source.GetHandle();
    binding.TargetSoftBodyEntity = softEntity.GetHandle();
    binding.TargetSolver = &softSolver;
    binding.TargetColliderIndex = colliderIndex;
    binding.ReactionEnabled = true;
    if (simulation.GetSoftBodyWorld().RegisterSolver(softSolver) == false
        || simulation.GetSoftBodyWorld().RegisterSimulationParticipant(participant) == false
        || simulation.RegisterRigidSoftSphereColliderBinding(binding) == false)
    {
        return false;
    }
    simulation.StepSimulation(softScene, StepSeconds);
    const auto& softRigid = source.GetComponent<RigidBodyComponent>();
    check(softRigid.LinearVelocity.y < 0.0f && Near(softRigid.AngularVelocity, {}), "MP03-T08 SoftBody radial reaction");
    source.GetComponent<ColliderComponent>().Radius = 2.0f;
    simulation.StepSimulation(softScene, StepSeconds);
    check(softRigid.IsCenterOfMassBlocked() && softSolver.GetSphereColliders()[colliderIndex].m_IsEnabled == false
        && softSolver.GetSphereColliders()[colliderIndex].ContactCount == 0u, "MP03-T08 blocked SoftBody collider");

    source.GetComponent<ColliderComponent>().Radius = 1.0f;
    simulation.StepSimulation(softScene, StepSeconds);
    check(softSolver.GetSphereColliders()[colliderIndex].m_IsEnabled, "MP03-T08 restored SoftBody collider");
    softScene.DestroyEntity(source);
    simulation.StepSimulation(softScene, StepSeconds);
    check(softSolver.GetSphereColliders()[colliderIndex].m_IsEnabled == false
        && softSolver.GetSphereColliders()[colliderIndex].ContactCount == 0u, "MP03-T08 expired SoftBody binding");
    simulation.UnregisterRigidSoftSphereColliderBinding(softSolver, colliderIndex);
    simulation.GetSoftBodyWorld().UnregisterSimulationParticipant(participant);
    simulation.GetSoftBodyWorld().UnregisterSolver(softSolver);

    // Domainの登録がShapeCenterの後から行われても、力の加算前にsource/receiver両方から除外する。
    sphere.AddComponent<CelestialBodyComponent>();
    sphere.AddComponent<ElectricChargeComponent>().ChargeCoulombs = 1.0;
    auto& domains = scene.GetPhysicsSimulationWorld();
    domains.GetAstroWorld().AccumulateGravityForces(scene, StepSeconds);
    domains.GetElectromagneticSystem().ApplyCoulombForces(scene);
    check(domains.GetAstroWorld().GetStatistics().ActiveBodyCount == 0u
        && domains.GetElectromagneticSystem().GetStatistics().ActiveChargedBodyCount == 0u,
        "MP03-T09 direct control exclusion");

    using Result = CenterOfMassChangeResult;
    Entity unmanaged = scene.CreateEntity("Unmanaged");
    unmanaged.AddComponent<RigidBodyComponent>(rigid);
    check(world.SetCenterOfMassMode(scene, unmanaged, CenterOfMassMode::ShapeCenter) == Result::NotManaged
        && unmanaged.GetComponent<RigidBodyComponent>().GetCenterOfMassMode() == CenterOfMassMode::LegacyOrigin,
        "MP03-T09/T10 unmanaged and copy");
    auto& restoredRigid = box.GetComponent<RigidBodyComponent>();
    world.Teleport(scene, box, { 5, 6, 0 });
    check(Near(box.GetComponent<TransformComponent>().Position, { 5, 6, 0 })
        && Near(restoredRigid.LinearVelocity, { 0, 4, 0 }), "MP03-T09 Teleport origin and velocity");
    restoredRigid.Force.x = 1;
    check(world.SetCenterOfMassMode(scene, box, CenterOfMassMode::LegacyOrigin) == Result::PendingForces, "MP03-T09 pending force");
    restoredRigid.Force = {};
    const auto previousPointVelocity = GetVelocityAtPoint(&restoredRigid, Center(box), { 4, 5, 0 });
    check(world.SetCenterOfMassMode(scene, box, CenterOfMassMode::LegacyOrigin) == Result::Applied
        && Near(GetVelocityAtPoint(&restoredRigid, box.GetComponent<TransformComponent>().Position, { 4, 5, 0 }),
            previousPointVelocity), "MP03-T09 Box velocity conversion");
    check(scene.SetEntityParent(box.GetHandle(), unmanaged.GetHandle())
        && world.SetCenterOfMassMode(scene, box, CenterOfMassMode::ShapeCenter) == Result::InvalidConfiguration,
        "MP03-T09 parent restriction");

    Scene cacheScene;
    auto& cacheWorld = cacheScene.GetPhysicsWorld();
    Entity ground = cacheScene.CreateEntity("Cache floor");
    ground.AddComponent<ColliderComponent>().Type = ColliderType::Plane;
    Entity cacheBox = CreateBody(cacheScene, ColliderType::Box, { 0, 0.5f, 0 }, { 0.25f, 0, 0 });
    cacheWorld.Step(cacheScene, StepSeconds);
    check(!cacheWorld.GetContactManifolds().empty() && Activate(cacheScene, cacheBox)
        && cacheWorld.GetContactManifolds().empty() && !cacheBox.GetComponent<RigidBodyComponent>().IsSleeping,
        "MP03-T09 mode switch invalidates contacts");
    auto& cacheBody = cacheBox.GetComponent<RigidBodyComponent>();
    const RigidBodyComponent replacement{};
    cacheBody = replacement;
    cacheWorld.Step(cacheScene, StepSeconds);
    check(cacheBody.GetCenterOfMassMode() == CenterOfMassMode::ShapeCenter && cacheBody.IsCenterOfMassBlocked()
        && cacheWorld.GetContactManifolds().empty(), "MP03-T09 active component replacement is quarantined");

    if (passed)
    {
        std::cout << "Center of Mass Integration self-tests passed.\n";
    }
    return passed;
}

bool RunCenterOfMassIntegrationBenchmark(bool hasOffset)
{
    using Clock = std::chrono::steady_clock;
    Scene scene;
    auto& world = scene.GetPhysicsWorld();
    ContactSolverSettings settings{};
    settings.EnableWarmStart = true;
    settings.VelocityIterations = 8;
    world.SetSolverSettings(settings);
    Entity floor = scene.CreateEntity("Floor");
    floor.GetComponent<TransformComponent>().Position = { 0, -0.5f, 0 };
    floor.AddComponent<RigidBodyComponent>().SetBodyType(BodyType::Static);
    auto& foot = floor.AddComponent<ColliderComponent>();
    foot.Type = ColliderType::Box;
    foot.HalfExtents = { 24, 0.5f, 5 };
    foot.Restitution = 0;
    foot.StaticFriction = 0.7f;
    foot.DynamicFriction = 0.5f;

    Entity top;
    for (int stack = 0; stack < 4; ++stack)
    {
        for (int row = 0; row < 4; ++row)
        {
            TransformComponent transform{};
            transform.Position = { static_cast<float>(stack) * 3.0f, 0.5f + static_cast<float>(row) * 1.002f, 0 };
            RigidBodyComponent body{};
            body.AllowSleep = false;
            ColliderComponent collider{};
            collider.Type = ColliderType::Box;
            collider.Restitution = 0;
            collider.StaticFriction = 0.7f;
            collider.DynamicFriction = 0.5f;
            if (hasOffset)
            {
                collider.Offset.x = 0.125f;
                transform.Position.x -= collider.Offset.x;
            }
            top = world.CreateCenterOfMassBody(scene, transform, body, collider);
            if (Activate(scene, top) == false)
            {
                return false;
            }
        }
    }
    for (int i = 0; i < 120; ++i)
    {
        world.Step(scene, StepSeconds);
    }
    const auto start = Clock::now();
    for (int i = 0; i < 1200; ++i)
    {
        world.Step(scene, StepSeconds);
    }
    const double timing = std::chrono::duration<double, std::milli>(Clock::now() - start).count() / 1200.0;
    const auto contacts = world.GetContactManifolds().size();
    std::cout << "shape_center_ms_per_step=" << timing << " top_height="
        << top.GetComponent<TransformComponent>().Position.y << " contacts=" << contacts << '\n';
    return contacts > 0u && top.GetComponent<TransformComponent>().Position.y > 3.0f;
}
}
