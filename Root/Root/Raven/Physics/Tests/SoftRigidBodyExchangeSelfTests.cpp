#include "Raven/Physics/Tests/SoftRigidBodyExchangeSelfTests.h"

#include "Raven/Physics/Coupling/SceneRigidBodyImpulse.h"
#include "Raven/Physics/Coupling/SoftRigidBodyExchange.h"
#include "Raven/Physics/PhysicsSimulationWorld.h"
#include "Raven/Physics/RigidBodyConservation.h"
#include "Raven/Physics/SoftBody/SoftBodyConservation.h"
#include "Raven/Scene/Scene.h"

#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <vector>

namespace Raven::ph::tests
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Vector = conservation::ConservationVector3;
using Ledger = conservation::ConservationLedger;
using Validity = conservation::ConservationValidity;
using Outcome = SoftRigidExchangeOutcome;
using Error = ExchangeReportError;

constexpr conservation::ConservationTolerance Tolerance{1e-6, 2e-5};
constexpr std::uint64_t SoftOwner = 101;
constexpr std::uint64_t RigidOwner = 201;
constexpr std::uint64_t Producer = 301;
constexpr std::uint64_t Reservoir = 401;
constexpr float DeltaTime = 1.0f / 64.0f;
constexpr float ParticleMass = 2.0f;
constexpr Vector Origin{1.0, 2.0, 3.0};

double Length(Vector value)
{
    return std::hypot(value.m_X, value.m_Y, value.m_Z);
}

Vector Subtract(Vector a, Vector b)
{
    return {a.m_X - b.m_X, a.m_Y - b.m_Y, a.m_Z - b.m_Z};
}

bool Near(double actual, double reference)
{
    return std::isfinite(actual)
        && std::abs(actual - reference) <= Tolerance.m_Absolute + Tolerance.m_Relative * std::abs(reference);
}

bool Near(Vector actual, Vector reference)
{
    // 位置の差から求める速度の丸めは全成分に及ぶため、成分ごとではなくベクトルの大きさで比較する。
    return Length(Subtract(actual, reference)) <= Tolerance.m_Absolute + Tolerance.m_Relative * Length(reference);
}

