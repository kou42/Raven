#include "Raven/Physics/Tests/ConservationWorldSelfTests.h"

#include "Raven/Core/Memory/AllocationMeasurement.h"
#include "Raven/Scene/Scene.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

namespace Raven::ph::tests
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Phase = conservation::ObservationPhase;
using Status = WorldObservationStatus;
using Reason = WorldObservationReason;
using Vector = conservation::ConservationVector3;
constexpr float StepSeconds = 1.0f / 60.0f;
constexpr std::uint64_t RunId = 7;
constexpr Vector Origin{1, 0, 0};

Entity CreateBody(Scene& scene)
{
    TransformComponent transform;
    RigidBodyComponent body;
    body.SetMass(2.0f);
    body.LinearVelocity = {1, 2, 0};
    body.UseGravity = false;
    body.AllowSleep = false;
    body.LinearDamping = 0.0f;
    body.AngularDamping = 0.0f;
    ColliderComponent collider;
    collider.Type = ColliderType::Sphere;
    collider.Radius = 1.0f;
    return scene.GetPhysicsWorld().CreateCenterOfMassBody(scene, transform, body, collider);
}

bool SameValues(const conservation::ConservationSnapshot& a, const conservation::ConservationSnapshot& b)
{
    for (const auto quantity : {Quantity::Mass, Quantity::LinearMomentum, Quantity::AngularMomentum, Quantity::Energy})
    {
        const auto& left = *a.Find(quantity);
        const auto& right = *b.Find(quantity);
        if (left.m_Validity != right.m_Validity || left.m_Coverage != right.m_Coverage
            || left.m_Value != right.m_Value || left.m_DefinitionId != right.m_DefinitionId)
        {
            return false;
        }
    }
    return a.FindEnergyTerm(conservation::EnergyTerm::Kinetic)->m_Value
        == b.FindEnergyTerm(conservation::EnergyTerm::Kinetic)->m_Value;
}

bool HasEndpoints(const WorldObservationInterval& interval, std::uint64_t tick)
{
    if (interval.m_Before.has_value() == false || interval.m_After.has_value() == false)
    {
        return false;
    }
    const auto& before = interval.m_Before->m_Snapshot.GetStamp();
    const auto& after = interval.m_After->m_Snapshot.GetStamp();
    return before.m_Phase == Phase::Before && after.m_Phase == Phase::After
        && before.m_Context.m_Tick == tick && after.m_Context.m_Tick == tick + 1
        && before.m_Context.m_TimeSeconds == tick * static_cast<double>(StepSeconds)
        && after.m_Context.m_TimeSeconds == (tick + 1) * static_cast<double>(StepSeconds)
        && before.m_Epoch == after.m_Epoch && before.m_RunId == RunId && after.m_RunId == RunId
        && before.m_Context.m_AngularMomentumOrigin == Origin && after.m_Context.m_AngularMomentumOrigin == Origin;
}

class Participant final : public SoftBodySimulationParticipant
{
public:
    void SimulateSoftBody(float) override
    {
        ++m_Steps;
        if (m_pInvalidParent != nullptr)
        {
            m_pInvalidParent->Scale.x = 0.0f;
        }
        if (m_pInvalidBody != nullptr)
        {
            m_pInvalidBody->AngularVelocity.x = std::numeric_limits<float>::quiet_NaN();
        }
        if (m_pWorldToDisable != nullptr)
        {
            m_pWorldToDisable->DisableRigidBodyObservation();
        }
    }

    void SynchronizeSoftBodyOutput() override
    {
        ++m_Synchronizations;
    }

    TransformComponent* m_pInvalidParent = nullptr;
    RigidBodyComponent* m_pInvalidBody = nullptr;
    PhysicsSimulationWorld* m_pWorldToDisable = nullptr;
    int m_Steps = 0;
    int m_Synchronizations = 0;
};

struct Timing
{
    double m_P95 = 0.0;
    double m_Max = 0.0;
    AllocationMeasurement m_Allocations;
};

Timing Measure(Scene& scene)
{
    auto& world = scene.GetPhysicsSimulationWorld();
    for (int i = 0; i < 30; ++i)
    {
        world.StepSimulation(scene, StepSeconds);
    }
    Timing timing;
    std::array<double, 1000> elapsed;
    {
        AllocationMeasurementScope scope(timing.m_Allocations);
        for (auto& value : elapsed)
        {
            const auto start = std::chrono::steady_clock::now();
            world.StepSimulation(scene, StepSeconds);
            value = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
        }
    }
    std::sort(elapsed.begin(), elapsed.end());
    timing.m_P95 = elapsed[949];
    timing.m_Max = elapsed.back();
    return timing;
}

