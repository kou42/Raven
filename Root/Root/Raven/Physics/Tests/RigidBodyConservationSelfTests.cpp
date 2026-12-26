#include "Raven/Physics/Tests/RigidBodyConservationSelfTests.h"

#include "Raven/Physics/Conservation/Balance/ConservationBudget.h"
#include "Raven/Physics/RigidBodyConservation.h"
#include "Raven/Physics/RigidBodyMassProperties.h"
#include "Raven/Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

namespace Raven::ph::tests
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Vector = conservation::ConservationVector3;
using Coverage = conservation::Coverage;
using Phase = conservation::ObservationPhase;
using Error = RigidBodyObservationError;
using Snapshot = conservation::ConservationSnapshot;
constexpr conservation::ConservationTolerance Tolerance{1e-6, 2e-5};
constexpr float QuarterTurn = std::numbers::pi_v<float> / 2.0f;

bool Near(double actual, double reference)
{
    return std::isfinite(actual)
        && std::abs(actual - reference) <= Tolerance.m_Absolute + Tolerance.m_Relative * std::abs(reference);
}

bool Near(Vector actual, Vector reference)
{
    return Near(actual.m_X, reference.m_X) && Near(actual.m_Y, reference.m_Y) && Near(actual.m_Z, reference.m_Z);
}

Entity CreateBody(Scene& scene, ColliderType shape, math::Vec3 position = {}, math::Vec3 offset = {},
    float angle = 0.0f, float mass = 2.0f)
{
    TransformComponent transform;
    transform.Position = position;
    transform.Rotation.z = angle;
    RigidBodyComponent body;
    body.SetMass(mass);
    body.UseGravity = false;
    body.AllowSleep = false;
    body.LinearDamping = 0.0f;
    body.AngularDamping = 0.0f;
    ColliderComponent collider;
    collider.Type = shape;
    collider.Offset = offset;
    collider.Radius = 1.0f;
    collider.HalfExtents = {1, 2, 3};
    return scene.GetPhysicsWorld().CreateCenterOfMassBody(scene, transform, body, collider);
}

RigidBodyObservation Sample(const Scene& scene, Entity entity, conservation::ConservationCollector& collector,
    Vector origin = {}, std::uint64_t tick = 0, double seconds = 0.0)
{
    conservation::ConservationObservationStamp stamp;
    stamp.m_Context.m_Scope = {1, entity.GetHandle().Value(), conservation::ConservationBoundary::Closed};
    stamp.m_Context.m_FrameId = 1;
    stamp.m_Context.m_AngularMomentumOrigin = origin;
    stamp.m_Context.m_Tick = tick;
    stamp.m_Context.m_TimeSeconds = seconds;
    stamp.m_RunId = 1;
    stamp.m_Epoch = 1;
    stamp.m_StateGeneration = tick;
    stamp.m_Phase = tick == 0 ? Phase::Before : Phase::After;
    return ObserveRigidBody(scene, entity, stamp, 1, collector);
}

bool Complete(const Snapshot& snapshot, Quantity quantity)
{
    const auto* pResult = snapshot.Find(quantity);
    return pResult->m_Coverage == Coverage::Complete
        && pResult->m_Validity == conservation::ConservationValidity::Valid;
}

bool Matches(const Snapshot& snapshot, Quantity quantity, Vector reference)
{
    return Complete(snapshot, quantity) && Near(std::get<Vector>(snapshot.Find(quantity)->m_Value), reference);
}

bool Kinetic(const Snapshot& snapshot, double reference)
{
    const auto& kinetic = *snapshot.FindEnergyTerm(conservation::EnergyTerm::Kinetic);
    return kinetic.m_Coverage == Coverage::Complete && Near(std::get<double>(kinetic.m_Value), reference)
        && snapshot.Find(Quantity::Energy)->m_Coverage == Coverage::Partial;
}

