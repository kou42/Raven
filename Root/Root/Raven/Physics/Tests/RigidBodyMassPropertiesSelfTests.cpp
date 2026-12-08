#include "Raven/Physics/Tests/RigidBodyMassPropertiesSelfTests.h"

#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Physics/RigidBodyMassProperties.h"
#include "Raven/Scene/Scene.h"

#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

namespace Raven::ph::tests
{
namespace
{
using Validity = conservation::ConservationValidity;
constexpr float Cutoff = 1.0e-12f;
constexpr double RelativeTolerance = 8.0 * std::numeric_limits<float>::epsilon();

float LegacyReciprocal(float inertia)
{
    return inertia > Cutoff ? 1.0f / inertia : 0.0f;
}

math::Mat3 LegacyBox(const RigidBodyComponent& body, const ColliderComponent& collider)
{
    const float x = std::abs(collider.HalfExtents.x);
    const float y = std::abs(collider.HalfExtents.y);
    const float z = std::abs(collider.HalfExtents.z);
    const float massFactor = body.Mass / 3.0f;
    math::Mat3 result{};
    result[0][0] = LegacyReciprocal(massFactor * (y * y + z * z));
    result[1][1] = LegacyReciprocal(massFactor * (x * x + z * z));
    result[2][2] = LegacyReciprocal(massFactor * (x * x + y * y));
    return result;
}

float LegacySphere(const RigidBodyComponent& body, const ColliderComponent& collider)
{
    const float radius = std::max(collider.Radius, 0.0f);
    return LegacyReciprocal(0.4f * body.Mass * radius * radius);
}

bool SameMatrix(const math::Mat3& actual, const math::Mat3& expected, double relativeTolerance = 0.0)
{
    for (int i = 0; i < 3; ++i)
    {
        for (int j = 0; j < 3; ++j)
        {
            const double reference = expected[i][j];
            if (std::isfinite(actual[i][j]) == false
                || std::abs(static_cast<double>(actual[i][j]) - reference) > relativeTolerance * std::abs(reference))
            {
                return false;
            }
        }
    }
    return true;
}

math::Mat3 Diagonal(float xx, float yy, float zz)
{
    math::Mat3 result{};
    result[0][0] = xx;
    result[1][1] = yy;
    result[2][2] = zz;
    return result;
}

bool Unavailable(const conservation::MassPropertiesResult& result, Validity expected)
{
    return result.m_Validity == expected && result.m_Value.has_value() == false;
}

Entity CreateBenchmarkBox(Scene& scene, math::Vec3 position, BodyType type, math::Vec3 halfExtents)
{
    Entity entity = scene.CreateEntity("InertiaBenchmarkBox");
    entity.GetComponent<TransformComponent>().Position = position;
    auto& body = entity.AddComponent<RigidBodyComponent>();
    body.SetBodyType(type);
    body.AllowSleep = false;
    auto& collider = entity.AddComponent<ColliderComponent>();
    collider.Type = ColliderType::Box;
    collider.HalfExtents = halfExtents;
    collider.Restitution = 0.0f;
    collider.StaticFriction = 0.7f;
    collider.DynamicFriction = 0.5f;
    return entity;
}
}

bool RunRigidBodyMassPropertiesSelfTests()
{
    int failures = 0;
    const auto check = [&failures](bool passed, const char* pCase)
    {
        if (passed == false)
        {
            ++failures;
            std::cerr << "Rigid Body Mass Properties failed: " << pCase << '\n';
        }
    };

    RigidBodyComponent body{};
    body.SetBodyType(BodyType::Dynamic);
    body.SetMass(12.0f);
    ColliderComponent box{};
    box.Type = ColliderType::Box;
    box.HalfExtents = { 1.0f, 2.0f, 3.0f };
    ColliderComponent sphere{};
    sphere.Type = ColliderType::Sphere;
    sphere.Radius = 2.0f;
    const auto boxProperties = ComputeRigidBodyMassProperties(&body, &box);
    const auto sphereProperties = ComputeRigidBodyMassProperties(&body, &sphere);
    check(boxProperties.m_Value && boxProperties.m_Value->m_Volume == 48.0
        && boxProperties.m_Value->m_InertiaAtCenter.m_XX == 52.0
        && boxProperties.m_Value->m_InertiaAtCenter.m_YY == 40.0
        && boxProperties.m_Value->m_InertiaAtCenter.m_ZZ == 20.0
        && sphereProperties.m_Value && std::abs(sphereProperties.m_Value->m_InertiaAtCenter.m_XX - 19.2) < 1.0e-12,
        "MP02-T01 analytic Box and Sphere");
    const math::Mat3 expectedLocal = Diagonal(1.0f / 52.0f, 1.0f / 40.0f, 1.0f / 20.0f);
    const float sphereLegacy = LegacySphere(body, sphere);
    check(SameMatrix(ComputeLocalInverseInertia(&body, &box), expectedLocal, RelativeTolerance)
        && SameMatrix(ComputeLocalInverseInertia(&body, &sphere), Diagonal(sphereLegacy, sphereLegacy, sphereLegacy),
            RelativeTolerance), "MP02-T01 local compatibility");

    TransformComponent transform{};
    transform.Rotation.z = std::numbers::pi_v<float> / 2.0f;
    const auto rotation = PhysicsOrientationFromEuler(transform.Rotation).ToMat3();
    const auto expectedWorld = rotation * expectedLocal * rotation.Transposed();
    const auto world = ComputeWorldInverseInertia(&transform, &body, &box);
    check(SameMatrix(world, expectedWorld, RelativeTolerance)
        && std::abs(world[0][0] - 1.0f / 40.0f) < 1.0e-6f
        && std::abs(world[1][1] - 1.0f / 52.0f) < 1.0e-6f, "MP02-T01 world rotation");
    body.OrientationInitialized = true;
    body.Orientation = {};
    check(SameMatrix(ComputeWorldInverseInertia(&transform, &body, &box), expectedLocal, RelativeTolerance),
        "MP02-T01 initialized physics orientation");

    for (BodyType type : { BodyType::Static, BodyType::Kinematic })
    {
        RigidBodyComponent inactive = body;
        inactive.SetBodyType(type);
        check(SameMatrix(ComputeLocalInverseInertia(&inactive, &box), {})
            && ComputeRigidBodyMassProperties(&inactive, &box).m_Value.has_value(),
            "MP02-T02 physical mass independent of BodyType");
    }
    RigidBodyComponent immovable = body;
    immovable.InverseMass = 0.0f;
    ColliderComponent unsupported = box;
    for (ColliderType type : { ColliderType::Plane, ColliderType::StaticMesh })
    {
        unsupported.Type = type;
        check(SameMatrix(ComputeLocalInverseInertia(&body, &unsupported), {})
            && Unavailable(ComputeRigidBodyMassProperties(&body, &unsupported), Validity::InvalidInput),
            "MP02-T02 unsupported shape");
    }
    check(SameMatrix(ComputeLocalInverseInertia(&immovable, &box), {})
        && SameMatrix(ComputeLocalInverseInertia(nullptr, &box), {})
        && SameMatrix(ComputeLocalInverseInertia(&body, nullptr), {})
        && Unavailable(ComputeRigidBodyMassProperties(nullptr, &box), Validity::Missing)
        && Unavailable(ComputeRigidBodyMassProperties(&body, nullptr), Validity::Missing),
        "MP02-T02 Solver gates and missing adapter input");

    box.Offset = { 0.0f, 0.001f, 0.0f };
    sphere.Offset = { 0.0f, 0.0f, -0.001f };
    transform.Scale = { 2.0f, 3.0f, 4.0f };
    const auto offsetBoxProperties = ComputeRigidBodyMassProperties(&body, &box);
    const auto offsetSphereProperties = ComputeRigidBodyMassProperties(&body, &sphere);
    check(SameMatrix(ComputeWorldInverseInertia(&transform, &body, &box), LegacyBox(body, box))
        && SameMatrix(ComputeWorldInverseInertia(&transform, &body, &sphere), Diagonal(sphereLegacy, sphereLegacy, sphereLegacy))
        && offsetBoxProperties.m_Value && offsetBoxProperties.m_Value->m_CenterOfMass == conservation::ConservationVector3{}
        && offsetSphereProperties.m_Value && offsetSphereProperties.m_Value->m_CenterOfMass == conservation::ConservationVector3{},
        "MP02-T03 Offset and Scale compatibility");
    box.Offset = {};
    sphere.Offset = {};
    check(SameMatrix(ComputeWorldInverseInertia(&transform, &body, &box),
        ComputeLocalInverseInertia(&body, &box)), "MP02-T03 centered Box ignores Scale");

    ColliderComponent capsule{};
    capsule.Type = ColliderType::Capsule;
    capsule.Radius = 1.0f;
    capsule.HalfLength = 1.0f;
    body.SetMass(10.0f);
    const auto legacy = ComputeRigidBodyMassProperties(&body, &capsule);
    const auto exact = ComputeRigidBodyMassProperties(&body, &capsule, CapsuleInertiaModel::Exact);
    const float approximateTransverse = LegacyReciprocal((body.Mass / 12.0f) * 19.0f);
    check(legacy.m_Value && exact.m_Value
        && std::abs(legacy.m_Value->m_InertiaAtCenter.m_XX - 190.0 / 12.0) < 1.0e-12
        && legacy.m_Value->m_InertiaAtCenter.m_YY == 5.0
        && std::abs(exact.m_Value->m_InertiaAtCenter.m_XX - 12.1) < 1.0e-12
        && std::abs(exact.m_Value->m_InertiaAtCenter.m_YY - 4.6) < 1.0e-12
        && SameMatrix(ComputeLocalInverseInertia(&body, &capsule),
            Diagonal(approximateTransverse, 0.2f, approximateTransverse)),
        "MP02-T04 legacy Capsule and exact comparison");
    capsule.HalfLength = 0.0f;
    const auto sphereLimit = ComputeRigidBodyMassProperties(&body, &capsule, CapsuleInertiaModel::Exact);
    check(sphereLimit.m_Value && sphereLimit.m_Value->m_InertiaAtCenter.m_XX == 4.0
        && sphereLimit.m_Value->m_InertiaAtCenter.m_YY == 4.0, "MP02-T04 exact Capsule sphere limit");

    const float infinity = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    body.SetMass(1.0f);
    const float boundaryRadius = std::sqrt(Cutoff / 0.4f);
    const std::array radii{ -1.0f, 0.0f, 1.0e-24f, std::nextafter(boundaryRadius, 0.0f), boundaryRadius,
        std::nextafter(boundaryRadius, infinity), 1.0f, 1.0e20f, infinity, nan };
    for (const float radius : radii)
    {
        sphere.Radius = radius;
        const float expected = LegacySphere(body, sphere);
        check(SameMatrix(ComputeLocalInverseInertia(&body, &sphere), Diagonal(expected, expected, expected), RelativeTolerance),
            "MP02-T05 Sphere float cutoff, rounding and legacy fallback");
    }
    check(Unavailable(ComputeRigidBodyMassProperties(&body, &sphere), Validity::NonFinite),
        "MP02-T05 nonfinite adapter input");
    box.HalfExtents = { -1.0f, 0.0f, 0.5f };
    check(SameMatrix(ComputeLocalInverseInertia(&body, &box), LegacyBox(body, box))
        && Unavailable(ComputeRigidBodyMassProperties(&body, &box), Validity::InvalidInput),
        "MP02-T05 degenerate Box legacy fallback");
    box.HalfExtents = { 1.0f, 1.0e-6f, 1.0e-6f };
    for (float scale : { 0.9f, 1.0f, 1.1f, 1.0e18f })
    {
        body.SetMass(scale);
        check(SameMatrix(ComputeLocalInverseInertia(&body, &box), LegacyBox(body, box), RelativeTolerance),
            "MP02-T05 per-axis Box cutoff and float rounding");
    }
    // 高速経路の適用範囲の内外で、旧float式との誤差上限とゼロ判定を照合する。
    const std::array fastBoundaries{ std::nextafter(0x1p-12f, 0.0f), 0x1p-12f,
        1.3f, 0x1p12f, std::nextafter(0x1p12f, infinity) };
    for (const float mass : fastBoundaries)
    {
        body.SetMass(mass);
        for (const float dimension : fastBoundaries)
        {
            box.HalfExtents = { dimension, dimension, 1.3f };
            sphere.Radius = dimension;
            const float legacyValue = LegacySphere(body, sphere);
            check(SameMatrix(ComputeLocalInverseInertia(&body, &box), LegacyBox(body, box), RelativeTolerance)
                && SameMatrix(ComputeLocalInverseInertia(&body, &sphere), Diagonal(legacyValue, legacyValue, legacyValue),
                    RelativeTolerance), "MP02-T05 fast path boundaries");
        }
    }
    body.InverseMass = nan;
    check(SameMatrix(ComputeLocalInverseInertia(&body, &box), LegacyBox(body, box)),
        "MP02-T05 nonfinite Solver gate follows legacy behavior");

    if (failures == 0)
    {
        std::cout << "Rigid Body Mass Properties self-tests passed (MP02-T01 through MP02-T05).\n";
    }
    return failures == 0;
}

bool RunRigidBodyMassPropertiesBenchmark()
{
    using Clock = std::chrono::steady_clock;
    constexpr std::size_t InputCount = 256;
    constexpr int Repetitions = 4096;
    std::array<RigidBodyComponent, InputCount> bodies{};
    std::array<ColliderComponent, InputCount> colliders{};
    for (std::size_t i = 0; i < InputCount; ++i)
    {
        const float scale = 0.25f + static_cast<float>(i % 31) * 0.0625f;
        bodies[i].SetBodyType(BodyType::Dynamic);
        bodies[i].SetMass(0.5f + static_cast<float>(i % 13) * 0.25f);
        colliders[i].Type = i % 2 == 0 ? ColliderType::Box : ColliderType::Sphere;
        colliders[i].HalfExtents = { scale, scale * 1.5f, scale * 2.0f };
        colliders[i].Radius = scale;
    }
    const auto callInertia = [&bodies, &colliders](int iterations)
    {
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration)
        {
            for (std::size_t i = 0; i < InputCount; ++i)
            {
                const auto inverse = ComputeLocalInverseInertia(&bodies[i], &colliders[i]);
                checksum += inverse[0][0] + inverse[1][1] + inverse[2][2];
            }
        }
        return checksum;
    };
    const double warmChecksum = callInertia(64);
    const auto inertiaStart = Clock::now();
    const double checksum = callInertia(Repetitions);
    const double nsPerCall = std::chrono::duration<double, std::nano>(Clock::now() - inertiaStart).count()
        / static_cast<double>(InputCount * Repetitions);