void PrintTiming(const char* pName, const Timing& timing)
{
    std::cout << "W07 " << pName << " p95_us=" << timing.m_P95 << " max_us=" << timing.m_Max;
    if (timing.m_Allocations.Available)
    {
        std::cout << " allocations=" << timing.m_Allocations.Count << " bytes=" << timing.m_Allocations.Bytes;
    }
    else
    {
        std::cout << " allocations=unavailable";
    }
    std::cout << '\n';
}

bool MeasureObservation()
{
    Scene baseline;
    Scene disabled;
    Scene enabled;
    Entity reference = CreateBody(baseline);
    Entity off = CreateBody(disabled);
    Entity on = CreateBody(enabled);
    auto& offWorld = disabled.GetPhysicsSimulationWorld();
    auto& onWorld = enabled.GetPhysicsSimulationWorld();
    if (offWorld.EnableRigidBodyObservation(disabled, off, RunId, Origin) == false
        || onWorld.EnableRigidBodyObservation(enabled, on, RunId, Origin) == false)
    {
        return false;
    }
    offWorld.DisableRigidBodyObservation();
    const auto control = Measure(baseline);
    const auto inactive = Measure(disabled);
    const auto active = Measure(enabled);
    PrintTiming("baseline", control);
    PrintTiming("disabled", inactive);
    PrintTiming("enabled", active);
    const auto stats = onWorld.GetRigidBodyObservationStatistics(enabled);
    const auto& expected = reference.GetComponent<RigidBodyComponent>();
    const auto& observed = on.GetComponent<RigidBodyComponent>();
    const auto& unobserved = off.GetComponent<RigidBodyComponent>();
    return stats.m_Samples == 2060 && stats.m_Count == ConservationObservationController::HistoryCapacity
        && stats.m_Discarded == 1030 - ConservationObservationController::HistoryCapacity
        && offWorld.GetRigidBodyObservationStatistics(disabled).m_Samples == 0
        && offWorld.GetRigidBodyObservation(disabled).has_value() == false
        && expected.LinearVelocity == observed.LinearVelocity && expected.LinearVelocity == unobserved.LinearVelocity
        && expected.AngularVelocity == observed.AngularVelocity && expected.AngularVelocity == unobserved.AngularVelocity
        && reference.GetComponent<TransformComponent>().Position == on.GetComponent<TransformComponent>().Position
        && reference.GetComponent<TransformComponent>().Position == off.GetComponent<TransformComponent>().Position
        && baseline.GetPhysicsWorld().GetFrameAllocatorStatistics().LastFrameAllocationCount
            == disabled.GetPhysicsWorld().GetFrameAllocatorStatistics().LastFrameAllocationCount;
}
}

