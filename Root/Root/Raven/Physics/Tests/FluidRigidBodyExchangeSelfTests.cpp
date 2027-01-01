#include "Raven/Physics/Tests/FluidRigidBodyExchangeSelfTests.h"

#include "Raven/Physics/Coupling/SceneRigidBodyImpulse.h"
#include "Raven/Physics/Coupling/FluidRigidBodyCoupling.h"
#include "Raven/Physics/Coupling/FluidRigidBodyExchange.h"
#include "Raven/Physics/Coupling/FluidStaticColliderCoupling.h"
#include "Raven/Physics/Fluid/FluidConservation.h"
#include "Raven/Physics/PhysicsSimulationWorld.h"
#include "Raven/Physics/RigidBodyConservation.h"
#include "Raven/Scene/Scene.h"

#include <array>
#include <cmath>
#include <iostream>
#include <vector>

namespace Raven::ph::tests
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Vector = conservation::ConservationVector3;
using Stamp = conservation::ConservationObservationStamp;
using Ledger = conservation::ConservationLedger;
using Validity = conservation::ConservationValidity;
using Error = ExchangeReportError;

constexpr conservation::ConservationTolerance Tolerance{1e-6, 2e-5};
constexpr std::uint64_t FluidOwner = 101;
constexpr std::uint64_t SecondFluidOwner = 102;
constexpr std::uint64_t RigidOwner = 201;
constexpr std::uint64_t Producer = 301;
constexpr std::uint64_t Reservoir = 401;
constexpr float DeltaTime = 0.01f;
constexpr Vector Origin{1.0, 2.0, 3.0};

bool Near(double actual, double reference)
{
    return std::isfinite(actual)
        && std::abs(actual - reference) <= Tolerance.m_Absolute + Tolerance.m_Relative * std::abs(reference);
}

bool Near(Vector actual, Vector reference)
{
    return Near(actual.m_X, reference.m_X) && Near(actual.m_Y, reference.m_Y) && Near(actual.m_Z, reference.m_Z);
}

Vector Subtract(Vector a, Vector b)
{
    return {a.m_X - b.m_X, a.m_Y - b.m_Y, a.m_Z - b.m_Z};
}

conservation::LedgerInterval MakeInterval()
{
    Stamp before;
    before.m_Context.m_Scope = {1, 2, conservation::ConservationBoundary::Open};
    before.m_Context.m_FrameId = 3;
    before.m_Context.m_AngularMomentumOrigin = Origin;
    before.m_RunId = 4;
    before.m_Epoch = 5;
    auto after = before;
    after.m_Context.m_Tick = 1;
    after.m_Context.m_TimeSeconds = DeltaTime;
    after.m_StateGeneration = 1;
    after.m_Phase = conservation::ObservationPhase::After;
    return {before, after, 1, 1};
}

struct Recording
{
    Ledger m_Ledger{{256, 8, 4}};
    ExchangeReport m_Report;
};

// 1区間を開始し、記録を移して確定する。
Recording RecordInterval(const FluidRigidBodyExchangeLog& log, std::span<const FluidExchangeOwner> fluids,
    std::span<const RigidBodyExchangeOwner> rigids, std::uint64_t expectedStep = 1)
{
    Recording recording;
    std::vector<conservation::LedgerOwner> owners;
    for (const auto& fluid : fluids)
    {
        owners.push_back({fluid.m_OwnerId, fluid.m_OwnerGeneration});
    }
    for (const auto& rigid : rigids)
    {
        owners.push_back({rigid.m_OwnerId, GetExchangeOwnerGeneration(rigid.m_Body)});
    }
    const auto interval = MakeInterval();
    const std::array producers{
        conservation::ExpectedProducer{Producer, expectedStep, 1, Quantity::LinearMomentum, MomentumExchangeDefinition},
        conservation::ExpectedProducer{Producer, expectedStep, 1, Quantity::AngularMomentum, MomentumExchangeDefinition}};
    if (recording.m_Ledger.BeginInterval(interval, owners, producers) == conservation::LedgerError::None)
    {
        recording.m_Report = RecordFluidRigidBodyExchange(log, fluids, rigids,
            {recording.m_Ledger, interval, Producer, expectedStep, Reservoir});
        recording.m_Ledger.SealInterval({&recording.m_Report.m_Completion, 1});
    }
    return recording;
}