bool CheckImpulse(const Snapshot& before, const Snapshot& after, Quantity quantity, Vector expected)
{
    conservation::BudgetExchange exchange;
    exchange.m_Before = before.GetStamp();
    exchange.m_After = after.GetStamp();
    exchange.m_Quantity = quantity;
    exchange.m_DefinitionId = before.Find(quantity)->m_DefinitionId;
    exchange.m_MembershipGeneration = before.GetMembershipGeneration();
    exchange.m_In = {Vector{}, conservation::ConservationValidity::Valid};
    exchange.m_Out = exchange.m_In;
    exchange.m_Sink = exchange.m_In;
    exchange.m_Source = {expected, conservation::ConservationValidity::Valid};
    const auto result = conservation::EvaluateBudget({before, after, exchange}, Tolerance);
    return result.m_Verdict == conservation::ConservationVerdict::Pass
        && result.m_Residual.has_value() && Near(std::get<Vector>(*result.m_Residual), {});
}

struct Drift
{
    double m_Max = 0.0;
    double m_End = 0.0;
    double m_SumSquares = 0.0;

    void Add(double residual)
    {
        m_End = std::abs(residual);
        m_Max = std::max(m_Max, m_End);
        m_SumSquares += residual * residual;
    }

    void Print(const char* pName, int steps) const
    {
        std::cout << ' ' << pName << "(max,end,rms)=" << m_Max << ',' << m_End << ','
            << std::sqrt(m_SumSquares / steps);
    }
};

double Difference(Vector a, Vector b)
{
    return std::hypot(a.m_X - b.m_X, a.m_Y - b.m_Y, a.m_Z - b.m_Z);
}

bool MeasureDrift(const char* pName, int frequency, math::Vec3 velocity, math::Vec3 angular,
    bool hasGravity = false, float damping = 0.0f)
{
    Scene scene;
    auto& world = scene.GetPhysicsWorld();
    Entity entity = CreateBody(scene, ColliderType::Box, {}, {}, 0.0f, 3.0f);
    auto& body = entity.GetComponent<RigidBodyComponent>();
    body.LinearVelocity = velocity;
    body.AngularVelocity = angular;
    body.UseGravity = hasGravity;
    body.LinearDamping = damping;
    body.AngularDamping = damping;
    conservation::ConservationCollector collector(4);
    const auto initial = Sample(scene, entity, collector);
    if (initial.m_Error != Error::None)
    {
        return false;
    }
    const auto& first = initial.m_Snapshot;
    // 初期姿勢は単位回転。半辺(1,2,3)、質量3のBoxの主慣性は(13,10,5)。
    // 初期値をアダプターから再利用すると、一定の計算誤差が長時間測定で相殺される。
    const Vector momentum{3.0 * velocity.x, 3.0 * velocity.y, 3.0 * velocity.z};
    const Vector angularMomentum{13.0 * angular.x, 10.0 * angular.y, 5.0 * angular.z};
    const double kinetic = 0.5 * (momentum.m_X * velocity.x + momentum.m_Y * velocity.y
        + momentum.m_Z * velocity.z + angularMomentum.m_X * angular.x
        + angularMomentum.m_Y * angular.y + angularMomentum.m_Z * angular.z);
    if (Matches(first, Quantity::LinearMomentum, momentum) == false
        || Matches(first, Quantity::AngularMomentum, angularMomentum) == false
        || Kinetic(first, kinetic) == false)
    {
        return false;
    }
    const int steps = 10 * frequency;
    const float dt = 1.0f / frequency;
    Drift mass;
    Drift linear;
    Drift rotation;
    Drift energy;
    for (int step = 1; step <= steps; ++step)
    {
        world.Step(scene, dt);
        const auto measured = Sample(scene, entity, collector, {}, step, static_cast<double>(step) / frequency);
        const auto& snapshot = measured.m_Snapshot;
        if (measured.m_Error != Error::None || snapshot.Find(Quantity::Energy)->m_Coverage != Coverage::Partial)
        {
            return false;
        }
        mass.Add(std::get<double>(snapshot.Find(Quantity::Mass)->m_Value) - 3.0);
        linear.Add(Difference(std::get<Vector>(snapshot.Find(Quantity::LinearMomentum)->m_Value), momentum));
        rotation.Add(Difference(std::get<Vector>(snapshot.Find(Quantity::AngularMomentum)->m_Value), angularMomentum));
        energy.Add(std::get<double>(snapshot.FindEnergyTerm(conservation::EnergyTerm::Kinetic)->m_Value) - kinetic);
    }
    // 重力・減衰のあるケースは初期値との差を記録する。外部交換を観測していないため収支判定は行わない。
    std::cout << pName << " dt=1/" << frequency << " steps=" << steps;
    mass.Print("M", steps);
    linear.Print("P", steps);
    rotation.Print("L", steps);
    energy.Print("K", steps);
    std::cout << '\n';
    if (hasGravity || damping > 0.0f)
    {
        return true;
    }
    // 自由運動では、10秒間の変化を初期値の0.1%以内に収める。Lの0.1%は、姿勢の更新ごとに残るfloatの丸めを含む。
    constexpr double relativeTolerance = 1e-3;
    const double angularScale = std::hypot(angularMomentum.m_X, angularMomentum.m_Y, angularMomentum.m_Z);
    return mass.m_Max == 0.0 && linear.m_Max <= relativeTolerance * std::hypot(momentum.m_X, momentum.m_Y, momentum.m_Z)
        && rotation.m_Max <= relativeTolerance * angularScale && energy.m_Max <= relativeTolerance * kinetic;
}