    Scene scene;
    PhysicsWorld world;
    ContactSolverSettings settings{};
    settings.EnableWarmStart = true;
    settings.VelocityIterations = 8;
    world.SetSolverSettings(settings);
    CreateBenchmarkBox(scene, { 0.0f, -0.5f, 0.0f }, BodyType::Static, { 24.0f, 0.5f, 5.0f });
    Entity top{};
    for (int stack = 0; stack < 4; ++stack)
    {
        for (int i = 0; i < 4; ++i)
        {
            top = CreateBenchmarkBox(scene, { static_cast<float>(stack) * 3.0f, 0.5f + static_cast<float>(i) * 1.002f, 0.0f },
                BodyType::Dynamic, { 0.5f, 0.5f, 0.5f });
        }
    }
    constexpr float StepSeconds = 1.0f / 60.0f;
    for (int step = 0; step < 120; ++step)
    {
        world.Step(scene, StepSeconds);
    }
    constexpr int MeasuredSteps = 1200;
    const auto stepStart = Clock::now();
    for (int step = 0; step < MeasuredSteps; ++step)
    {
        world.Step(scene, StepSeconds);
    }
    const double msPerStep = std::chrono::duration<double, std::milli>(Clock::now() - stepStart).count() / MeasuredSteps;
    const float topHeight = top.GetComponent<TransformComponent>().Position.y;
    const auto contacts = world.GetContactManifolds().size();
    std::cout << "inertia_ns_per_call=" << nsPerCall << " scene_ms_per_step=" << msPerStep
        << " top_height=" << topHeight << " contacts=" << contacts << " checksum=" << checksum << '\n';
    return std::isfinite(checksum) && warmChecksum > 0.0 && topHeight > 3.0f && contacts >= 12;
}
}