bool OwnerNear(const Ledger& ledger, std::uint64_t owner, Quantity quantity, Vector reference)
{
    const auto* pTotal = ledger.FindOwner(owner, quantity);
    return pTotal != nullptr && pTotal->m_Actual.m_Validity == Validity::Valid
        && Near(std::get<Vector>(pTotal->m_Actual.m_Value), reference);
}

Vector Read(const conservation::ConservationSnapshot& snapshot, Quantity quantity)
{
    return std::get<Vector>(snapshot.Find(quantity)->m_Value);
}

FluidParticle MakeParticle(math::Vec3 position, math::Vec3 velocity, float mass = 1.0f)
{
    FluidParticle particle;
    particle.Position = position;
    particle.Velocity = velocity;
    particle.Mass = mass;
    return particle;
}

Entity CreateBox(Scene& scene, math::Vec3 position = {})
{
    TransformComponent transform;
    transform.Position = position;
    RigidBodyComponent body;
    body.SetMass(1.0f);
    body.UseGravity = false;
    ColliderComponent collider;
    collider.Type = ColliderType::Box;
    collider.HalfExtents = {1, 1, 1};
    return scene.GetPhysicsWorld().CreateCenterOfMassBody(scene, transform, body, collider);
}

FluidRigidBodyCouplingSettings MakeSettings()
{
    FluidRigidBodyCouplingSettings settings;
    settings.ParticleRadius = 0.1f;
    return settings;
}

struct StateChange
{
    Vector m_FluidLinear;
    Vector m_FluidAngular;
    Vector m_RigidLinear;
    Vector m_RigidAngular;
};

// 交換記録とは別に、PSI03とPSI06Aの観測で前後の状態量を求める。
template <typename TAction>
StateChange ObserveChange(const Scene& scene, Entity body, const std::vector<FluidParticle>& particles, TAction action)
{
    conservation::ConservationCollector collector(64);
    const auto interval = MakeInterval();
    const auto fluidBefore = ObserveFluidParticles({1, 1, 1, particles, {}}, interval.m_Before, collector).m_Snapshot;
    const auto rigidBefore = ObserveRigidBody(scene, body, interval.m_Before, 1, collector).m_Snapshot;
    action();
    const auto fluidAfter = ObserveFluidParticles({1, 1, 1, particles, {}}, interval.m_After, collector).m_Snapshot;
    const auto rigidAfter = ObserveRigidBody(scene, body, interval.m_After, 1, collector).m_Snapshot;
    const auto change = [](const auto& after, const auto& before, Quantity quantity)
    {
        return Subtract(Read(after, quantity), Read(before, quantity));
    };
    return {change(fluidAfter, fluidBefore, Quantity::LinearMomentum),
        change(fluidAfter, fluidBefore, Quantity::AngularMomentum),
        change(rigidAfter, rigidBefore, Quantity::LinearMomentum),
        change(rigidAfter, rigidBefore, Quantity::AngularMomentum)};
}

bool MatchesState(const Ledger& ledger, const StateChange& change)
{
    return OwnerNear(ledger, FluidOwner, Quantity::LinearMomentum, change.m_FluidLinear)
        && OwnerNear(ledger, FluidOwner, Quantity::AngularMomentum, change.m_FluidAngular)
        && OwnerNear(ledger, RigidOwner, Quantity::LinearMomentum, change.m_RigidLinear)
        && OwnerNear(ledger, RigidOwner, Quantity::AngularMomentum, change.m_RigidAngular);
}