conservation::LedgerInterval MakeInterval()
{
    conservation::ConservationObservationStamp before;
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

struct StateChange
{
    Vector m_Linear;
    Vector m_Angular;
};

struct MotionState
{
    Vector m_Linear;
    Vector m_Angular;
};

StateChange Subtract(const MotionState& after, const MotionState& before)
{
    return {Subtract(after.m_Linear, before.m_Linear), Subtract(after.m_Angular, before.m_Angular)};
}

MotionState Read(const conservation::ConservationSnapshot& snapshot)
{
    return {std::get<Vector>(snapshot.Find(Quantity::LinearMomentum)->m_Value),
        std::get<Vector>(snapshot.Find(Quantity::AngularMomentum)->m_Value)};
}

struct Setup
{
    math::Vec3 m_SoftPosition{2, -1, 0.5f};
    float m_SoftAngle = 0.7f; // Z軸まわり [rad]。
    float m_ReactionScale = 1.0f;
    float m_MaximumImpulse = 0.0f;
    math::Vec3 m_RigidOffset{}; // 剛体の原点から見た球の中心。
    float m_Radius = 1.0f;
    float m_SoftScale = 1.0f; // 符号も含めて3軸で共通。
    bool m_IsReactionEnabled = true;
};

// 剛体球とSoft粒子の1組。
class Pair final : public SoftBodySimulationParticipant
{
public:
    explicit Pair(const Setup& setup = {}) : m_World(m_Scene.GetPhysicsSimulationWorld()), m_Setup(setup)
    {
        TransformComponent transform;
        transform.Position = setup.m_SoftPosition;
        RigidBodyComponent body;
        body.SetMass(3.0f);
        body.UseGravity = false;
        body.LinearDamping = 0.0f;
        body.AngularDamping = 0.0f;
        ColliderComponent collider;
        collider.Type = ColliderType::Sphere;
        collider.Radius = setup.m_Radius;
        collider.Offset = setup.m_RigidOffset;
        transform.Position = setup.m_SoftPosition - setup.m_RigidOffset;
        m_Rigid = m_Scene.GetPhysicsWorld().CreateCenterOfMassBody(m_Scene, transform, body, collider);
        if (setup.m_RigidOffset != math::Vec3{})
        {
            m_Scene.GetPhysicsWorld().SetCenterOfMassMode(m_Scene, m_Rigid, CenterOfMassMode::ShapeCenter);
        }

        m_Soft = m_Scene.CreateEntity("Soft");
        auto& softTransform = m_Soft.GetComponent<TransformComponent>();
        softTransform.Position = setup.m_SoftPosition;
        softTransform.Rotation = {0, 0, setup.m_SoftAngle};
        softTransform.Scale = {setup.m_SoftScale, setup.m_SoftScale, setup.m_SoftScale};
        m_Solver.SetGravity({});
        m_Collider = m_Solver.AddSphereCollider({}, 1.0f);
        m_Solver.SetSphereExchangeMeasurementEnabled(true);
        m_World.SetSoftRigidBodyExchangeLog(&m_Log);
        m_World.RegisterRigidSoftSphereColliderBinding(MakeBinding());
        m_World.GetSoftBodyWorld().RegisterSimulationParticipant(*this);
    }

    Pair(const Pair&) = delete;
    Pair& operator=(const Pair&) = delete;

    RigidSoftSphereColliderBinding MakeBinding()
    {
        RigidSoftSphereColliderBinding binding;
        binding.SourceRigidEntity = m_Rigid.GetHandle();
        binding.TargetSoftBodyEntity = m_Soft.GetHandle();
        binding.TargetSolver = &m_Solver;
        binding.TargetColliderIndex = m_Collider;
        binding.ReactionEnabled = m_Setup.m_IsReactionEnabled;
        binding.ReactionImpulseScale = m_Setup.m_ReactionScale;
        binding.MaximumReactionImpulse = m_Setup.m_MaximumImpulse;
        return binding;
    }

    void AddParticle(math::Vec3 position, math::Vec3 velocity)
    {
        const auto index = m_Solver.AddParticle(position, 1.0f / ParticleMass);
        m_Solver.GetParticles()[index].Velocity = velocity;
    }

    void Step()
    {
        m_World.StepSimulation(m_Scene, DeltaTime);
    }

    void SimulateSoftBody(float fixedDeltaTime) override
    {
        if (m_IsSoftBodyActive)
        {
            m_Solver.Step(fixedDeltaTime);
        }
        // Soft Stepの後、反作用を剛体へ返す前に状態を変える。
        if (m_AfterSoftStep)
        {
            m_AfterSoftStep(*this);
        }
    }

    // 交換記録とは別に、PSI03とPSI06Bの観測で状態量を求める。
    MotionState ObserveSoftBody() const
    {
        conservation::ConservationCollector collector(64);
        const std::vector<std::optional<double>> masses(m_Solver.GetParticles().size(), ParticleMass);
        const double half = 0.5 * m_Setup.m_SoftAngle;
        SoftBodyFrame frame;
        frame.m_Orientation = {0.0, 0.0, std::sin(half), std::cos(half)};
        frame.m_Position = {m_Setup.m_SoftPosition.x, m_Setup.m_SoftPosition.y, m_Setup.m_SoftPosition.z};
        return Read(ObserveSoftBodyParticles({1, 1, 1, m_Solver.GetParticles(), masses, frame},
            MakeInterval().m_Before, collector).m_Snapshot);
    }

    MotionState ObserveRigid() const
    {
        conservation::ConservationCollector collector(16);
        return Read(ObserveRigidBody(m_Scene, m_Rigid, MakeInterval().m_Before, 1, collector).m_Snapshot);
    }

    Scene m_Scene;
    PhysicsSimulationWorld& m_World;
    Setup m_Setup;
    SoftBodySolver m_Solver;
    SoftRigidBodyExchangeLog m_Log{4};
    Entity m_Rigid;
    Entity m_Soft;
    std::uint32_t m_Collider = 0;
    bool m_IsSoftBodyActive = true;
    std::function<void(Pair&)> m_AfterSoftStep;
};

struct Recording
{
    Ledger m_Ledger{{16, 4, 4}};
    ExchangeReport m_Report;
};

Recording RecordInterval(const Pair& pair, EntityHandle rigidEntity, std::uint64_t expectedStep = 1)
{
    Recording recording;
    const SoftExchangeOwner soft{&pair.m_Solver, SoftOwner, 1};
    const RigidBodyExchangeOwner rigid{ToExchangeBodyId(rigidEntity), RigidOwner};
    const auto interval = MakeInterval();
    const std::array owners{conservation::LedgerOwner{SoftOwner, 1},
        conservation::LedgerOwner{RigidOwner, GetExchangeOwnerGeneration(ToExchangeBodyId(rigidEntity))}};
    const std::array producers{
        conservation::ExpectedProducer{Producer, expectedStep, 1, Quantity::LinearMomentum, MomentumExchangeDefinition},
        conservation::ExpectedProducer{Producer, expectedStep, 1, Quantity::AngularMomentum, MomentumExchangeDefinition}};
    if (recording.m_Ledger.BeginInterval(interval, owners, producers) == conservation::LedgerError::None)
    {
        recording.m_Report = RecordSoftRigidBodyExchange(pair.m_Log, {&soft, 1}, {&rigid, 1},
            {recording.m_Ledger, interval, Producer, expectedStep, Reservoir});
        recording.m_Ledger.SealInterval({&recording.m_Report.m_Completion, 1});
    }
    return recording;
}

bool OwnerNear(const Ledger& ledger, std::uint64_t owner, const StateChange& reference)
{
    const auto matches = [&](Quantity quantity, Vector expected)
    {
        const auto* pTotal = ledger.FindOwner(owner, quantity);
        return pTotal != nullptr && pTotal->m_Actual.m_Validity == Validity::Valid
            && Near(std::get<Vector>(pTotal->m_Actual.m_Value), expected);
    };
    return matches(Quantity::LinearMomentum, reference.m_Linear) && matches(Quantity::AngularMomentum, reference.m_Angular);
}

bool IsOwnerMissing(const Ledger& ledger, std::uint64_t owner)
{
    const auto* pTotal = ledger.FindOwner(owner, Quantity::LinearMomentum);
    return pTotal != nullptr && pTotal->m_Actual.m_Validity == Validity::Missing;
}

void AddContactingParticles(Pair& pair)
{
    pair.AddParticle({0.9f, 0.1f, 0.0f}, {-1.0f, 0.5f, 0.25f});
    pair.AddParticle({0.2f, 0.85f, 0.1f}, {0.5f, -2.0f, 0.0f});
}

bool TestScaleAndClamp()
{
    const auto run = [](const char* name, const Setup& setup, auto getExpectedRatio)
    {
        Pair pair(setup);
        AddContactingParticles(pair);
        const auto softBefore = pair.ObserveSoftBody();
        const auto rigidBefore = pair.ObserveRigid();
        pair.Step();
        const auto soft = Subtract(pair.ObserveSoftBody(), softBefore);
        const auto rigid = Subtract(pair.ObserveRigid(), rigidBefore);
        const auto recording = RecordInterval(pair, pair.m_Rigid.GetHandle());
        const auto* pLinear = recording.m_Ledger.Find(Quantity::LinearMomentum);
        const auto* pAngular = recording.m_Ledger.Find(Quantity::AngularMomentum);
        if (recording.m_Report.m_Error != Error::None || pLinear == nullptr || pAngular == nullptr)
        {
            return false;
        }
        std::cout << "[SoftRigidBodyExchange] " << name << " impulse=" << Length(soft.m_Linear)
            << " linear_mismatch=" << pLinear->m_InternalMismatch
            << " angular_mismatch=" << pAngular->m_InternalMismatch << '\n';
        // 倍率または上限で減らした分は、粒子側だけに残る。力積と角力積は同じ割合で減る。
        const double lostRatio = std::abs(1.0 - getExpectedRatio(Length(soft.m_Linear)));
        const double lost = lostRatio * Length(soft.m_Linear);
        const double lostAngular = lostRatio * Length(soft.m_Angular);
        const double tolerance = Tolerance.m_Absolute + Tolerance.m_Relative * pLinear->m_InternalGross;
        const double angularTolerance = Tolerance.m_Absolute + Tolerance.m_Relative * pAngular->m_InternalGross;
        return recording.m_Report.m_Records == 1 && OwnerNear(recording.m_Ledger, SoftOwner, soft)
            && OwnerNear(recording.m_Ledger, RigidOwner, rigid)
            && std::abs(pLinear->m_InternalMismatch - lost) <= tolerance
            && std::abs(pAngular->m_InternalMismatch - lostAngular) <= angularTolerance;
    };
    Setup scaled;
    scaled.m_ReactionScale = 0.25f;
    Setup clamped;
    clamped.m_MaximumImpulse = 2.0f;
    const bool hasUnitPassed = run("unit", {}, [](double)
    {
        return 1.0;
    });
    const bool hasScaledPassed = run("scaled", scaled, [](double)
    {
        return 0.25;
    });
    const bool hasClampedPassed = run("clamped", clamped, [](double impulse)
    {
        return 2.0 / impulse;
    });
    Setup offset;
    offset.m_RigidOffset = {0.3f, -0.2f, 0.1f};
    const bool hasOffsetPassed = run("offset", offset, [](double)
    {
        return 1.0;
    });
    return hasUnitPassed && hasScaledPassed && hasClampedPassed && hasOffsetPassed;
}

bool TestPureCouple()
{
    // 反対側の2粒子が逆向きに回り込むと、力積の合計はゼロになるが、角力積は残る。
    Pair pair;
    pair.AddParticle({0.9f, 0, 0}, {0, 6.4f, 0});
    pair.AddParticle({-0.9f, 0, 0}, {0, -6.4f, 0});
    const auto before = pair.ObserveSoftBody();
    const auto rigidBefore = pair.ObserveRigid();
    pair.Step();
    const auto change = Subtract(pair.ObserveSoftBody(), before);
    const auto rigidChange = Subtract(pair.ObserveRigid(), rigidBefore);
    const auto recording = RecordInterval(pair, pair.m_Rigid.GetHandle());
    const auto* pLinear = recording.m_Ledger.Find(Quantity::LinearMomentum);
    const auto* pAngular = recording.m_Ledger.Find(Quantity::AngularMomentum);
    if (pLinear == nullptr || pAngular == nullptr || pair.m_Log.GetSamples().size() != 1)
    {
        return false;
    }
    std::cout << "[SoftRigidBodyExchange] couple linear_mismatch=" << pLinear->m_InternalMismatch
        << " angular_mismatch=" << pAngular->m_InternalMismatch << '\n';
    return pair.m_Log.GetSamples()[0].m_Outcome == Outcome::Delivered
        && pLinear->m_InternalMismatch <= Tolerance.m_Absolute && Length(change.m_Angular) > 0.1
        && OwnerNear(recording.m_Ledger, SoftOwner, change) && OwnerNear(recording.m_Ledger, RigidOwner, rigidChange)
        && Near(rigidChange.m_Angular, Subtract({}, change.m_Angular))
        && pAngular->m_InternalMismatch <= Tolerance.m_Absolute + Tolerance.m_Relative * pAngular->m_InternalGross;
}

bool TestScaledFrame()
{
    // Solverの中では同じ接触になるように、剛体の半径もSoft側のScaleと同じ倍率にする。
    // 力積は2倍、角力積は腕も含めて4倍になる。慣性も4倍なので、角速度は変わらない。
    constexpr float ScaleFactor = 2.0f;
    const auto run = [](float radius, float scale)
    {
        Setup setup;
        setup.m_Radius = radius;
        setup.m_SoftScale = scale;
        Pair pair(setup);
        AddContactingParticles(pair);
        pair.Step();
        const auto& body = pair.m_Rigid.GetComponent<RigidBodyComponent>();
        const auto toVector = [](const math::Vec3& value)
        {
            return Vector{value.x, value.y, value.z};
        };
        return StateChange{toVector(body.LinearVelocity), toVector(body.AngularVelocity)};
    };
    const auto unit = run(1.0f, 1.0f);
    const auto scaled = run(ScaleFactor, ScaleFactor);
    const auto mirrored = run(ScaleFactor, -ScaleFactor);
    const Vector doubled{2.0 * unit.m_Linear.m_X, 2.0 * unit.m_Linear.m_Y, 2.0 * unit.m_Linear.m_Z};
    return Length(unit.m_Angular) > 0.01 && Near(scaled.m_Linear, doubled) && Near(scaled.m_Angular, unit.m_Angular)
        && Near(mirrored.m_Linear, Subtract({}, doubled)) && Near(mirrored.m_Angular, unit.m_Angular);
}

bool TestDestroyedAndRepeated()
{
    Pair destroyed;
    AddContactingParticles(destroyed);
    const auto before = destroyed.ObserveSoftBody();
    const auto handle = destroyed.m_Rigid.GetHandle();
    destroyed.m_AfterSoftStep = [](Pair& pair)
    {
        pair.m_Scene.DestroyEntity(pair.m_Rigid);
    };
    destroyed.Step();
    const auto change = Subtract(destroyed.ObserveSoftBody(), before);
    const auto lost = RecordInterval(destroyed, handle);
    const auto* pLost = lost.m_Ledger.Find(Quantity::LinearMomentum);
    const bool isLossDetected = pLost != nullptr
        && destroyed.m_Log.GetSamples()[0].m_Outcome == Outcome::EntityDestroyed
        && OwnerNear(lost.m_Ledger, SoftOwner, change) && OwnerNear(lost.m_Ledger, RigidOwner, {})
        && Near(pLost->m_InternalMismatch, Length(change.m_Linear));

    // 重複登録は拒否されるため、1回の接触は1件だけ記録される。
    Pair repeated;
    AddContactingParticles(repeated);
    const bool isDuplicateRejected =
        repeated.m_World.RegisterRigidSoftSphereColliderBinding(repeated.MakeBinding()) == false;
    repeated.Step();
    const bool isSingle = repeated.m_Log.GetSamples().size() == 1;
    // Soft Stepを進めずに再び適用すると、剛体だけが力積を受け取る。
    const auto rigidBefore = repeated.ObserveRigid();
    repeated.m_IsSoftBodyActive = false;
    repeated.Step();
    const auto rigidChange = Subtract(repeated.ObserveRigid(), rigidBefore);
    const auto second = RecordInterval(repeated, repeated.m_Rigid.GetHandle(), 2);
    const auto* pSecond = second.m_Ledger.Find(Quantity::LinearMomentum);
    const bool isRepeatDetected = pSecond != nullptr && OwnerNear(second.m_Ledger, SoftOwner, {})
        && OwnerNear(second.m_Ledger, RigidOwner, rigidChange)
        && Near(pSecond->m_InternalMismatch, Length(rigidChange.m_Linear));

    auto stale = repeated.m_Rigid.GetHandle();
    ++stale.m_Generation;
    return isLossDetected && isDuplicateRejected && isSingle && isRepeatDetected
        && RecordInterval(repeated, repeated.m_Rigid.GetHandle(), 1).m_Report.m_Error == Error::StaleStep
        && RecordInterval(repeated, stale, 2).m_Report.m_Error == Error::StaleOwner;
}

bool TestUnsupportedAndRejected()
{
    // 計測できない側は未計測のまま残し、剛体側の値から補わない。
    const auto isMissing = [](auto prepare, Outcome outcome)
    {
        Pair pair;
        AddContactingParticles(pair);
        pair.m_AfterSoftStep = prepare;
        pair.Step();
        const auto recording = RecordInterval(pair, pair.m_Rigid.GetHandle());
        const auto* pLinear = recording.m_Ledger.Find(Quantity::LinearMomentum);
        return pair.m_Log.GetSamples()[0].m_Outcome == outcome && recording.m_Report.m_Records == 1
            && IsOwnerMissing(recording.m_Ledger, SoftOwner) && pLinear != nullptr
            && pLinear->m_Coverage != conservation::Coverage::Complete;
    };
    const bool isScaleMissing = isMissing([](Pair& pair)
    {
        pair.m_Soft.GetComponent<TransformComponent>().Scale = {1, 2, 1};
    }, Outcome::UnsupportedTransform);
    const bool isUniformScaleMissing = isMissing([](Pair& pair)
    {
        pair.m_Soft.GetComponent<TransformComponent>().Scale = {2, 2, 2};
    }, Outcome::Delivered);
    const bool isDisabledMissing = isMissing([](Pair& pair)
    {
        pair.m_Solver.SetSphereExchangeMeasurementEnabled(false);
    }, Outcome::Delivered);

    // 静的に切り替えた剛体は力積を受け取らない。反作用を無効にした場合も、粒子側の変化は残る。
    const auto isOneSided = [](const Setup& setup, auto prepare, Outcome outcome)
    {
        Pair pair(setup);
        pair.m_AfterSoftStep = prepare;
        AddContactingParticles(pair);
        const auto before = pair.ObserveSoftBody();
        pair.Step();
        const auto change = Subtract(pair.ObserveSoftBody(), before);
        const auto recording = RecordInterval(pair, pair.m_Rigid.GetHandle());
        const auto* pLinear = recording.m_Ledger.Find(Quantity::LinearMomentum);
        return pair.m_Log.GetSamples()[0].m_Outcome == outcome && pLinear != nullptr
            && OwnerNear(recording.m_Ledger, SoftOwner, change) && OwnerNear(recording.m_Ledger, RigidOwner, {})
            && Near(pLinear->m_InternalMismatch, Length(change.m_Linear));
    };
    Setup disabled;
    disabled.m_IsReactionEnabled = false;
    const bool isStaticOneSided = isOneSided({}, [](Pair& pair)
    {
        pair.m_Rigid.GetComponent<RigidBodyComponent>().Type = BodyType::Static;
    }, Outcome::Delivered);
    const bool isDisabledOneSided = isOneSided(disabled, nullptr, Outcome::ReactionDisabled);
    return isScaleMissing && isUniformScaleMissing && isDisabledMissing && isStaticOneSided && isDisabledOneSided;
}

bool TestUnchangedResult()
{
    constexpr int StepCount = 32;
    const auto run = [](Pair& pair)
    {
        AddContactingParticles(pair);
        pair.m_Solver.AddDistanceConstraint(0, 1, 1e-5f);
        for (int i = 0; i < StepCount; ++i)
        {
            pair.Step();
        }
    };
    Pair plain;
    plain.m_World.SetSoftRigidBodyExchangeLog(nullptr);
    plain.m_Solver.SetSphereExchangeMeasurementEnabled(false);
    Pair logged;
    run(plain);
    run(logged);
    bool isSame = logged.m_Log.GetStep() == StepCount && plain.m_Log.GetStep() == 0;
    for (std::size_t i = 0; i < plain.m_Solver.GetParticles().size(); ++i)
    {
        const auto& a = plain.m_Solver.GetParticles()[i];
        const auto& b = logged.m_Solver.GetParticles()[i];
        isSame = isSame && a.Position == b.Position && a.Velocity == b.Velocity;
    }
    const auto& a = plain.m_Rigid.GetComponent<RigidBodyComponent>();
    const auto& b = logged.m_Rigid.GetComponent<RigidBodyComponent>();
    return isSame && a.LinearVelocity != math::Vec3{} && a.LinearVelocity == b.LinearVelocity
        && a.AngularVelocity == b.AngularVelocity && plain.m_Rigid.GetComponent<TransformComponent>().Position
            == logged.m_Rigid.GetComponent<TransformComponent>().Position;
}
}

bool RunSoftRigidBodyExchangeSelfTests()
{
    bool hasPassed = true;
    const auto check = [&](bool condition, const char* name)
    {
        if (condition == false)
        {
            std::cerr << "Soft-rigid exchange self-test failed: " << name << '\n';
            hasPassed = false;
        }
    };
    check(TestScaleAndClamp(), "X-SB01 scale and clamp");
    check(TestPureCouple(), "X-SB02 pure couple");
    check(TestScaledFrame(), "X-SB02 scaled frame");
    check(TestDestroyedAndRepeated(), "X-SB03 destroyed and repeated");
    check(TestUnsupportedAndRejected(), "X-SB04 unsupported and rejected");
    check(TestUnchangedResult(), "X-SB04 unchanged result");
    if (hasPassed)
    {
        std::cout << "Soft-rigid exchange self-tests passed (X-SB01 through X-SB04).\n";
    }
    return hasPassed;
}
}