// 軸対称の剛体は、角速度が角運動量のまわりを |L| / I1 で歳差運動する。その厳密解との差を返す。
double MeasurePrecessionError(int frequency, CenterOfMassMode mode)
{
    // 半辺(1,1,2)、質量3の主慣性は(5,5,2)。
    constexpr double transverse = 5.0;
    constexpr double axial = 2.0;
    const math::Vec3 initial{1, 0, 2};
    Scene scene;
    auto& world = scene.GetPhysicsWorld();
    Entity entity = CreateBody(scene, ColliderType::Box, {}, {}, 0.0f, 3.0f);
    entity.GetComponent<ColliderComponent>().HalfExtents = {1, 1, 2};
    world.SetCenterOfMassMode(scene, entity, mode);
    auto& body = entity.GetComponent<RigidBodyComponent>();
    body.AngularVelocity = initial;
    body.UseGravity = false;
    body.LinearDamping = 0.0f;
    body.AngularDamping = 0.0f;
    for (int step = 0; step < frequency; ++step)
    {
        world.Step(scene, 1.0f / static_cast<float>(frequency));
    }
    // 1秒後の角速度をロドリゲスの公式で求める。
    using MathDVec3 = math::DVec3;
    const MathDVec3 omega{initial.x, initial.y, initial.z};
    const MathDVec3 momentum{transverse * omega.x, transverse * omega.y, axial * omega.z};
    const MathDVec3 axis = momentum * (1.0 / momentum.Length());
    const double angle = momentum.Length() / transverse;
    const MathDVec3 expected = omega * std::cos(angle) + MathDVec3::Cross(axis, omega) * std::sin(angle)
        + axis * (MathDVec3::Dot(axis, omega) * (1.0 - std::cos(angle)));
    const MathDVec3 actual{body.AngularVelocity.x, body.AngularVelocity.y, body.AngularVelocity.z};
    return (actual - expected).Length();
}

bool TestPrecession(CenterOfMassMode mode)
{
    // 中点法の誤差は時間刻みの2乗に比例するため、刻みを半分にすると約1/4になる。
    constexpr double minimumRatio = 3.5;
    constexpr double maximumError = 1e-2;
    const double coarse = MeasurePrecessionError(15, mode);
    const double fine = MeasurePrecessionError(30, mode);
    std::cout << "R10 precession error dt=1/15:" << coarse << " dt=1/30:" << fine << '\n';
    return coarse <= maximumError && coarse >= minimumRatio * fine;
}