bool TestSinglePair()
{
    Scene scene;
    const auto body = CreateBox(scene);
    std::vector<FluidParticle> particles{MakeParticle({0.5f, 1.05f, 0}, {1, -1, 0})};
    FluidRigidBodyExchangeLog log(8);
    FluidRigidBodyCoupling coupling(MakeSettings());
    coupling.SetExchangeLog(&log);
    const auto change = ObserveChange(scene, body, particles, [&]()
    {
        log.BeginStep();
        coupling.ResolveScene(scene, scene.GetPhysicsWorld(), particles, DeltaTime);
        log.CompleteStep();
    });
    const FluidExchangeOwner fluid{particles, FluidOwner, 1};
    const RigidBodyExchangeOwner rigid{ToExchangeBodyId(body.GetHandle()), RigidOwner};
    const auto recording = RecordInterval(log, {&fluid, 1}, {&rigid, 1});

    // 位置補正(0,0.05,0)×(1,-1,0)による粒子の角運動量の変化。剛体は逆向きの角力積を受け、角速度が0.05×1.5になる。
    constexpr double correction = -0.05;
    constexpr double inverseInertia = 1.5;
    // 補正後の粒子は(0.5,1.1,0)で、そこが作用点になる。有効逆質量は 1 + 1 + 0.5²×1.5 = 2.375。
    // 剛体の作用点の法線速度は 0.5×0.075 なので、相対速度は -1.0375。
    constexpr double impulse = (1.0 - correction * inverseInertia * 0.5) / 2.375;
    const auto& ledger = recording.m_Ledger;
    const auto* pLinear = ledger.Find(Quantity::LinearMomentum);
    const auto* pAngular = ledger.Find(Quantity::AngularMomentum);
    if (recording.m_Report.m_Error != Error::None || pLinear == nullptr || pAngular == nullptr)
    {
        return false;
    }
    std::cout << "[FluidRigidBodyExchange] normal linear_mismatch=" << pLinear->m_InternalMismatch
        << " angular_mismatch=" << pAngular->m_InternalMismatch << '\n';
    return recording.m_Report.m_Records == 2 && MatchesState(ledger, change)
        && OwnerNear(ledger, FluidOwner, Quantity::LinearMomentum, {0, impulse, 0})
        && OwnerNear(ledger, RigidOwner, Quantity::LinearMomentum, {0, -impulse, 0})
        && OwnerNear(ledger, FluidOwner, Quantity::AngularMomentum,
            {3.0 * impulse, 0, (0.5 - 1.0) * impulse + correction})
        && OwnerNear(ledger, RigidOwner, Quantity::AngularMomentum,
            {-3.0 * impulse, 0, -(0.5 - 1.0) * impulse - correction})
        && Near(pLinear->m_InternalMismatch, 0.0) && Near(pAngular->m_InternalMismatch, 0.0);
}

bool TestAllForces()
{
    // 法線・圧力・浮力・抗力を同時に使っても、運動量と角運動量が両側で一致する。
    Scene scene;
    const auto body = CreateBox(scene);
    std::vector<FluidParticle> particles{MakeParticle({0.5f, 1.05f, 0}, {1, -1, 0.5f}, 2.0f)};
    particles[0].Pressure = 1000.0f;
    auto settings = MakeSettings();
    settings.DragCoefficient = 0.5f;
    settings.PressureReactionCoefficient = 1.0f;
    settings.BuoyancyCoefficient = 1.0f;
    FluidRigidBodyExchangeLog log(8);
    FluidRigidBodyCoupling coupling(settings);
    coupling.SetExchangeLog(&log);
    const auto change = ObserveChange(scene, body, particles, [&]()
    {
        log.BeginStep();
        coupling.ResolveScene(scene, scene.GetPhysicsWorld(), particles, DeltaTime);
        log.CompleteStep();
    });
    const FluidExchangeOwner fluid{particles, FluidOwner, 1};
    const RigidBodyExchangeOwner rigid{ToExchangeBodyId(body.GetHandle()), RigidOwner};
    const auto recording = RecordInterval(log, {&fluid, 1}, {&rigid, 1});
    const auto* pLinear = recording.m_Ledger.Find(Quantity::LinearMomentum);
    const auto* pAngular = recording.m_Ledger.Find(Quantity::AngularMomentum);
    if (recording.m_Report.m_Error != Error::None || pLinear == nullptr || pAngular == nullptr)
    {
        return false;
    }
    std::cout << "[FluidRigidBodyExchange] all linear_mismatch=" << pLinear->m_InternalMismatch
        << " angular_mismatch=" << pAngular->m_InternalMismatch << '\n';
    constexpr std::array kinds{FluidExchangeKind::PositionCorrection, FluidExchangeKind::Normal,
        FluidExchangeKind::Pressure, FluidExchangeKind::Buoyancy, FluidExchangeKind::Drag};
    const auto samples = log.GetSamples();
    bool hasAllKinds = samples.size() == kinds.size();
    for (std::size_t i = 0; hasAllKinds && i < kinds.size(); ++i)
    {
        hasAllKinds = samples[i].m_Kind == kinds[i];
    }
    return hasAllKinds && MatchesState(recording.m_Ledger, change)
        && pLinear->m_InternalMismatch <= Tolerance.m_Absolute + Tolerance.m_Relative * pLinear->m_InternalGross
        && pAngular->m_InternalMismatch <= Tolerance.m_Absolute + Tolerance.m_Relative * pAngular->m_InternalGross;
}

