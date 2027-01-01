// 連成と固定StepのCPU公開ヘッダーだけをincludeする。Scene、RHI、PhysicsWorldは使わない。
#include "Raven/Physics/Fluid/FluidConservation.h"
#include "Raven/Physics/Fluid/FluidCouplingBinding.h"
#include "Raven/Physics/Fluid/FluidSimulationParticipant.h"
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Physics/RigidBody/RigidBodyObservation.h"
#include "Raven/Physics/Standalone/SimulationWorld.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <stdexcept>
#include <vector>

namespace Conservation = Raven::ph::conservation;
namespace Physics = Raven::ph;
using BodyType = Raven::BodyType;
using ColliderType = Raven::ColliderType;
using ConservationVector = Conservation::ConservationVector3;
using FluidParticle = Physics::FluidParticle;
using MathVec3 = Raven::math::Vec3;
using Quantity = Conservation::ConservedQuantity;
using RigidBodyId = Physics::RigidBodyId;
using SimulationWorld = Physics::SimulationWorld;
using StepResult = Physics::SimulationStepResult;
using ThermalBody = Physics::ThermalBody;

namespace
{
constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
constexpr float Infinity = std::numeric_limits<float>::infinity();
constexpr float TimeStep = 1.0f / 64.0f;

// NDEBUG でもチェックを無効にしない。
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

bool IsNear(double value, double reference, double tolerance)
{
    return std::isfinite(value) && std::abs(value - reference) <= tolerance;
}

bool IsSame(const MathVec3& a, const MathVec3& b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

// 粒子を所有し、Stepの計算を差し替えられる流体。既定では粒子を動かさない。
class TestFluid final : public Physics::FluidSimulationParticipant
{
public:
    TestFluid()
    {
        Binding.Particles = &Particles;
        Binding.StaticColliderSettings.ParticleRadius = 0.1f;
        Binding.RigidBodySettings.ParticleRadius = 0.1f;
    }

    void SimulateFluid(float fixedDeltaTime) override
    {
        ++StepCount;
        if (OnStep)
        {
            OnStep(fixedDeltaTime);
        }
    }
    Physics::FluidCouplingBinding* GetFluidCouplingBinding() override { return &Binding; }
    void SynchronizeFluidOutput() override { ++OutputCount; }

    FluidParticle& Add(const MathVec3& position, const MathVec3& velocity, float mass = 1.0f)
    {
        FluidParticle particle{};
        particle.Position = position;
        particle.Velocity = velocity;
        particle.Mass = mass;
        return Particles.emplace_back(particle);
    }

    std::vector<FluidParticle> Particles;
    Physics::FluidCouplingBinding Binding{};
    std::function<void(float)> OnStep;
    int StepCount = 0;
    int OutputCount = 0;
};

// 減衰と重力のない剛体。外力のない運動量の比較に使う。
Physics::RigidBodyDescription MakeBody(ColliderType type, BodyType bodyType = BodyType::Dynamic)
{
    Physics::RigidBodyDescription description{};
    description.Shape.Type = type;
    description.Shape.Radius = 0.5f;
    description.Shape.HalfExtents = { 0.5f, 0.5f, 0.5f };
    description.Type = bodyType;
    description.Mass = 2.0f;
    description.LinearDamping = 0.0f;
    description.AngularDamping = 0.0f;
    description.UseGravity = false;
    return description;
}

Physics::RigidBodyState GetState(const Physics::RigidBodyWorld& world, RigidBodyId id)
{
    Physics::RigidBodyState state{};
    Check(world.TryGetState(id, state), "read body state");
    return state;
}

MathVec3 GetPosition(const Physics::RigidBodyWorld& world, RigidBodyId id)
{
    Physics::ShapePose pose{};
    Check(world.TryGetPose(id, pose), "read body pose");
    return pose.Position;
}

void TestPairResponse()
{
    // 質量1の粒子が、質量2の球へ正面から完全非弾性で当たる。両者の速度は 1 * -3 / (1 + 2) になる。
    Physics::RigidBodyWorld world;
    const RigidBodyId sphere = world.CreateBody(MakeBody(ColliderType::Sphere));
    TestFluid fluid;
    fluid.Add({ 0.0f, 0.55f, 0.0f }, { 0.0f, -3.0f, 0.0f });
    Physics::FluidRigidBodyWorldCoupling coupling;
    Check(coupling.Resolve(world, fluid.Binding, TimeStep), "resolve head-on pair");
    Check(IsNear(fluid.Particles[0].Velocity.y, -1.0, 1e-6), "particle velocity after inelastic hit");
    Check(IsNear(GetState(world, sphere).LinearVelocity.y, -1.0, 1e-6), "body velocity after inelastic hit");
    Check(IsNear(fluid.Particles[0].Position.y, 0.6, 1e-6), "particle is pushed to the surface");
    Check(coupling.GetRigidBodyStatistics().ResolvedContactCount == 1
        && coupling.GetRigidBodyStatistics().AppliedImpulseCount == 1, "pair statistics");

    // 離れた粒子は、どちらも変えない。
    TestFluid far;
    far.Add({ 0.0f, 5.0f, 0.0f }, { 0.0f, -3.0f, 0.0f });
    coupling.ResetStatistics();
    Check(coupling.Resolve(world, far.Binding, TimeStep), "resolve distant pair");
    Check(far.Particles[0].Velocity.y == -3.0f && coupling.GetRigidBodyStatistics().ResolvedContactCount == 0
        && coupling.GetRigidBodyStatistics().BroadPhaseRejectedPairCount == 1, "distant particle is unchanged");

    // 固定の箱は粒子だけを止める。反発係数は粒子側と材質の小さい方を使う。
    Physics::RigidBodyWorld staticWorld;
    Physics::RigidBodyDescription floor = MakeBody(ColliderType::Box, BodyType::Static);
    floor.Material.Restitution = 0.5f;
    Check(staticWorld.CreateBody(floor).IsValid(), "create floor");
    TestFluid bouncing;
    bouncing.Binding.StaticColliderSettings.Restitution = 1.0f;
    bouncing.Add({ 0.0f, 0.55f, 0.0f }, { 1.0f, -2.0f, 0.0f });
    Check(coupling.Resolve(staticWorld, bouncing.Binding, TimeStep), "resolve static pair");
    Check(IsNear(bouncing.Particles[0].Velocity.y, 1.0, 1e-6) && bouncing.Particles[0].Velocity.x == 1.0f,
        "static restitution and free tangent");

    // 連成を無効にした場合と、対象外の剛体では、粒子はそのまま通り抜ける。
    bouncing.Binding.StaticColliderCouplingEnabled = false;
    bouncing.Particles[0].Position = { 0.0f, 0.55f, 0.0f };
    Check(coupling.Resolve(staticWorld, bouncing.Binding, TimeStep)
        && bouncing.Particles[0].Position.y == 0.55f, "disabled coupling");
    Physics::RigidBodyWorld unsupported;
    Physics::RigidBodyDescription trigger = MakeBody(ColliderType::Sphere);
    trigger.IsTrigger = true;
    Check(unsupported.CreateBody(trigger).IsValid()
        && unsupported.CreateBody(MakeBody(ColliderType::Capsule)).IsValid()
        && unsupported.CreateBody(MakeBody(ColliderType::Sphere, BodyType::Kinematic)).IsValid(), "create unsupported");
    TestFluid passing;
    passing.Add({ 0.0f, 0.4f, 0.0f }, { 0.0f, -3.0f, 0.0f });
    Check(coupling.Resolve(unsupported, passing.Binding, TimeStep)
        && passing.Particles[0].Position.y == 0.4f && passing.Particles[0].Velocity.y == -3.0f,
        "trigger, capsule and kinematic bodies are ignored");

    // 非有限の粒子は、適用の前に拒否する。
    const float bodyVelocity = GetState(world, sphere).LinearVelocity.y;
    fluid.Add({ NaN, 0.0f, 0.0f }, {});
    Check(coupling.Resolve(world, fluid.Binding, TimeStep) == false
        && GetState(world, sphere).LinearVelocity.y == bodyVelocity, "non-finite particle is rejected untouched");
}

Conservation::LedgerInterval MakeInterval()
{
    Conservation::ConservationObservationStamp before{};
    before.m_Context.m_Scope = { 1, 2, Conservation::ConservationBoundary::Open };
    before.m_Context.m_FrameId = 3;
    before.m_Context.m_AngularMomentumOrigin = { 1.0, 2.0, 3.0 };
    before.m_RunId = 4;
    before.m_Epoch = 5;
    Conservation::ConservationObservationStamp after = before;
    after.m_Context.m_Tick = 1;
    after.m_Context.m_TimeSeconds = TimeStep;
    after.m_StateGeneration = 1;
    after.m_Phase = Conservation::ObservationPhase::After;
    return { before, after, 1, 1 };
}

ConservationVector Read(const Conservation::ConservationSnapshot& snapshot, Quantity quantity)
{
    const auto* pValue = snapshot.Find(quantity);
    Check(pValue != nullptr, "observed quantity");
    return std::get<ConservationVector>(pValue->m_Value);
}

bool IsChangeNear(ConservationVector before, ConservationVector after, ConservationVector change)
{
    constexpr double Tolerance = 2e-5;
    return IsNear(after.m_X - before.m_X, change.m_X, Tolerance)
        && IsNear(after.m_Y - before.m_Y, change.m_Y, Tolerance)
        && IsNear(after.m_Z - before.m_Z, change.m_Z, Tolerance);
}

void TestConservationLedger()
{
    constexpr std::uint64_t FluidOwner = 11;
    constexpr std::uint64_t RigidOwner = 12;
    constexpr std::uint64_t Producer = 13;
    SimulationWorld world;
    Physics::RigidBodyDescription box = MakeBody(ColliderType::Box);
    box.Pose.Rotation = { 0.1f, 0.2f, 0.3f };
    const RigidBodyId body = world.GetRigidBodyWorld().CreateBody(box);
    TestFluid fluid;
    // 剛体は重力を受けない設定なので、Stepの間に外から加わる力積はない。浮力はWorldの重力から求まる。
    fluid.Binding.RigidBodySettings.DragCoefficient = 0.5f;
    fluid.Binding.RigidBodySettings.PressureReactionCoefficient = 1.0f;
    fluid.Binding.RigidBodySettings.BuoyancyCoefficient = 1.0f;
    fluid.Add({ 0.3f, 0.55f, 0.1f }, { 1.0f, -3.0f, 0.5f }, 0.5f).Pressure = 100.0f;
    fluid.Add({ -0.55f, 0.1f, 0.2f }, { 2.0f, 0.5f, -1.0f }, 0.25f);
    Physics::FluidRigidBodyExchangeLog log(64);
    Check(world.RegisterFluid(fluid) && world.SetFluidExchangeLog(&log), "register fluid and log");

    const Conservation::LedgerInterval interval = MakeInterval();
    Conservation::ConservationCollector collector(64);
    const Physics::FluidParticleSet particles{ FluidOwner, 1, 1, fluid.Particles, {} };
    const auto observeBody = [&](const Conservation::ConservationObservationStamp& stamp)
    {
        return Physics::ObserveRigidBody(world.GetRigidBodyWorld(), body, stamp, 1, collector);
    };
    const auto rigidBefore = observeBody(interval.m_Before);
    const auto fluidBefore = Physics::ObserveFluidParticles(particles, interval.m_Before, collector);
    Check(rigidBefore.m_Error == Physics::RigidBodyObservationError::None, "observe body");
    Check(world.Step(TimeStep) == StepResult::Completed && log.IsComplete() && log.GetSamples().size() >= 4,
        "coupled step is recorded");
    Check(world.GetLastStatistics().FluidRigidBody.AppliedPressureImpulseCount > 0
        && world.GetLastStatistics().FluidRigidBody.AppliedBuoyancyImpulseCount > 0
        && world.GetLastStatistics().FluidRigidBody.AppliedDragImpulseCount > 0, "every exchange is exercised");
    const auto rigidAfter = observeBody(interval.m_After);
    const auto fluidAfter = Physics::ObserveFluidParticles(particles, interval.m_After, collector);

    const std::array<Physics::FluidExchangeOwner, 1> fluids{ { { fluid.Particles, FluidOwner, 1 } } };
    const std::array<Physics::RigidBodyExchangeOwner, 1> rigids{ { { Physics::ToExchangeBodyId(body), RigidOwner } } };
    const std::uint64_t rigidGeneration = Physics::GetExchangeOwnerGeneration(rigids[0].m_Body);
    const std::array<Conservation::LedgerOwner, 2> owners{ { { FluidOwner, 1 }, { RigidOwner, rigidGeneration } } };
    const std::array<Conservation::ExpectedProducer, 2> producers{ {
        { Producer, log.GetStep(), 1, Quantity::LinearMomentum, Physics::MomentumExchangeDefinition },
        { Producer, log.GetStep(), 1, Quantity::AngularMomentum, Physics::MomentumExchangeDefinition } } };
    Conservation::ConservationLedger ledger({ 64, 4, 4 });
    Check(ledger.BeginInterval(interval, owners, producers) == Conservation::LedgerError::None, "begin ledger interval");
    const Physics::ExchangeReport report = Physics::RecordFluidRigidBodyExchange(
        log, fluids, rigids, { ledger, interval, Producer, log.GetStep(), 14 });
    Check(report.m_Error == Physics::ExchangeReportError::None && report.m_Records == log.GetSamples().size(),
        "move the log to the ledger");
    Check(ledger.SealInterval({ &report.m_Completion, 1 }) == Conservation::LedgerError::None, "seal ledger");

    // 台帳の量は両側の状態変化から別々に求めている。相殺と、観測した変化との一致を独立に調べる。
    for (const Quantity quantity : { Quantity::LinearMomentum, Quantity::AngularMomentum })
    {
        const auto* pQuantity = ledger.Find(quantity);
        Check(pQuantity != nullptr && pQuantity->m_InternalGross > 0.1 && pQuantity->m_InternalMismatch < 2e-5,
            "action and reaction cancel");
        const auto actual = [&](std::uint64_t owner)
        {
            return std::get<ConservationVector>(ledger.FindOwner(owner, quantity)->m_Actual.m_Value);
        };
        Check(IsChangeNear(Read(rigidBefore.m_Snapshot, quantity), Read(rigidAfter.m_Snapshot, quantity),
            actual(RigidOwner)), "ledger matches the observed body");
        Check(IsChangeNear(Read(fluidBefore.m_Snapshot, quantity), Read(fluidAfter.m_Snapshot, quantity),
            actual(FluidOwner)), "ledger matches the observed particles");
    }

    // 前のStepの記録と、別の世代の剛体を、このStepの収支として使わせない。
    Conservation::ConservationLedger other({ 64, 4, 4 });
    Check(Physics::RecordFluidRigidBodyExchange(log, fluids, rigids, { other, interval, Producer, log.GetStep() + 1, 14 })
        .m_Error == Physics::ExchangeReportError::StaleStep, "stale step");
    std::array<Physics::RigidBodyExchangeOwner, 1> stale = rigids;
    ++stale[0].m_Body.m_Generation;
    Check(Physics::RecordFluidRigidBodyExchange(log, fluids, stale, { other, interval, Producer, log.GetStep(), 14 })
        .m_Error == Physics::ExchangeReportError::StaleOwner, "stale owner");

    // 別のWorldの同じ番号の剛体とは区別する。
    Physics::RigidBodyWorld secondWorld;
    const RigidBodyId sameSlot = secondWorld.CreateBody(MakeBody(ColliderType::Box));
    Check(sameSlot.Index == body.Index && Physics::ToExchangeBodyId(sameSlot) != rigids[0].m_Body, "world identity");
    Check(world.GetRigidBodyWorld().DestroyBody(body), "destroy observed body");
    Check(observeBody(interval.m_After).m_Error == Physics::RigidBodyObservationError::MissingEntity,
        "destroyed body is not observed");
}

void TestUncoupledBaseline()
{
    // 互いに触れない剛体と流体は、それぞれを単独で進めた結果とビット単位で一致する。
    const auto fill = [](TestFluid& fluid)
    {
        for (int i = 0; i < 64; ++i)
        {
            fluid.Add({ static_cast<float>(i % 4) * 0.05f + 10.0f, static_cast<float>(i / 16) * 0.05f,
                static_cast<float>(i / 4 % 4) * 0.05f }, {}, 0.125f);
        }
    };
    SimulationWorld world;
    Physics::RigidBodyWorld rigidOnly;
    Physics::RigidBodyDescription description = MakeBody(ColliderType::Box);
    description.UseGravity = true;
    description.AngularVelocity = { 1.0f, 2.0f, 3.0f };
    const RigidBodyId coupled = world.GetRigidBodyWorld().CreateBody(description);
    const RigidBodyId alone = rigidOnly.CreateBody(description);

    Physics::SPHSolver coupledSolver{ Physics::SPHSettings{} };
    Physics::SPHSolver aloneSolver{ Physics::SPHSettings{} };
    TestFluid fluid;
    TestFluid fluidOnly;
    fill(fluid);
    fill(fluidOnly);
    fluid.OnStep = [&](float dt) { coupledSolver.Step(fluid.Particles, dt); };
    Check(world.RegisterFluid(fluid), "register uncoupled fluid");
    for (int step = 0; step < 30; ++step)
    {
        Check(world.Step(TimeStep) == StepResult::Completed, "uncoupled step");
        Check(rigidOnly.Step(TimeStep) == Physics::RigidBodyStepResult::Completed, "rigid step");
        aloneSolver.Step(fluidOnly.Particles, TimeStep);
    }
    Check(IsSame(GetPosition(world.GetRigidBodyWorld(), coupled), GetPosition(rigidOnly, alone))
        && IsSame(GetState(world.GetRigidBodyWorld(), coupled).AngularVelocity, GetState(rigidOnly, alone).AngularVelocity),
        "uncoupled body matches");
    for (std::size_t i = 0; i < fluid.Particles.size(); ++i)
    {
        Check(IsSame(fluid.Particles[i].Position, fluidOnly.Particles[i].Position)
            && IsSame(fluid.Particles[i].Velocity, fluidOnly.Particles[i].Velocity), "uncoupled particle matches");
    }
    Check(world.GetTick() == 30 && IsNear(world.GetSimulatedTime(), 30.0 * TimeStep, 1e-12), "tick and time");
}

void TestStepOrder()
{
    // 剛体を進めた後に流体を計算し、その後に交換する。反作用は速度へ入り、位置は次のStepで動く。
    SimulationWorld world;
    Physics::RigidBodyWorld& rigid = world.GetRigidBodyWorld();
    Check(rigid.SetGravity({}), "disable gravity");
    Physics::RigidBodyDescription description = MakeBody(ColliderType::Sphere);
    description.LinearVelocity = { 1.0f, 0.0f, 0.0f };
    const RigidBodyId body = rigid.CreateBody(description);
    TestFluid fluid;
    fluid.Add({ 0.0f, 0.5f, 0.0f }, { 0.0f, -6.0f, 0.0f }, 2.0f);
    float positionDuringFluid = 0.0f;
    bool isRejectedDuringStep = false;
    fluid.OnStep = [&](float)
    {
        positionDuringFluid = GetPosition(rigid, body).x;
        TestFluid nested;
        isRejectedDuringStep = world.Step(TimeStep) == StepResult::Reentrant
            && world.Advance(TimeStep, TimeStep, 1).Result == StepResult::Reentrant
            && world.RegisterFluid(nested) == false && world.UnregisterFluid(fluid) == false
            && world.SetFluidExchangeLog(nullptr) == false && world.ClearFault() == false;
    };
    Check(world.RegisterFluid(fluid) && world.Step(TimeStep) == StepResult::Completed, "ordered step");
    Check(positionDuringFluid == TimeStep && isRejectedDuringStep, "rigid step first, reentrant calls rejected");
    Check(GetPosition(rigid, body).y == 0.0f && GetState(rigid, body).LinearVelocity.y < -1.0f,
        "reaction changes velocity only");
    Check(world.GetLastStatistics().FluidRigidBody.AppliedImpulseCount == 1, "impulse applied once");
    Check(world.Step(TimeStep) == StepResult::Completed && GetPosition(rigid, body).y < 0.0f, "moves in the next step");

    // 同じ参加者と、同じ粒子配列を使う別の参加者は登録できない。
    TestFluid alias;
    alias.Binding.Particles = &fluid.Particles;
    Check(world.RegisterFluid(fluid) == false && world.RegisterFluid(alias) == false && world.GetFluidCount() == 1,
        "double coupling is rejected");
    world.SynchronizeOutputs();
    Check(fluid.OutputCount == 1 && fluid.StepCount == 2, "output is synchronized on request");
    Check(world.UnregisterFluid(fluid) && world.UnregisterFluid(fluid) == false, "unregister");
    Check(world.Step(TimeStep) == StepResult::Completed && fluid.StepCount == 2, "unregistered fluid is not stepped");
}

void TestFailures()
{
    SimulationWorld world;
    Physics::RigidBodyWorld& rigid = world.GetRigidBodyWorld();
    const RigidBodyId body = rigid.CreateBody(MakeBody(ColliderType::Sphere));
    TestFluid fluid;
    fluid.Add({ 0.0f, 5.0f, 0.0f }, {});
    Physics::FluidRigidBodyExchangeLog log(8);
    Check(world.RegisterFluid(fluid) && world.SetFluidExchangeLog(&log), "register for failures");
    for (const float invalid : { 0.0f, -TimeStep, NaN, Infinity })
    {
        Check(world.Step(invalid) == StepResult::InvalidTimeStep, "invalid time step");
    }
    Check(fluid.StepCount == 0 && log.GetStep() == 0 && world.GetTick() == 0 && world.IsFaulted() == false,
        "invalid time step changes nothing");
    Check(world.Step(TimeStep) == StepResult::Completed && log.IsComplete(), "first good step");

    // 流体が壊れた場合。完了した記録も、進んだ時刻も公開しない。
    fluid.OnStep = [&](float) { fluid.Particles[0].Position.x = NaN; };
    Check(world.Step(TimeStep) == StepResult::FluidFailed && world.IsFaulted(), "broken fluid");
    Check(world.GetTick() == 1 && log.GetStep() == 2 && log.IsComplete() == false, "failed step is not published");
    Check(world.Step(TimeStep) == StepResult::Faulted
        && world.Advance(TimeStep, TimeStep, 1).Result == StepResult::Faulted && fluid.StepCount == 2, "fault is kept");
    fluid.OnStep = nullptr;
    fluid.Particles[0].Position.x = 0.0f;
    Check(world.ClearFault() && world.ClearFault() == false && world.Step(TimeStep) == StepResult::Completed,
        "continue after repair");

    // 剛体が受け取れない大きさの力積。
    fluid.Particles[0].Position = { 0.0f, 0.55f, 0.0f };
    fluid.Particles[0].Velocity = { 0.0f, -3.0e38f, 0.0f };
    fluid.Particles[0].Mass = 1.0e10f;
    Check(world.Step(TimeStep) == StepResult::CouplingFailed && log.IsComplete() == false, "impulse overflow");
    Check(std::isfinite(GetState(rigid, body).LinearVelocity.y), "body stays finite");
    fluid.Particles[0] = {};
    fluid.Particles[0].Position = { 0.0f, 5.0f, 0.0f };
    Check(world.ClearFault(), "clear coupling fault");

    // 参加者が剛体を勝手に進めると、1回の固定Stepで2回進むことになる。
    fluid.OnStep = [&](float dt) { static_cast<void>(rigid.Step(dt)); };
    Check(world.Step(TimeStep) == StepResult::UnexpectedRigidStep && world.ClearFault(), "double rigid step");

    // 例外はそのまま伝え、途中で止まったことを残す。
    fluid.OnStep = [](float) { throw std::runtime_error("fluid"); };
    bool isThrown = false;
    try
    {
        static_cast<void>(world.Step(TimeStep));
    }
    catch (const std::runtime_error&)
    {
        isThrown = true;
    }
    Check(isThrown && world.IsFaulted() && world.ClearFault(), "exception leaves a fault");
    fluid.OnStep = nullptr;
    Check(world.Step(TimeStep) == StepResult::Completed, "step after exception");

    // 熱の状態が壊れている場合。
    ThermalBody broken{};
    broken.Temperature = NaN;
    Check(world.GetThermalWorld().RegisterBody(broken), "register broken thermal body");
    Check(world.Step(TimeStep) == StepResult::ThermalFailed && world.IsFaulted(), "broken thermal body");
}

void TestAdvance()
{
    SimulationWorld world;
    Check(world.Advance(TimeStep * 2.5f, TimeStep, 8).CompletedSteps == 2, "two whole steps");
    Check(world.Advance(TimeStep * 0.5f, TimeStep, 8).CompletedSteps == 1 && world.GetTick() == 3, "remainder is kept");
    const Physics::SimulationAdvanceResult limited = world.Advance(TimeStep * 10.25f, TimeStep, 4);
    Check(limited.Result == StepResult::Completed && limited.CompletedSteps == 4
        && limited.DroppedSeconds == 6.0 * TimeStep, "excess steps are dropped");
    Check(world.Advance(TimeStep * 0.75f, TimeStep, 4).CompletedSteps == 1, "fraction survives the drop");
    for (const float invalid : { -1.0f, NaN, Infinity })
    {
        Check(world.Advance(invalid, TimeStep, 4).Result == StepResult::InvalidTimeStep, "invalid elapsed time");
    }
    Check(world.Advance(1.0f, 0.0f, 4).Result == StepResult::InvalidTimeStep, "invalid fixed step");
    Check(world.Advance(0.0f, TimeStep, 4).CompletedSteps == 0 && world.GetTick() == 8, "no time, no step");
}

void TestRigidThermalContact()
{
    SimulationWorld world;
    Physics::RigidBodyWorld& rigid = world.GetRigidBodyWorld();
    Physics::ThermalWorld& thermal = world.GetThermalWorld();
    Physics::RigidBodyDescription floor = MakeBody(ColliderType::Box, BodyType::Static);
    Physics::RigidBodyDescription block = MakeBody(ColliderType::Box);
    block.Pose.Position = { 0.0f, 0.99f, 0.0f };
    block.UseGravity = true;
    const RigidBodyId floorId = rigid.CreateBody(floor);
    const RigidBodyId blockId = rigid.CreateBody(block);
    ThermalBody hot{};
    hot.Temperature = 400.0f;
    ThermalBody cold{};
    cold.Temperature = 300.0f;
    Physics::RigidThermalContactSettings settings{};
    settings.NominalContactAreaPerPoint = 0.25f;
    settings.ConductionDistance = 0.1f;
    Check(world.SetRigidThermalBody(floorId, hot, settings) == false, "unregistered thermal body is rejected");
    Check(thermal.RegisterBody(hot) && thermal.RegisterBody(cold), "register thermal bodies");
    Physics::RigidThermalContactSettings invalid = settings;
    invalid.ConductionDistance = 0.0f;
    Check(world.SetRigidThermalBody(floorId, hot, invalid) == false, "invalid thermal settings are rejected");
    Check(world.SetRigidThermalBody(floorId, hot, settings) && world.SetRigidThermalBody(blockId, cold, settings)
        && world.GetRigidThermalBodyCount() == 2, "link thermal bodies");

    // 触れている間だけ熱が移る。同じ熱接触を手で登録した熱Worldと一致し、接触の登録は残らない。
    ThermalBody referenceHot = hot;
    ThermalBody referenceCold = cold;
    Check(world.Step(TimeStep) == StepResult::Completed
        && world.GetLastStatistics().RigidThermalContactCount == 1 && thermal.GetContactCount() == 0,
        "contact conducts for one step");
    Physics::ThermalWorld reference;
    Check(reference.RegisterBody(referenceHot) && reference.RegisterBody(referenceCold), "reference bodies");
    Check(Physics::AppendRigidThermalContact(reference, { referenceHot, settings }, { referenceCold, settings },
        rigid.GetContacts()[0].PointCount), "reference contact");
    reference.Step(TimeStep);
    Check(hot.Temperature == referenceHot.Temperature && cold.Temperature == referenceCold.Temperature
        && hot.Temperature < 400.0f, "conduction matches the manual contact");
    const double energyChange = static_cast<double>(hot.Temperature - 400.0f) * hot.GetHeatCapacity()
        + static_cast<double>(cold.Temperature - 300.0f) * cold.GetHeatCapacity();
    Check(std::abs(energyChange) <= 400.0 * 1.2e-7 * hot.GetHeatCapacity(), "heat is conserved");

    // 利用側が登録した熱接触を優先し、二重に伝えない。登録は残る。
    Physics::ThermalContact explicitContact{};
    explicitContact.BodyA = &cold;
    explicitContact.BodyB = &hot;
    explicitContact.ThermalConductance = 1.0e-6f;
    Check(thermal.RegisterContact(explicitContact) && world.Step(TimeStep) == StepResult::Completed
        && world.GetLastStatistics().RigidThermalContactCount == 0 && thermal.GetContactCount() == 1,
        "explicit contact wins");
    thermal.ClearContacts();

    // 離れると止まる。
    Check(rigid.SetPose(blockId, { 0.0f, 5.0f, 0.0f }, {}), "separate the block");
    const float separated = cold.Temperature;
    Check(world.Step(TimeStep) == StepResult::Completed && cold.Temperature == separated, "no contact, no heat");

    // 剛体の破棄と熱の登録解除で、対応も外れる。
    Check(rigid.DestroyBody(blockId) && thermal.UnregisterBody(hot) && world.Step(TimeStep) == StepResult::Completed
        && world.GetRigidThermalBodyCount() == 0, "stale links are removed");
    Check(world.RemoveRigidThermalBody(floorId) == false, "removed link");
    Check(world.SetRigidThermalBody(blockId, cold, settings) == false, "destroyed body is rejected");
}

// SPHの水槽へ箱を落とす。独立した2つのWorldの一致と、浮力の向きに使う。
MathVec3 RunTank(float buoyancy, std::vector<FluidParticle>& outParticles)
{
    SimulationWorld world;
    Physics::RigidBodyDescription floor = MakeBody(ColliderType::Box, BodyType::Static);
    floor.Pose.Position = { 0.0f, -0.5f, 0.0f };
    floor.Shape.HalfExtents = { 2.0f, 0.5f, 2.0f };
    Physics::RigidBodyDescription box = MakeBody(ColliderType::Box);
    box.Shape.HalfExtents = { 0.1f, 0.1f, 0.1f };
    box.Pose.Position = { 0.0f, 0.3f, 0.0f };
    box.UseGravity = true;
    Check(world.GetRigidBodyWorld().CreateBody(floor).IsValid(), "tank floor");
    const RigidBodyId body = world.GetRigidBodyWorld().CreateBody(box);

    Physics::SPHSettings settings{};
    settings.BoundaryEnabled = true;
    settings.BoundaryMinimum = { -0.3f, 0.0f, -0.3f };
    settings.BoundaryMaximum = { 0.3f, 1.0f, 0.3f };
    Physics::SPHSolver solver(settings);
    TestFluid fluid;
    for (int i = 0; i < 512; ++i)
    {
        fluid.Add({ static_cast<float>(i % 8) * 0.07f - 0.245f, static_cast<float>(i / 64) * 0.05f + 0.03f,
            static_cast<float>(i / 8 % 8) * 0.07f - 0.245f }, {}, 0.2f);
    }
    fluid.Binding.StaticColliderSettings.ParticleRadius = 0.02f;
    fluid.Binding.RigidBodySettings.ParticleRadius = 0.025f;
    fluid.Binding.RigidBodySettings.DragCoefficient = 0.1f;
    fluid.Binding.RigidBodySettings.BuoyancyCoefficient = buoyancy;
    fluid.OnStep = [&](float dt) { solver.Step(fluid.Particles, dt); };
    Check(world.RegisterFluid(fluid), "tank fluid");
    for (int step = 0; step < 60; ++step)
    {
        Check(world.Step(1.0f / 120.0f) == StepResult::Completed, "tank step");
    }
    outParticles = fluid.Particles;
    return GetPosition(world.GetRigidBodyWorld(), body);
}

void TestTank()
{
    std::vector<FluidParticle> first;
    std::vector<FluidParticle> second;
    const MathVec3 firstPosition = RunTank(1.0f, first);
    const MathVec3 secondPosition = RunTank(1.0f, second);
    Check(IsSame(firstPosition, secondPosition), "independent worlds agree");
    for (std::size_t i = 0; i < first.size(); ++i)
    {
        Check(IsSame(first[i].Position, second[i].Position) && IsSame(first[i].Velocity, second[i].Velocity),
            "independent particles agree");
    }
    std::vector<FluidParticle> ignored;
    Check(firstPosition.y > RunTank(0.0f, ignored).y, "buoyancy lifts the box");
}
}

int main()
{
    TestPairResponse();
    TestConservationLedger();
    TestUncoupledBaseline();
    TestStepOrder();
    TestFailures();
    TestAdvance();
    TestRigidThermalContact();
    TestTank();
    std::puts("PHS07 coupling and fixed step PASS");
    return EXIT_SUCCESS;
}