bool KeepsKinematicSpin()
{
    Scene scene;
    Entity entity = CreateBody(scene, ColliderType::Box, {}, {}, 0.0f, 3.0f);
    auto& body = entity.GetComponent<RigidBodyComponent>();
    body.Type = BodyType::Kinematic;
    body.AngularVelocity = {1, 2, 3};
    constexpr int stepCount = 60;
    for (int step = 0; step < stepCount; ++step)
    {
        scene.GetPhysicsWorld().Step(scene, 1.0f / stepCount);
    }
    return body.AngularVelocity == math::Vec3{1, 2, 3} && entity.GetComponent<TransformComponent>().Rotation != math::Vec3{};
}
}

bool RunRigidBodyConservationSelfTests()
{
    int failures = 0;
    const auto check = [&](bool passed, const char* pName)
    {
        if (passed == false)
        {
            ++failures;
            std::cerr << "Rigid Body Conservation failed: " << pName << '\n';
        }
    };
    conservation::ConservationCollector collector(4);
    Scene scene;
    auto& world = scene.GetPhysicsWorld();
    Entity sphere = CreateBody(scene, ColliderType::Sphere, {1, 0, 0});
    auto& body = sphere.GetComponent<RigidBodyComponent>();
    body.LinearVelocity = {1, 2, 0};
    const auto translation = Sample(scene, sphere, collector);
    check(translation.m_Error == Error::None && Complete(translation.m_Snapshot, Quantity::Mass)
        && Near(std::get<double>(translation.m_Snapshot.Find(Quantity::Mass)->m_Value), 2.0)
        && Matches(translation.m_Snapshot, Quantity::LinearMomentum, {2, 4, 0})
        && Kinetic(translation.m_Snapshot, 5.0), "R01");
    body.LinearVelocity = {};
    body.AngularVelocity = {0, 0, 3};
    const auto spin = Sample(scene, sphere, collector, {1, 0, 0});
    check(spin.m_WorldInertia && Near(spin.m_WorldInertia->m_ZZ, 0.8)
        && Matches(spin.m_Snapshot, Quantity::AngularMomentum, {0, 0, 2.4})
        && Kinetic(spin.m_Snapshot, 3.6), "R02");
    body.LinearVelocity = {1, 2, 0};
    const auto combined = Sample(scene, sphere, collector);
    check(Matches(combined.m_Snapshot, Quantity::AngularMomentum, {0, 0, 6.4})
        && Kinetic(combined.m_Snapshot, 8.6), "R03");
    Entity box = CreateBody(scene, ColliderType::Box, {}, {}, QuarterTurn, 3.0f);
    auto& boxBody = box.GetComponent<RigidBodyComponent>();
    boxBody.AngularVelocity = {1, 0, 0};
    const auto rotated = Sample(scene, box, collector);
    check(rotated.m_WorldInertia && Near(rotated.m_WorldInertia->m_XX, 10.0)
        && Near(rotated.m_WorldInertia->m_YY, 13.0) && Near(rotated.m_WorldInertia->m_ZZ, 5.0)
        && Matches(rotated.m_Snapshot, Quantity::AngularMomentum, {10, 0, 0})
        && Kinetic(rotated.m_Snapshot, 5.0) && boxBody.OrientationInitialized == false, "R04");

    boxBody.Orientation = math::Quat::FromAxisAngle({0, 0, 1}, QuarterTurn);
    boxBody.OrientationInitialized = true;
    box.GetComponent<TransformComponent>().Rotation = {};
    check(Matches(Sample(scene, box, collector).m_Snapshot, Quantity::AngularMomentum, {10, 0, 0})
        && box.GetComponent<TransformComponent>().Rotation == math::Vec3{}, "R04 quaternion authority");
    for (const auto shape : {ColliderType::Box, ColliderType::Capsule, ColliderType::Sphere})
    {
        Entity offset = CreateBody(scene, shape, {2, 3, 0}, {1, 0, 0}, QuarterTurn);
        check(Sample(scene, offset, collector).m_Error == Error::InvalidCenterOfMass, "R07 offset Legacy");
        check(world.SetCenterOfMassMode(scene, offset, CenterOfMassMode::ShapeCenter)
            == CenterOfMassChangeResult::Applied, "R05 activation");
        auto& offsetBody = offset.GetComponent<RigidBodyComponent>();
        offsetBody.LinearVelocity = {1, 2, 0};
        offsetBody.AngularVelocity = {1, 0, 0};
        const auto sample = Sample(scene, offset, collector);
        const Vector center = shape == ColliderType::Sphere ? Vector{3, 3, 0} : Vector{2, 4, 0};
        const double inertia = shape == ColliderType::Sphere ? 0.8
            : (shape == ColliderType::Box ? 20.0 / 3.0 : 1.0);
        check(sample.m_Center && Near(*sample.m_Center, center)
            && Matches(sample.m_Snapshot, Quantity::AngularMomentum,
                {inertia, 0, center.m_X * 4 - center.m_Y * 2}), "R05 center");
        const auto shifted = Sample(scene, offset, collector, {1, 0, 0});
        check(Matches(shifted.m_Snapshot, Quantity::AngularMomentum,
            {inertia, 0, center.m_X * 4 - center.m_Y * 2 - 4}), "R05 origin");
        check(offsetBody.GetCenterOfMassMode() == CenterOfMassMode::ShapeCenter
            && offsetBody.LinearVelocity == math::Vec3{1, 2, 0}
            && offsetBody.AngularVelocity == math::Vec3{1, 0, 0}
            && offsetBody.OrientationInitialized == false, "R07 read-only");
        offset.GetComponent<ColliderComponent>().Offset = {};
        check(Sample(scene, offset, collector).m_Error == Error::InvalidCenterOfMass, "R07 changed configuration");
    }

    Entity target = CreateBody(scene, ColliderType::Sphere, {0, 0, 0});
    const auto before = Sample(scene, target, collector);
    world.AddImpulseAtPoint(scene, target, {0, 4, 0}, {1, 0, 0});
    const auto after = Sample(scene, target, collector, {}, 1, 1.0);
    check(before.m_Center == after.m_Center && before.m_WorldInertia && after.m_WorldInertia
        && target.GetComponent<TransformComponent>().Position == math::Vec3{}
        && CheckImpulse(before.m_Snapshot, after.m_Snapshot, Quantity::LinearMomentum, {0, 4, 0})
        && CheckImpulse(before.m_Snapshot, after.m_Snapshot, Quantity::AngularMomentum, {0, 0, 4})
        && Matches(after.m_Snapshot, Quantity::LinearMomentum, {0, 4, 0})
        && Matches(after.m_Snapshot, Quantity::AngularMomentum, {0, 0, 4}), "R06 impulse");

    Entity unsupported = CreateBody(scene, ColliderType::Box);
    unsupported.GetComponent<ColliderComponent>().Type = ColliderType::StaticMesh;
    check(Sample(scene, unsupported, collector).m_Error == Error::UnsupportedShape, "R07 mesh");
    Entity compound = CreateBody(scene, ColliderType::Box);
    Entity child = scene.CreateEntity("Compound child");
    check(scene.SetEntityParent(child.GetHandle(), compound.GetHandle())
        && Sample(scene, compound, collector).m_Error == Error::UnsupportedHierarchy, "R07 compound");
    Entity invalid = CreateBody(scene, ColliderType::Sphere);
    auto& invalidBody = invalid.GetComponent<RigidBodyComponent>();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    invalidBody.Mass = nan;
    check(Sample(scene, invalid, collector).m_Error == Error::InvalidMassProperties, "R09 mass");
    invalidBody.SetMass(2.0f);
    invalidBody.InverseMass = 0.0f;
    check(Sample(scene, invalid, collector).m_Error == Error::InvalidMassProperties, "R09 inverse mass");
    invalidBody.SetMass(2.0f);
    invalidBody.LinearVelocity.x = nan;
    const auto nonFinite = Sample(scene, invalid, collector);
    check(nonFinite.m_Error == Error::InvalidVelocity && Complete(nonFinite.m_Snapshot, Quantity::Mass)
        && nonFinite.m_Snapshot.Find(Quantity::LinearMomentum)->m_Validity
            == conservation::ConservationValidity::NonFinite, "R09 velocity");
    invalidBody.LinearVelocity = {};
    invalidBody.OrientationInitialized = true;
    invalidBody.Orientation = {0, 0, 0, 0};
    check(Sample(scene, invalid, collector).m_Error == Error::InvalidPose, "R09 zero quaternion");
    invalidBody.Orientation = {0, 0, nan, 1};
    check(Sample(scene, invalid, collector).m_Error == Error::InvalidPose, "R09 non-finite pose");
    invalidBody.Orientation = math::Quat::Identity();
    invalidBody.IsSleeping = true;
    check(Complete(Sample(scene, invalid, collector).m_Snapshot, Quantity::Mass), "R09 sleeping");
    for (const auto type : {BodyType::Static, BodyType::Kinematic})
    {
        invalidBody.Type = type;
        const auto sample = Sample(scene, invalid, collector);
        check(sample.m_Error == Error::UnsupportedBodyType
            && sample.m_Snapshot.Find(Quantity::Mass)->m_Coverage == Coverage::Unsupported
            && invalidBody.Mass == 2.0f, "R09 excluded");
    }
    scene.DestroyEntity(invalid);
    const auto replacement = CreateBody(scene, ColliderType::Sphere);
    check(Sample(scene, invalid, collector).m_Error == Error::MissingEntity
        && Sample(scene, replacement, collector).m_Error == Error::None, "R09 destroyed");

    Entity capsule = CreateBody(scene, ColliderType::Capsule);
    const auto& capsuleBody = capsule.GetComponent<RigidBodyComponent>();
    const auto& collider = capsule.GetComponent<ColliderComponent>();
    const auto legacy = ComputeRigidBodyMassProperties(&capsuleBody, &collider);
    const auto exact = ComputeRigidBodyMassProperties(&capsuleBody, &collider, CapsuleInertiaModel::Exact);
    const auto observed = Sample(scene, capsule, collector);
    check(legacy.m_Value && exact.m_Value && observed.m_WorldInertia
        && Near(observed.m_WorldInertia->m_XX, legacy.m_Value->m_InertiaAtCenter.m_XX)
        && Near(legacy.m_Value->m_InertiaAtCenter.m_XX, exact.m_Value->m_InertiaAtCenter.m_XX) == false,
        "R10 capsule model");
    if (legacy.m_Value && exact.m_Value)
    {
        std::cout << "R10 capsule Ixx legacy=" << legacy.m_Value->m_InertiaAtCenter.m_XX
            << " exact=" << exact.m_Value->m_InertiaAtCenter.m_XX << '\n';
    }
    for (const int frequency : {60, 120, 240})
    {
        check(MeasureDrift("R08 translation", frequency, {1, 2, 0}, {}), "R08 translation");
        check(MeasureDrift("R08 principal", frequency, {}, {1, 0, 0}), "R08 principal");
        check(MeasureDrift("R10 RB06", frequency, {}, {1, 2, 3}), "R10 RB06");
    }
    check(TestPrecession(CenterOfMassMode::LegacyOrigin), "R10 precession");
    check(TestPrecession(CenterOfMassMode::ShapeCenter), "R10 precession with shape center");
    check(KeepsKinematicSpin(), "R10 kinematic spin");
    check(MeasureDrift("R10 gravity", 60, {}, {}, true), "R10 gravity");
    check(MeasureDrift("R10 damping", 60, {1, 2, 0}, {1, 0, 0}, false, 0.1f), "R10 damping");

    if (failures == 0)
    {
        std::cout << "Rigid Body Conservation self-tests passed (R01 through R10).\n";
    }
    return failures == 0;
}

}