bool TestStaticBoundary()
{
    Scene scene;
    auto wall = scene.CreateEntity("Wall");
    ColliderComponent collider;
    collider.Type = ColliderType::Box;
    collider.HalfExtents = {1, 1, 1};
    wall.AddComponent<ColliderComponent>(collider);
    std::vector<FluidParticle> particles{MakeParticle({0.5f, 1.05f, 0}, {0, -3, 0}, 2.0f)};
    FluidRigidBodyExchangeLog log(4);
    FluidStaticColliderCouplingSettings settings;
    settings.ParticleRadius = 0.1f;
    FluidStaticColliderCoupling coupling(settings);
    coupling.SetExchangeLog(&log);
    log.BeginStep();
    coupling.ResolveScene(scene, particles);
    log.CompleteStep();
    const FluidExchangeOwner fluid{particles, FluidOwner, 1};
    const RigidBodyExchangeOwner rigid{ToExchangeBodyId(wall.GetHandle()), RigidOwner};
    const auto recording = RecordInterval(log, {&fluid, 1}, {&rigid, 1});
    const auto* pLinear = recording.m_Ledger.Find(Quantity::LinearMomentum);
    return recording.m_Report.m_Error == Error::None && recording.m_Report.m_Records == 1 && pLinear != nullptr
        && pLinear->m_InternalGross == 0.0 && pLinear->m_ExternalNet.m_Validity == Validity::Valid
        && Near(std::get<Vector>(pLinear->m_ExternalNet.m_Value), {0, 6, 0})
        && OwnerNear(recording.m_Ledger, FluidOwner, Quantity::LinearMomentum, {0, 6, 0});
}

bool TestRejectedBody()
{
    // 適用時に破棄済みの剛体は力積を受け取らないが、粒子の速度は既に変わっている。
    Scene scene;
    const auto body = CreateBox(scene);
    const auto handle = body.GetHandle();
    const auto transform = body.GetComponent<TransformComponent>();
    auto rigidBody = body.GetComponent<RigidBodyComponent>();
    const auto collider = body.GetComponent<ColliderComponent>();
    scene.DestroyEntity(body);
    std::vector<FluidParticle> particles{MakeParticle({0.5f, 1.05f, 0}, {0, -1, 0})};
    FluidRigidBodyExchangeLog log(8);
    FluidRigidBodyCoupling coupling(MakeSettings());
    coupling.SetExchangeLog(&log);
    log.BeginStep();
    coupling.ResolveParticleAgainstRigidBody(scene, scene.GetPhysicsWorld(), Entity(handle, &scene), particles[0],
        transform, rigidBody, collider, DeltaTime);
    log.CompleteStep();
    const FluidExchangeOwner fluid{particles, FluidOwner, 1};
    const RigidBodyExchangeOwner rigid{ToExchangeBodyId(handle), RigidOwner};
    const auto recording = RecordInterval(log, {&fluid, 1}, {&rigid, 1});
    const auto* pLinear = recording.m_Ledger.Find(Quantity::LinearMomentum);
    return recording.m_Report.m_Error == Error::None && pLinear != nullptr
        && Near(pLinear->m_InternalMismatch, 1.0 / 2.375)
        && OwnerNear(recording.m_Ledger, RigidOwner, Quantity::LinearMomentum, {});
}

struct WorldRun
{
    std::vector<FluidParticle> m_First;
    std::vector<FluidParticle> m_Second;
    RigidBodyVelocitySample m_Body;
};

bool IsSame(const std::vector<FluidParticle>& a, const std::vector<FluidParticle>& b)
{
    bool isSame = a.size() == b.size();
    for (std::size_t i = 0; isSame && i < a.size(); ++i)
    {
        isSame = a[i].Position == b[i].Position && a[i].Velocity == b[i].Velocity;
    }
    return isSame;
}