bool RunConservationWorldSelfTests()
{
    int failures = 0;
    const auto check = [&](bool passed, const char* pName)
    {
        if (passed == false)
        {
            ++failures;
            std::cerr << "Conservation World failed: " << pName << '\n';
        }
    };
    Scene scene;
    auto& world = scene.GetPhysicsSimulationWorld();
    Entity target = CreateBody(scene);
    check(world.EnableRigidBodyObservation(scene, target, RunId, Origin), "W01 enable");
    conservation::ConservationCollector independent(4);
    conservation::ConservationObservationStamp stamp;
    stamp.m_Context.m_Scope = {RunId, target.GetHandle().Value(), conservation::ConservationBoundary::Open};
    stamp.m_Context.m_FrameId = RunId;
    stamp.m_Context.m_AngularMomentumOrigin = Origin;
    stamp.m_RunId = RunId;
    stamp.m_Epoch = 1;
    const auto first = ObserveRigidBody(scene, target, stamp, 1, independent);
    world.Step(scene, StepSeconds);
    stamp.m_Context.m_Tick = 1;
    stamp.m_Context.m_TimeSeconds = StepSeconds;
    stamp.m_StateGeneration = 1;
    stamp.m_Phase = Phase::After;
    const auto last = ObserveRigidBody(scene, target, stamp, 1, independent);
    const auto interval = world.GetRigidBodyObservation(scene);
    check(interval && interval->m_Status == Status::Observed && HasEndpoints(*interval, 0)
        && SameValues(first.m_Snapshot, interval->m_Before->m_Snapshot)
        && SameValues(last.m_Snapshot, interval->m_After->m_Snapshot)
        && interval->MatchesAfter(stamp), "W01 independent endpoints");
    for (const float dt : {0.0f, -StepSeconds, std::numeric_limits<float>::quiet_NaN()})
    {
        world.StepSimulation(scene, dt);
        const auto rejected = world.GetRigidBodyObservation(scene);
        check(rejected && rejected->m_Status == Status::InputRejected
            && rejected->m_Reason == Reason::InvalidDeltaTime && !rejected->m_Before && !rejected->m_After,
            "W02 invalid time");
    }
    Entity parent = scene.CreateEntity("Invalid parent");
    Entity child = scene.CreateEntity("Child");
    check(scene.SetEntityParent(child.GetHandle(), parent.GetHandle())
        && scene.EnableLocalTransform(child.GetHandle()) && scene.EvaluateWorldTransforms(), "W02 setup");
    auto& parentTransform = parent.GetComponent<TransformComponent>();
    parentTransform.Scale.x = 0.0f;
    const auto position = target.GetComponent<TransformComponent>().Position;
    world.StepSimulation(scene, StepSeconds);
    const auto rejected = world.GetRigidBodyObservation(scene);
    check(rejected && rejected->m_Status == Status::InputRejected && rejected->m_Reason == Reason::InputTransform
        && target.GetComponent<TransformComponent>().Position == position, "W02 invalid transform");
    parentTransform.Scale.x = 1.0f;
    Participant participant;
    auto& soft = world.GetSoftBodyWorld();
    check(soft.RegisterSimulationParticipant(participant), "W03 register");
    participant.m_pInvalidParent = &parentTransform;
    world.StepSimulation(scene, StepSeconds);
    const auto partial = world.GetRigidBodyObservation(scene);
    check(partial && partial->m_Status == Status::Partial && partial->m_Reason == Reason::OutputTransform
        && partial->m_Before && !partial->m_After
        && partial->m_Before->m_Snapshot.GetStamp().m_Context.m_Tick == 1
        && target.GetComponent<TransformComponent>().Position != position, "W03 partial update");
    participant.m_pInvalidParent = nullptr;
    parentTransform.Scale.x = 1.0f;
    check(soft.UnregisterSimulationParticipant(participant), "W03 unregister");
    world.StepSimulation(scene, StepSeconds);
    const auto recovered = world.GetRigidBodyObservation(scene);
    check(recovered && HasEndpoints(*recovered, 2) && recovered->m_Status == Status::Observed, "W03 recovery");

    Scene catchUp;
    auto& catchWorld = catchUp.GetPhysicsSimulationWorld();
    Entity catchTarget = CreateBody(catchUp);
    Participant counter;
    check(catchWorld.EnableRigidBodyObservation(catchUp, catchTarget, RunId, Origin)
        && catchWorld.GetSoftBodyWorld().RegisterSimulationParticipant(counter), "W04 setup");
    catchUp.OnUpdate(3.25f * catchUp.GetFixedPhysicsDeltaTime());
    check(counter.m_Steps == 3 && counter.m_Synchronizations == 1
        && catchWorld.GetRigidBodyObservationStatistics(catchUp).m_Count == 3, "W04 step count");
    for (std::size_t age = 0; age < 3; ++age)
    {
        const auto item = catchWorld.GetRigidBodyObservation(catchUp, age);
        check(item && HasEndpoints(*item, 2 - age) && item->m_Status == Status::Partial
            && item->m_Reason == Reason::UnconfirmedDomain, "W04 independent intervals");
    }
    check(catchWorld.GetSoftBodyWorld().UnregisterSimulationParticipant(counter), "W04 unregister");

    if (!recovered || !recovered->m_After || !interval || !interval->m_After)
    {
        return false;
    }
    const auto oldStamp = recovered->m_After->m_Snapshot.GetStamp();
    scene.DestroyEntity(target);
    check(!world.GetRigidBodyObservation(scene) && !world.GetRigidBodyObservation(scene, 1)
        && world.GetRigidBodyObservationStatistics(scene).m_Count == 0, "W05 stale history");
    Entity replacement = CreateBody(scene);
    check(replacement.GetIndex() == target.GetIndex() && replacement.GetGeneration() != target.GetGeneration()
        && world.EnableRigidBodyObservation(scene, target, RunId, Origin) == false
        && world.EnableRigidBodyObservation(scene, replacement, RunId, Origin), "W05 replacement");
    world.StepSimulation(scene, StepSeconds);
    const auto fresh = world.GetRigidBodyObservation(scene);
    check(fresh && HasEndpoints(*fresh, 3) && fresh->m_After->m_Snapshot.GetStamp().m_Epoch != oldStamp.m_Epoch
        && !world.GetRigidBodyObservation(scene, 1), "W05 new epoch");
    if (!fresh || !fresh->m_After)
    {
        return false;
    }
    world.DisableRigidBodyObservation();
    check(!world.GetRigidBodyObservation(scene) && world.EnableRigidBodyObservation(scene, replacement, RunId, Origin),
        "W05 re-register");
    world.StepSimulation(scene, StepSeconds);
    const auto rebuilt = world.GetRigidBodyObservation(scene);
    check(rebuilt && HasEndpoints(*rebuilt, 4)
        && rebuilt->m_After->m_Snapshot.GetStamp().m_Epoch != fresh->m_After->m_Snapshot.GetStamp().m_Epoch,
        "W05 registry reset");
    if (!rebuilt || !rebuilt->m_After)
    {
        return false;
    }
    scene.OnDestroy();
    check(!world.GetRigidBodyObservation(scene) && world.GetRigidBodyObservationStatistics(scene).m_Count == 0,
        "W05 scene reset");

    // 遅延した結果は過去の観測点のstampを持つ。診断用の待機や読戻しは要求しない。
    auto delayed = interval->m_After->m_Snapshot.GetStamp();
    ++delayed.m_StateGeneration;
    check(!interval->MatchesAfter(delayed), "W06 unrelated generation");
    delayed = interval->m_After->m_Snapshot.GetStamp();
    ++delayed.m_Context.m_Tick;
    check(!interval->MatchesAfter(delayed) && !rebuilt->MatchesAfter(oldStamp), "W06 old tick");
    check(MeasureObservation(), "W07 on/off");

    Scene invalid;
    auto& invalidWorld = invalid.GetPhysicsSimulationWorld();
    Entity invalidTarget = CreateBody(invalid);
    check(invalidWorld.EnableRigidBodyObservation(invalid, invalidTarget, RunId, Origin)
        && !invalidWorld.EnableRigidBodyObservation(invalid, invalidTarget, RunId, Origin)
        && !invalidWorld.EnableRigidBodyObservation(invalid, replacement, RunId, Origin), "W08 alias");
    Participant fault;
    fault.m_pInvalidBody = &invalidTarget.GetComponent<RigidBodyComponent>();
    check(invalidWorld.GetSoftBodyWorld().RegisterSimulationParticipant(fault), "W08 register");
    invalidWorld.StepSimulation(invalid, StepSeconds);
    const auto mixed = invalidWorld.GetRigidBodyObservation(invalid);
    check(mixed && mixed->m_Status == Status::Partial && mixed->m_Reason == Reason::TargetObservation
        && mixed->m_After && mixed->m_After->m_Snapshot.Find(Quantity::Mass)->m_Coverage
            == conservation::Coverage::Complete
        && mixed->m_After->m_Snapshot.Find(Quantity::LinearMomentum)->m_Coverage == conservation::Coverage::Complete
        && mixed->m_After->m_Snapshot.Find(Quantity::AngularMomentum)->m_Validity
            == conservation::ConservationValidity::NonFinite
        && !mixed->MatchesAfter(mixed->m_After->m_Snapshot.GetStamp()), "W08 partial quantity");
    fault.m_pInvalidBody->AngularVelocity = {};
    fault.m_pInvalidBody = nullptr;
    fault.m_pWorldToDisable = &invalidWorld;
    invalidWorld.StepSimulation(invalid, StepSeconds);
    check(!invalidWorld.GetRigidBodyObservation(invalid) && invalidWorld.GetSoftBodyWorld().UnregisterSimulationParticipant(fault),
        "W05 disable during step");

    if (failures == 0)
    {
        std::cout << "Conservation World self-tests passed (W01 through W08).\n";
    }
    return failures == 0;
}
}