bool TestBindingsAndGenerations()
{
    const auto run = [](Scene& scene, Entity body, WorldRun& state, FluidRigidBodyExchangeLog* pLog)
    {
        FluidCouplingBinding first;
        first.Particles = &state.m_First;
        first.RigidBodySettings = MakeSettings();
        FluidCouplingBinding second = first;
        second.Particles = &state.m_Second;
        second.RigidBodySettings.DragCoefficient = 0.3f;
        FluidWorld world;
        const bool isRegistered = world.RegisterCouplingBinding(first) && world.RegisterCouplingBinding(second);
        world.SetExchangeLog(pLog);
        world.StepSimulation(scene, scene.GetPhysicsWorld(), DeltaTime);
        const auto& rigidBody = body.GetComponent<RigidBodyComponent>();
        state.m_Body = {rigidBody.LinearVelocity, rigidBody.AngularVelocity};
        return isRegistered;
    };
    const WorldRun initial{{MakeParticle({0.5f, 1.05f, 0}, {1, -1, 0})}, {MakeParticle({-1.05f, 0.25f, 0}, {2, 1, 0})}, {}};
    Scene plainScene;
    Scene loggedScene;
    const auto plainBody = CreateBox(plainScene);
    const auto loggedBody = CreateBox(loggedScene);
    auto plain = initial;
    auto logged = initial;
    FluidRigidBodyExchangeLog log(16);
    if (run(plainScene, plainBody, plain, nullptr) == false || run(loggedScene, loggedBody, logged, &log) == false)
    {
        return false;
    }
    const bool isUnchanged = IsSame(plain.m_First, logged.m_First) && IsSame(plain.m_Second, logged.m_Second)
        && plain.m_Body.m_Linear == logged.m_Body.m_Linear && plain.m_Body.m_Angular == logged.m_Body.m_Angular;

    const std::array fluids{FluidExchangeOwner{logged.m_First, FluidOwner, 1},
        FluidExchangeOwner{logged.m_Second, SecondFluidOwner, 1}};
    const RigidBodyExchangeOwner rigid{ToExchangeBodyId(loggedBody.GetHandle()), RigidOwner};
    const auto recording = RecordInterval(log, fluids, {&rigid, 1});
    const auto change = [](const FluidParticle& after, const FluidParticle& before)
    {
        return Vector{static_cast<double>(after.Velocity.x) - before.Velocity.x,
            static_cast<double>(after.Velocity.y) - before.Velocity.y, 0};
    };
    const bool isSeparated = recording.m_Report.m_Error == Error::None
        && OwnerNear(recording.m_Ledger, FluidOwner, Quantity::LinearMomentum, change(logged.m_First[0], initial.m_First[0]))
        && OwnerNear(recording.m_Ledger, SecondFluidOwner, Quantity::LinearMomentum,
            change(logged.m_Second[0], initial.m_Second[0]));
    // 片方の粒子群を選択しなければ、その交換は系の外側とのやり取りになる。
    const auto partial = RecordInterval(log, std::span(fluids).first(1), {&rigid, 1});
    const auto* pPartial = partial.m_Ledger.Find(Quantity::LinearMomentum);
    const bool isExternal = pPartial != nullptr && pPartial->m_ExternalGross > 0.0;

    const auto isRejected = [&](const Recording& result, Error error)
    {
        const auto* pQuantity = result.m_Ledger.Find(Quantity::LinearMomentum);
        return result.m_Report.m_Error == error && pQuantity != nullptr
            && pQuantity->m_Coverage != conservation::Coverage::Complete;
    };
    auto staleHandle = loggedBody.GetHandle();
    ++staleHandle.m_Generation;
    const RigidBodyExchangeOwner stale{ToExchangeBodyId(staleHandle), RigidOwner};
    FluidRigidBodyExchangeLog small(1);
    Scene smallScene;
    auto smallState = initial;
    const auto smallBody = CreateBox(smallScene);
    run(smallScene, smallBody, smallState, &small);
    const FluidExchangeOwner smallFluid{smallState.m_First, FluidOwner, 1};
    FluidRigidBodyExchangeLog open(1);
    open.BeginStep();
    return isUnchanged && isSeparated && isExternal && isRejected(RecordInterval(log, fluids, {&rigid, 1}, 2), Error::StaleStep)
        && isRejected(RecordInterval(log, fluids, {&stale, 1}), Error::StaleOwner)
        && isRejected(RecordInterval(small, {&smallFluid, 1}, {}), Error::CapacityExceeded)
        && isRejected(RecordInterval(open, fluids, {&rigid, 1}), Error::IncompleteStep);
}
}

bool RunFluidRigidBodyExchangeSelfTests()
{
    bool hasPassed = true;
    const auto check = [&](bool condition, const char* name)
    {
        if (condition == false)
        {
            std::cerr << "Fluid-rigid exchange self-test failed: " << name << '\n';
            hasPassed = false;
        }
    };
    check(TestSinglePair(), "X-FL01 single pair");
    check(TestAllForces(), "X-FL01 all forces");
    check(TestStaticBoundary(), "X-FL02 static boundary");
    check(TestRejectedBody(), "X-FL03 rejected body");
    check(TestBindingsAndGenerations(), "X-FL04 bindings and generations");
    if (hasPassed)
    {
        std::cout << "Fluid-rigid exchange self-tests passed (X-FL01 through X-FL04).\n";
    }
    return hasPassed;
}
}
