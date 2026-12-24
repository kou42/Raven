#include "Raven/Gltf/SkinImporter.h"
#include "Raven/Gltf/AnimationImporter.h"
#include "Raven/Physics/Ragdoll/RagdollJointMotor.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Physics/Collision/Capsule.h"
#include "Raven/Physics/Collision/OBB.h"
#include "Raven/Physics/Collision/CollisionDetection.h"
#include "Raven/Scene/Scene.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <iostream>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace
{
namespace R = Raven;

// 同じBoxでも内部の中心線が下面寄りなら最短脱出面が変わる。
bool CheckContactFaces()
{
    R::ColliderComponent capsule{};
    capsule.Type = R::ColliderType::Capsule;
    capsule.HalfLength = .08f;
    capsule.Radius = .065f;
    R::ColliderComponent floor{};
    floor.Type = R::ColliderType::Box;
    floor.HalfExtents = {10, .1f, 10};
    R::TransformComponent pose{};
    R::TransformComponent surface{};
    R::ph::ContactManifold contact{};
    const auto checkBox = [&](float y, float normalY)
    {
        pose.Position = {0, y, 0};
        return R::ph::GenerateCapsuleBoxManifold({}, pose, capsule, {}, surface, floor, contact)
            && contact.Normal.y == normalY;
    };
    if (checkBox(.19f, -1.0f) == false || checkBox(-.09f, 1.0f) == false || checkBox(-.19f, 1.0f) == false)
    {
        return false;
    }
    pose.Position = {10.03f, 0, 0};
    if (R::ph::GenerateCapsuleBoxManifold({}, pose, capsule, {}, surface, floor, contact) == false
        || contact.Normal.x > -.99f)
    {
        return false;
    }
    // 上面を保ったまま厚くする。Planeは片側だけを支持する。
    floor.HalfExtents.y = .5f;
    surface.Position.y = -.4f;
    if (checkBox(-.09f, -1.0f) == false)
    {
        return false;
    }
    floor.Type = R::ColliderType::Plane;
    surface.Position.y = .1f;
    return R::ph::GenerateCapsulePlaneManifold({}, pose, capsule, {}, surface, floor, contact)
        && contact.Normal.y == -1.0f;
}

// 回転Boxの面・辺・角・内部を含め、事前計算済み形状とTransform経路を照合する。
bool CheckCachedShapes()
{
    R::ColliderComponent capsule{};
    capsule.Type = R::ColliderType::Capsule;
    capsule.Radius = .1f;
    capsule.HalfLength = .2f;
    capsule.Offset = {.02f, .01f, -.03f};
    R::ColliderComponent box{};
    box.Type = R::ColliderType::Box;
    box.HalfExtents = {.5f, .2f, .7f};
    R::TransformComponent surface{};
    surface.Rotation = {.17f, -.29f, .35f};
    R::ph::OBB obb{};
    if (R::ph::ComputeBoxOBB(surface, box, obb) == false)
    {
        return false;
    }
    for (float x : {0.0f, .5f, .59f, .7f})
    {
        for (float y : {-.3f, 0.0f, .1f, .48f})
        {
            for (float z : {0.0f, .7f, .79f, .9f})
            {
                R::TransformComponent pose{};
                pose.Position = obb.ToWorldPoint({x, y, z});
                pose.Rotation = {.2f, -.5f, .7f};
                R::ph::Capsule shape{};
                if (R::ph::ComputeCapsule(pose, capsule, shape) == false)
                {
                    return false;
                }
                R::ph::ContactManifold original{};
                R::ph::ContactManifold cached{};
                const bool hit = R::ph::GenerateCapsuleBoxManifold({}, pose, capsule, {}, surface, box, original);
                const bool cachedHit = R::ph::GenerateCapsuleBoxManifold({}, shape, capsule, {}, obb, box, cached);
                if (hit != cachedHit || (hit && ((original.Normal - cached.Normal).LengthSq() > 1e-12f
                    || original.Points[0].Penetration != cached.Points[0].Penetration)))
                {
                    return false;
                }
            }
        }
    }
    return true;
}

// 2体を同じ速度で移動させ、初回反復の床応答を関節の相対速度から分離する。
bool CheckSurfaceResponse(R::ColliderType type, bool trigger, bool ignored, bool separating)
{
    R::Skeleton skeleton;
    R::Bone parent{};
    parent.Name = "base";
    skeleton.AddBone(parent);
    R::Bone child{};
    child.Name = "tip";
    child.Parent = 0;
    child.BindLocalTransform.Translation = {0, .6f, 0};
    skeleton.AddBone(child);
    R::RagdollDefinition definition;
    definition.Bodies = {{"base", 1, .1f, .2f}, {"tip", 1, .1f, .2f}};
    definition.Joints = {{"base", "tip"}};
    R::SkeletonPose pose;
    pose.ResetToBindPose(skeleton);
    R::RagdollRuntime ragdoll;
    R::RagdollConstraintSolver solver;
    R::RagdollPhysicsBridge bridge;
    R::Scene scene;
    if (ragdoll.Build(skeleton, definition) == false || ragdoll.CaptureAnimationPose(pose) == false
        || solver.Initialize(ragdoll) == false || bridge.CreateBodies(scene, ragdoll) == false)
    {
        return false;
    }
    auto floor = scene.CreateEntity("surface");
    auto& shape = floor.AddComponent<R::ColliderComponent>();
    shape.Type = type;
    shape.IsTrigger = trigger;
    shape.HalfExtents = {2, .1f, 2};
    floor.GetComponent<R::TransformComponent>().Position.y = type == R::ColliderType::Box ? -.4f : -.3f;
    auto base = bridge.FindEntity(0);
    if (ignored)
    {
        scene.GetPhysicsWorld().AddIgnoreCollisionPair(base, floor);
    }
    const R::math::Vec3 input{1, separating ? 1.0f : -1.0f, 0};
    for (auto binding : bridge.GetBindings())
    {
        auto& transform = binding.BodyEntity.GetComponent<R::TransformComponent>();
        transform.Position.y -= .01f;
        binding.BodyEntity.GetComponent<R::RigidBodyComponent>().LinearVelocity = input;
    }
    R::RagdollConstraintSolverSettings settings{};
    settings.ContactIterationLimit = 1;
    R::RagdollContactStatistics stats{};
    if (bridge.SolveAfterPhysics(scene, ragdoll, solver, settings, nullptr, &stats) == false)
    {
        return false;
    }
    const auto& body = base.GetComponent<R::RigidBodyComponent>();
    const auto& transform = base.GetComponent<R::TransformComponent>();
    if (trigger || ignored)
    {
        return stats.LastCorrection == 0.0f && (body.LinearVelocity - input).LengthSq() < 1.0e-10f;
    }
    if (transform.Position.y < -.0006f || stats.MaxNormalWork > 1.0e-5f || stats.MaxFrictionWork > 1.0e-5f)
    {
        return false;
    }
    if (separating)
    {
        return (body.LinearVelocity - input).LengthSq() < 1.0e-10f;
    }
    const auto bottomVelocity = body.LinearVelocity + R::math::Vec3::Cross(body.AngularVelocity, {0, -.3f, 0});
    return std::abs(bottomVelocity.y) < 1.0e-5f && std::abs(bottomVelocity.x) < 1.0f;
}

bool CheckJointPair(float mass, R::BodyType parentType, R::BodyType childType)
{
    R::Skeleton skeleton;
    R::Bone parent{};
    parent.Name = "parent";
    skeleton.AddBone(parent);
    R::Bone child{};
    child.Name = "child";
    child.Parent = 0;
    child.BindLocalTransform.Translation = {0, .5f, 0};
    skeleton.AddBone(child);
    R::RagdollDefinition definition;
    definition.Bodies = {{"parent", 1, .1f, .2f}, {"child", 1, .1f, .2f}};
    definition.Joints = {{"parent", "child"}};
    R::SkeletonPose pose;
    pose.ResetToBindPose(skeleton);
    R::RagdollRuntime ragdoll;
    R::RagdollConstraintSolver solver;
    R::RagdollPhysicsBridge bridge;
    R::Scene scene;
    if (ragdoll.Build(skeleton, definition) == false || ragdoll.CaptureAnimationPose(pose) == false
        || solver.Initialize(ragdoll) == false || bridge.CreateBodies(scene, ragdoll) == false)
    {
        return false;
    }
    auto a = bridge.FindEntity(0);
    auto b = bridge.FindEntity(1);
    auto& bodyA = a.GetComponent<R::RigidBodyComponent>();
    auto& bodyB = b.GetComponent<R::RigidBodyComponent>();
    bodyA.SetBodyType(parentType);
    bodyB.SetBodyType(childType);
    bodyB.SetMass(mass);
    auto& transformA = a.GetComponent<R::TransformComponent>();
    auto& transformB = b.GetComponent<R::TransformComponent>();
    transformB.Position.y += .1f;
    const auto beforeA = transformA.Position;
    const auto beforeB = transformB.Position;
    if (parentType == R::BodyType::Dynamic)
    {
        bodyA.AngularVelocity = {0, 0, 1};
    }
    if (childType == R::BodyType::Dynamic)
    {
        bodyB.LinearVelocity = {0, 1, 0};
    }
    const auto momentum = bodyA.LinearVelocity + bodyB.LinearVelocity * mass;
    if (bridge.SolveAfterPhysics(scene, ragdoll, solver, {}) == false)
    {
        return false;
    }
    const auto deltaA = transformA.Position - beforeA;
    const auto deltaB = transformB.Position - beforeB;
    if ((parentType != R::BodyType::Dynamic && deltaA.LengthSq() != 0)
        || (childType != R::BodyType::Dynamic && deltaB.LengthSq() != 0))
    {
        return false;
    }
    if (parentType == R::BodyType::Dynamic && childType == R::BodyType::Dynamic)
    {
        if ((deltaA + deltaB * mass).Length() > 1.0e-5f
            || (bodyA.LinearVelocity + bodyB.LinearVelocity * mass - momentum).Length() > 1.0e-5f)
        {
            return false;
        }
    }
    const auto anchor = bodyA.Orientation.Rotate(solver.GetConstraints().front().ParentLocalAnchor);
    const auto relative = bodyB.LinearVelocity - bodyA.LinearVelocity - R::math::Vec3::Cross(bodyA.AngularVelocity, anchor);
    const bool fixed = parentType != R::BodyType::Dynamic && childType != R::BodyType::Dynamic;
    return fixed || ((transformB.Position - transformA.Position - anchor).Length() < 1.0e-5f
        && relative.Length() < 1.0e-5f);
}

struct SurfaceCase
{
    const char* pName = "";
    R::ColliderType Type = R::ColliderType::Box;
    float SlopeRadians = 0.0f;
    bool IsRolling = false;
    R::math::Vec3 Velocity{};
    float HalfWidth = 20.0f;
};

// 親子2体を重力下で3秒動かし、支持中の静止と滑走、斜面、離脱後の自由運動、再接触を確認する。
// 面の法線方向に並べて置き、斜面でも水平面と同じ初期接触にする。
bool CheckSurfaceMotion(const SurfaceCase& surface, int hz)
{
    constexpr float gravity = 9.81f;
    constexpr float dynamicFriction = 0.5f;
    R::Skeleton skeleton;
    R::Bone parent{};
    parent.Name = "base";
    skeleton.AddBone(parent);
    R::Bone child{};
    child.Name = "tip";
    child.Parent = 0;
    child.BindLocalTransform.Translation = {0, .6f, 0};
    skeleton.AddBone(child);
    R::RagdollDefinition definition;
    definition.Bodies = {{"base", 3, .1f, .2f}, {"tip", 1, .1f, .2f}};
    definition.Joints = {{"base", "tip"}};
    R::SkeletonPose pose;
    pose.ResetToBindPose(skeleton);
    R::RagdollRuntime ragdoll;
    R::RagdollConstraintSolver solver;
    R::RagdollPhysicsBridge bridge;
    R::Scene scene;
    if (ragdoll.Build(skeleton, definition) == false || ragdoll.CaptureAnimationPose(pose) == false
        || solver.Initialize(ragdoll) == false || bridge.CreateBodies(scene, ragdoll) == false)
    {
        return false;
    }
    // X軸まわりに傾けた面の法線、斜面の下り方向、面に沿った水平方向。
    const auto tilt = R::math::Quat::FromAxisAngle({1, 0, 0}, surface.SlopeRadians);
    const auto normal = tilt.Rotate({0, 1, 0});
    const auto downhill = tilt.Rotate({0, 0, 1});
    auto floor = scene.CreateEntity("surface");
    auto& shape = floor.AddComponent<R::ColliderComponent>();
    shape.Type = surface.Type;
    shape.HalfExtents = {20, .1f, surface.HalfWidth};
    shape.PlaneNormal = normal;
    shape.StaticFriction = 0.7f;
    shape.DynamicFriction = dynamicFriction;
    auto& floorTransform = floor.GetComponent<R::TransformComponent>();
    floorTransform.Rotation = R::ph::PhysicsEulerFromOrientation(tilt);
    if (surface.Type == R::ColliderType::Box)
    {
        floorTransform.Position = normal * -.1f;
    }
    // 長軸を斜面の下り方向へ寝かせ、面から1 mm浮かせる。転がりでは長軸を水平に置く。
    const auto lying = surface.IsRolling ? R::math::Quat::FromAxisAngle({0, 0, 1}, -1.57079633f)
        : R::math::Quat::FromAxisAngle({1, 0, 0}, 1.57079633f);
    const auto rotation = (tilt * lying).Normalized();
    const R::math::Vec3 along = rotation.Rotate({0, 1, 0});
    for (R::BoneIndex index = 0; index < 2; ++index)
    {
        auto entity = bridge.FindEntity(index);
        auto& transform = entity.GetComponent<R::TransformComponent>();
        transform.Position = normal * .101f + along * (.6f * static_cast<float>(index));
        transform.Rotation = R::ph::PhysicsEulerFromOrientation(rotation);
        auto& body = entity.GetComponent<R::RigidBodyComponent>();
        body.Orientation = rotation;
        body.LinearVelocity = surface.Velocity;
    }
    if (bridge.SyncPhysicsToRagdoll(scene, ragdoll) == false)
    {
        return false;
    }
    scene.GetPhysicsWorld().SetGravity({0, -gravity, 0});
    const auto center = [&]()
    {
        return bridge.FindEntity(0).GetComponent<R::TransformComponent>().Position * .75f
            + bridge.FindEntity(1).GetComponent<R::TransformComponent>().Position * .25f;
    };
    const auto momentum = [&]()
    {
        return bridge.FindEntity(0).GetComponent<R::RigidBodyComponent>().LinearVelocity * .75f
            + bridge.FindEntity(1).GetComponent<R::RigidBodyComponent>().LinearVelocity * .25f;
    };
    const auto start = center();
    const float dt = 1.0f / static_cast<float>(hz);
    float maximumGain = 0.0f;
    float maximumAirChange = 0.0f;
    bool hasLeft = false;
    for (int step = 0; step < 3 * hz; ++step)
    {
        const auto before = momentum();
        scene.GetPhysicsWorld().Step(scene, dt);
        if (bridge.SolveAfterPhysics(scene, ragdoll, solver, {}) == false)
        {
            return false;
        }
        const auto after = momentum();
        float gap = std::numeric_limits<float>::max();
        for (const auto& binding : bridge.GetBindings())
        {
            auto entity = binding.BodyEntity;
            R::ph::Capsule capsule{};
            if (R::ph::ComputeCapsule(entity.GetComponent<R::TransformComponent>(),
                    entity.GetComponent<R::ColliderComponent>(), capsule) == false)
            {
                return false;
            }
            gap = std::min({gap, R::math::Vec3::Dot(capsule.SegmentA, normal) - capsule.Radius,
                R::math::Vec3::Dot(capsule.SegmentB, normal) - capsule.Radius});
        }
        if (surface.HalfWidth > 10.0f && gap < -.001f)
        {
            std::cerr << surface.pName << " penetration=" << gap << '\n';
            return false;
        }
        // 面から十分離れている間は摩擦が残らず、水平速度が変わらない。
        const float damping = bridge.FindEntity(0).GetComponent<R::RigidBodyComponent>().LinearDamping;
        const auto change = after - before / (1.0f + damping * dt);
        if (gap > .05f)
        {
            hasLeft = true;
            maximumAirChange = std::max(maximumAirChange, std::hypot(change.x, change.z));
        }
        maximumGain = std::max(maximumGain, after.Length() - before.Length() - gravity * dt);
    }
    const auto travel = center() - start;
    const float speed = momentum().Length();
    std::cout << "RC15 " << surface.pName << " hz=" << hz << " travel=" << travel.Length() << " speed=" << speed
        << " air_change=" << maximumAirChange << " gain=" << maximumGain << '\n';
    if (maximumAirChange > 1.0e-5f || maximumGain > 1.0e-3f)
    {
        return false;
    }
    if (surface.HalfWidth <= 10.0f)
    {
        // 床端の外へ出た剛体は落下を続け、上面へ引き戻されない。
        return travel.y < -5.0f;
    }
    if (surface.Velocity.y > 0.0f)
    {
        return hasLeft && speed < .05f;
    }
    if (surface.IsRolling)
    {
        // 円柱が滑らずに転がるときの解析値。角減衰2 /sを含め、1.5 v' = g sin(角度) - v を解く。
        const float terminal = gravity * std::sin(surface.SlopeRadians);
        const float expected = terminal * (1.0f - std::exp(-2.0f));
        return std::abs(R::math::Vec3::Dot(momentum(), downhill) - expected) < expected * .05f;
    }
    if (surface.SlopeRadians > .7f)
    {
        // 静止摩擦の範囲外。動摩擦による加速度の解析値と比べる。
        const float acceleration = gravity * (std::sin(surface.SlopeRadians) - dynamicFriction * std::cos(surface.SlopeRadians));
        const float expected = acceleration * 3.0f;
        return std::abs(R::math::Vec3::Dot(momentum(), downhill) - expected) < expected * .05f;
    }
    const float initialSpeed = surface.Velocity.Length();
    if (initialSpeed > 0.0f)
    {
        // 長軸方向の滑走。動摩擦だけで止まる距離と比べる。
        const float expected = initialSpeed * initialSpeed / (2.0f * dynamicFriction * gravity);
        return speed < .05f && std::abs(travel.Length() - expected) < expected * .15f;
    }
    return travel.Length() < .005f && speed < .01f;
}

// 関節の登録がBodyの破棄で外れ、同じSceneで作り直しても古いEntityが残らないことを確認する。
bool CheckJointRegistration()
{
    R::Skeleton skeleton;
    R::Bone parent{};
    parent.Name = "parent";
    skeleton.AddBone(parent);
    R::Bone child{};
    child.Name = "child";
    child.Parent = 0;
    child.BindLocalTransform.Translation = {0, .5f, 0};
    skeleton.AddBone(child);
    R::RagdollDefinition definition;
    definition.Bodies = {{"parent", 1, .1f, .2f}, {"child", 1, .1f, .2f}};
    definition.Joints = {{"parent", "child"}};
    R::SkeletonPose pose;
    pose.ResetToBindPose(skeleton);
    R::Scene scene;
    auto& world = scene.GetPhysicsWorld();
    for (int round = 0; round < 2; ++round)
    {
        R::RagdollRuntime ragdoll;
        R::RagdollConstraintSolver solver;
        R::RagdollPhysicsBridge bridge;
        if (ragdoll.Build(skeleton, definition) == false || ragdoll.CaptureAnimationPose(pose) == false
            || solver.Initialize(ragdoll) == false || bridge.CreateBodies(scene, ragdoll) == false
            || world.GetJointVelocityConstraints().empty() == false)
        {
            return false;
        }
        for (int step = 0; step < 2; ++step)
        {
            world.Step(scene, 1.0f / 60.0f);
            if (bridge.SolveAfterPhysics(scene, ragdoll, solver, {}) == false
                || world.GetJointVelocityConstraints().size() != 1)
            {
                return false;
            }
        }
        if (round == 0)
        {
            bridge.DestroyBodies(scene);
        }
        else
        {
            // Bridgeを通さずに破棄された場合も、次のStepで取り除く。
            scene.QueueDestroyEntity(bridge.FindEntity(1));
        }
        scene.FlushDestroyedEntities();
        world.Step(scene, 1.0f / 60.0f);
        if (world.GetJointVelocityConstraints().empty() == false)
        {
            return false;
        }
    }
    return true;
}

bool CheckSurfaceMotions()
{
    constexpr auto box = R::ColliderType::Box;
    constexpr auto plane = R::ColliderType::Plane;
    const SurfaceCase cases[] = {
        {"rest-box", box}, {"rest-plane", plane},
        {"slope20-box", box, .35f}, {"slope20-plane", plane, .35f},
        {"slope45-box", box, .7854f}, {"slope45-plane", plane, .7854f},
        {"roll-box", box, .35f, true}, {"roll-plane", plane, .35f, true},
        {"slide-box", box, 0.0f, false, {0, 0, 2}}, {"recontact-box", box, 0.0f, false, {0, 3, .5f}},
        {"edge-box", box, 0.0f, false, {0, 0, 3}, .8f}
    };
    bool passed = true;
    for (int hz : {30, 60, 120})
    {
        for (const auto& surface : cases)
        {
            if (CheckSurfaceMotion(surface, hz) == false)
            {
                std::cerr << "RC15 surface motion failed: " << surface.pName << " hz=" << hz << '\n';
                passed = false;
            }
        }
    }
    return passed;
}

bool RunContact(const R::Skeleton& skeleton, const R::AnimationClip& idle,
    const R::AnimationClip& walk, bool isMotorEnabled, bool isGravityDiagnostic, int hz, bool isMatrix)
{
    const float dt = 1.0f / static_cast<float>(hz);
    const int steps = 30 * hz;
    const int clipSteps = 10 * hz;
    float maxPenetration = 0;
    float maxCenterTravel = 0.0f;
    float maxBodyReach = 0.0f;
    R::math::Vec3 initialCenter{};
    std::size_t boxQueries = 0;
    std::size_t fallbackQueries = 0;
    float maxVelocityResidual = 0.0f;
    float maxNormalWork = 0.0f;
    float maxFrictionWork = 0.0f;
    float maxAnchorResidual = 0.0f;
    float maxCenterSpeed = 0.0f;
    double initialEnergy = 0.0;
    double minimumEnergy = 0.0;
    double energyRise = 0.0;
    float maxPenetrationResidual = 0.0f;
    float maxAngularSpeed = 0;
    float maxFinalSpeed = 0;
    float maxContactSpeed = 0;
    int consecutiveMissing = 0;
    int maxMissing = 0;
    int reversed = 0;
    int passedThrough = 0;
    int firstContact = -1;
    int firstWorldContact = -1;
    std::size_t iterations = 0;
    int exhausted = 0;
    float maxResidual = 0.0f;
    std::vector<double> worldTimes;
    std::vector<double> totalTimes;
    worldTimes.reserve(steps);
    totalTimes.reserve(steps);
    R::RagdollDefinition definition;
    definition.Bodies = {
        {"pelvis", 8.f, .14f, .14f},
        {"thigh_l", 4.f, .09f, .15f}, {"calf_l", 3.f, .075f, .15f}, {"foot_l", 1.f, .065f, .08f},
        {"thigh_r", 4.f, .09f, .15f}, {"calf_r", 3.f, .075f, .15f}, {"foot_r", 1.f, .065f, .08f}
    };
    definition.Joints = {
        {"pelvis", "thigh_l"}, {"thigh_l", "calf_l"}, {"calf_l", "foot_l"},
        {"pelvis", "thigh_r"}, {"thigh_r", "calf_r"}, {"calf_r", "foot_r"}
    };
    R::SkeletonPose initial;
    if (idle.Sample(skeleton, 0.f, initial) == false)
    {
        return false;
    }
    R::RagdollRuntime ragdoll;
    R::RagdollConstraintSolver solver;
    R::RagdollPhysicsBridge bridge;
    R::Scene scene;
    std::string error;
    if (ragdoll.Build(skeleton, definition, &error) == false ||
        ragdoll.CaptureAnimationPose(initial, &error) == false ||
        solver.Initialize(ragdoll, &error) == false ||
        bridge.CreateBodies(scene, ragdoll, "EI605Asset", &error) == false)
    {
        std::cerr << "setup: " << error << '\n';
        return false;
    }
    // 支持fixtureではpelvisを固定して脚のmotor接触を分離する。自由重力診断では拘束しない。
    const auto pelvisIndex = skeleton.FindBone("pelvis");
    if (ragdoll.FindBody(pelvisIndex) == nullptr)
    {
        return false;
    }

    if (isGravityDiagnostic == false)
    {
        bridge.FindEntity(pelvisIndex).GetComponent<R::RigidBodyComponent>().SetBodyType(R::BodyType::Static);
    }
    float minY = std::numeric_limits<float>::max();
    float massSum = 0.0f;
    for (const auto& state : ragdoll.GetBodies())
    {
        minY = std::min(minY, state.Position.y);
        const float mass = bridge.FindEntity(state.Bone).GetComponent<R::RigidBodyComponent>().Mass;
        initialCenter += state.Position * mass;
        massSum += mass;
    }
    initialCenter = initialCenter / massSum;
    auto floor = scene.CreateEntity("EI605Floor");
    floor.GetComponent<R::TransformComponent>().Position = {0, minY - (isGravityDiagnostic ? .35f : .14f), 0};
    floor.AddComponent<R::RigidBodyComponent>().SetBodyType(R::BodyType::Static);
    auto& collider = floor.AddComponent<R::ColliderComponent>();
    collider.Type = R::ColliderType::Box;
    collider.HalfExtents = {10, .1f, 10};
    scene.GetPhysicsWorld().SetGravity({0, isGravityDiagnostic ? -9.81f : 0.f, 0});
    std::size_t contactSteps = 0;
    std::size_t saturated = 0;
    std::size_t limited = 0;
    std::size_t applied = 0;
    float maxAngle = 0;
    float maxAnchor = 0;
    float maxSpeed = 0;
    float maxDistance = 0;
    R::SkeletonPose animated;
    R::SkeletonPose reconstructed;
    // 実AssetのIdle/Walk/Idle目標を各10秒で切り替える。身体の並進はPhysicsが所有する。
    // RC00: 既存の判定を維持し、自由重力時のみ処理境界ごとの状態を記録する。
    const float floorTop = floor.GetComponent<R::TransformComponent>().Position.y + collider.HalfExtents.y;
    const auto trace = [&](int step, const char* pStage)
    {
        if (isGravityDiagnostic == false || isMatrix)
        {
            return;
        }
        for (const auto& binding : bridge.GetBindings())
        {
            auto entity = binding.BodyEntity;
            const auto& body = entity.GetComponent<R::RigidBodyComponent>();
            const auto& shape = entity.GetComponent<R::ColliderComponent>();
            const auto& transform = entity.GetComponent<R::TransformComponent>();
            const auto& position = transform.Position;
            const auto& velocity = body.LinearVelocity;
            R::ph::Capsule capsule;
            if (R::ph::ComputeCapsule(transform, shape, capsule) == false)
            {
                continue;
            }
            const float bottom = std::min(capsule.SegmentA.y, capsule.SegmentB.y) - capsule.Radius;
            const float top = std::max(capsule.SegmentA.y, capsule.SegmentB.y) + capsule.Radius;
            float normalY = 0;
            int contacts = 0;
            for (const auto& contact : scene.GetPhysicsWorld().GetContactManifolds())
            {
                if (contact.IsTrigger == false && ((contact.A == entity && contact.B == floor) ||
                    (contact.B == entity && contact.A == floor)))
                {
                    ++contacts;
                    normalY = contact.A == entity ? contact.Normal.y : -contact.Normal.y;
                }
            }
            // 法線はカプセルから床への向き。接触情報は直近のStepで生成されたもの。
            std::printf("RC00 %d %d %s %s %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %d %.9g\n",
                isMotorEnabled, step, pStage, skeleton.GetBone(binding.Bone).Name.c_str(),
                position.x, position.y, position.z, velocity.x, velocity.y, velocity.z,
                bottom - floorTop, top - (floorTop - 2 * collider.HalfExtents.y), contacts, normalY);
        }
    };
    if (isGravityDiagnostic && isMatrix == false)
    {
        std::printf("RC00 columns motor step phase bone x y z vx vy vz bottomMinusFloorTop topMinusFloorBottom contacts normalY\n");
    }
    // 重力位置・並進・回転エネルギーの和。motor無効では、位置補正を含めて増え続けないことを確認する。
    const auto measureEnergy = [&]()
    {
        double energy = 0.0;
        for (const auto& binding : bridge.GetBindings())
        {
            auto entity = binding.BodyEntity;
            const auto& body = entity.GetComponent<R::RigidBodyComponent>();
            const auto& position = entity.GetComponent<R::TransformComponent>().Position;
            const auto inverse = R::ph::ComputeLocalInverseInertia(&body, &entity.GetComponent<R::ColliderComponent>());
            const auto spin = body.Orientation.Inversed().Rotate(body.AngularVelocity);
            energy += body.Mass * (0.5 * body.LinearVelocity.LengthSq() + 9.81 * (position.y - floorTop));
            for (int axis = 0; axis < 3; ++axis)
            {
                if (inverse[axis][axis] > 0.0f)
                {
                    energy += 0.5 * spin[axis] * spin[axis] / inverse[axis][axis];
                }
            }
        }
        return energy;
    };
    initialEnergy = measureEnergy();
    minimumEnergy = initialEnergy;
    for (int step = 0; step < steps; ++step)
    {
        const auto& clip = step >= clipSteps && step < 2 * clipSteps ? walk : idle;
        const float time = std::fmod(static_cast<float>(step % clipSteps) * dt, clip.GetDuration());
        if (clip.Sample(skeleton, time, animated) == false)
        {
            return false;
        }
        for (const auto& joint : solver.GetConstraints())
        {
            const auto target = R::MakeJointMotorTarget(skeleton, animated, joint);
            if (target.has_value() == false)
            {
                return false;
            }
            // 実装の既存有効/無効切替を使用する。Asset固有の最適ゲインを主張しない。
            const R::RagdollJointMotorSettings settings{isMotorEnabled, {2.0f, .4f, 4.0f}, dt};
            const auto motor = R::ApplyRagdollJointMotor(scene, bridge, joint, settings, *target);
            if (motor.IsValid == false || motor.IsApplied != isMotorEnabled)
            {
                return false;
            }
            if (motor.IsApplied)
            {
                ++applied;
                saturated += motor.Control.IsSaturated ? 1u : 0u;
                limited += motor.IsTargetLimited ? 1u : 0u;
                maxAngle = std::max(maxAngle, motor.Control.ErrorWorld.Length());
            }
        }
        trace(step, "before");
        const auto start = std::chrono::steady_clock::now();
        scene.GetPhysicsWorld().Step(scene, dt);
        const auto worldEnd = std::chrono::steady_clock::now();
        trace(step, "world");
        bool hasContact = false;
        for (const auto& contact : scene.GetPhysicsWorld().GetContactManifolds())
        {
            if ((contact.A == floor || contact.B == floor) && contact.IsTrigger == false)
            {
                hasContact = true;
                if (firstWorldContact < 0)
                {
                    firstWorldContact = step;
                }
                const float normalY = contact.A == floor ? -contact.Normal.y : contact.Normal.y;
                if (normalY > 0.0f)
                {
                    ++reversed;
                }
            }
        }
        R::RagdollContactStatistics statistics{};
        const R::RagdollConstraintSolverSettings settings{};
        if (bridge.SolveAfterPhysics(scene, ragdoll, solver, settings, &error, &statistics) == false)
        {
            return false;
        }
        const auto end = std::chrono::steady_clock::now();
        iterations += statistics.Iterations;
        maxNormalWork = std::max(maxNormalWork, statistics.MaxNormalWork);
        maxFrictionWork = std::max(maxFrictionWork, statistics.MaxFrictionWork);
        boxQueries += statistics.BoxQueries;
        fallbackQueries += statistics.FallbackQueries;
        maxVelocityResidual = std::max(maxVelocityResidual, statistics.VelocityResidual);
        maxAnchorResidual = std::max(maxAnchorResidual, statistics.AnchorResidual);
        maxPenetrationResidual = std::max(maxPenetrationResidual, statistics.PenetrationResidual);
        maxResidual = std::max(maxResidual, statistics.LastCorrection);
        if (statistics.IsExhausted)
        {
            ++exhausted;
        }
        worldTimes.push_back(std::chrono::duration<double, std::micro>(worldEnd - start).count());
        totalTimes.push_back(std::chrono::duration<double, std::micro>(end - start).count());
        trace(step, "synced");
        const double energy = measureEnergy();
        energyRise = std::max(energyRise, energy - minimumEnergy);
        minimumEnergy = std::min(minimumEnergy, energy);
        for (const auto& binding : bridge.GetBindings())
        {
            auto entity = binding.BodyEntity;
            R::ph::Capsule capsule{};
            if (R::ph::ComputeCapsule(entity.GetComponent<R::TransformComponent>(),
                    entity.GetComponent<R::ColliderComponent>(), capsule) == false)
            {
                return false;
            }
            const float gap = std::min(capsule.SegmentA.y, capsule.SegmentB.y) - capsule.Radius - floorTop;
            maxPenetration = std::max(maxPenetration, -gap);
            hasContact = hasContact || gap <= 0.0005f;
            if (std::max(capsule.SegmentA.y, capsule.SegmentB.y) + capsule.Radius < floorTop - 0.2f)
            {
                ++passedThrough;
            }
        }
        if (hasContact)
        {
            ++contactSteps;
            consecutiveMissing = 0;
            if (firstContact < 0)
            {
                firstContact = step;
            }
        }
        else if (firstContact >= 0)
        {
            maxMissing = std::max(maxMissing, ++consecutiveMissing);
        }
        R::math::Vec3 center{};
        R::math::Vec3 centerVelocity{};
        for (const auto& state : ragdoll.GetBodies())
        {
            const float mass = bridge.FindEntity(state.Bone).GetComponent<R::RigidBodyComponent>().Mass;
            center += state.Position * mass;
            centerVelocity += state.LinearVelocity * mass;
        }
        center = center / massSum;
        maxCenterSpeed = std::max(maxCenterSpeed, (centerVelocity / massSum).Length());
        const auto travel = center - initialCenter;
        maxCenterTravel = std::max(maxCenterTravel, std::hypot(travel.x, travel.z));
        for (const auto& state : ragdoll.GetBodies())
        {
            maxBodyReach = std::max(maxBodyReach, (state.Position - center).Length());
            const float speed = state.LinearVelocity.Length();
            if (std::isfinite(state.Position.LengthSq()) == false || std::isfinite(speed) == false ||
                std::isfinite(state.AngularVelocity.LengthSq()) == false || std::isfinite(state.Rotation.LengthSq()) == false)
            {
                return false;
            }
            maxSpeed = std::max(maxSpeed, speed);
            maxAngularSpeed = std::max(maxAngularSpeed, state.AngularVelocity.Length());
            if (firstContact >= 0)
            {
                maxContactSpeed = std::max(maxContactSpeed, speed);
            }
            if (step >= steps - 5 * hz)
            {
                maxFinalSpeed = std::max(maxFinalSpeed, speed);
            }
            maxDistance = std::max(maxDistance, state.Position.Length());
        }
        for (const auto& joint : solver.GetConstraints())
        {
            const auto* pParent = ragdoll.FindBody(joint.ParentBone);
            const auto* pChild = ragdoll.FindBody(joint.ChildBone);
            if (pParent == nullptr || pChild == nullptr)
            {
                return false;
            }
            const auto parentAnchor = pParent->Position + pParent->Rotation.Rotate(joint.ParentLocalAnchor);
            const auto childAnchor = pChild->Position + pChild->Rotation.Rotate(joint.ChildLocalAnchor);
            const float anchorError = (parentAnchor - childAnchor).Length();
            if (std::isfinite(anchorError) == false)
            {
                return false;
            }
            maxAnchor = std::max(maxAnchor, anchorError);
        }
        reconstructed = animated;
        if (ragdoll.ApplyToSkeletonPose(reconstructed, 1.0f, &error) == false)
        {
            std::cerr << "pose " << step << ": " << error << '\n';
            return false;
        }
    }
    // 復帰時はAnimationからのPoseへ戻し、古い速度履歴を明示的に破棄する。
    ragdoll.ResetAnimationVelocityHistory();
    if (idle.Sample(skeleton, 0.f, reconstructed) == false ||
        ragdoll.SampleAnimationPose(reconstructed, dt, &error) == false)
    {
        return false;
    }
    for (const auto& state : ragdoll.GetBodies())
    {
        if (state.LinearVelocity.LengthSq() != 0 || state.AngularVelocity.LengthSq() != 0)
        {
            return false;
        }
    }
    std::vector<R::Entity> entities;
    for (const auto& binding : bridge.GetBindings())
    {
        entities.push_back(binding.BodyEntity);
    }
    bridge.DestroyBodies(scene);
    scene.FlushDestroyedEntities();
    for (const auto& entity : entities)
    {
        if (scene.IsEntityAlive(entity))
        {
            return false;
        }
    }
    std::cout << "EI605 " << (isGravityDiagnostic ? "free-gravity" : "supported-zero-gravity")
        << " motor=" << isMotorEnabled << " hz=" << hz << " steps=" << steps << " contacts=" << contactSteps
        << " applied=" << applied << " saturated=" << saturated << " limited=" << limited
        << " max_angle_rad=" << maxAngle << " max_anchor_m=" << maxAnchor
        << " max_speed_m_s=" << maxSpeed << " max_distance_m=" << maxDistance << '\n';
    // このfixtureは接触時の有限性に加え、支持条件の速度・位置・関節誤差も検査する。
    // 自由落下ケースは観測された長時間ドリフトを明示する診断で、製品の歩行モデルとは独立する。
    const auto report = [](const char* label, std::vector<double> samples)
    {
        std::sort(samples.begin(), samples.end());
        std::cout << ' ' << label << "_median_us=" << samples[samples.size() / 2]
            << ' ' << label << "_p95_us=" << samples[(samples.size() * 95 - 1) / 100];
    };
    std::cout << "RC08 positive_normal_work=" << maxNormalWork << " positive_friction_work=" << maxFrictionWork << '\n';
    std::cout << "RC09 horizontal_travel=" << maxCenterTravel << " reach=" << maxBodyReach << '\n';
    std::cout << "RC10 box=" << boxQueries << " fallback=" << fallbackQueries
        << " anchor=" << maxAnchorResidual << " incoming=" << maxVelocityResidual
        << " penetration=" << maxPenetrationResidual << '\n';
    std::cout << "RC16 center_speed=" << maxCenterSpeed << " energy_start_j=" << initialEnergy
        << " energy_min_j=" << minimumEnergy << " energy_rise_j=" << energyRise << '\n';
    std::cout << "RC05 first=" << firstContact << " first_world=" << firstWorldContact << " missing=" << maxMissing
        << " penetration=" << maxPenetration << " below=" << passedThrough << " reversed=" << reversed
        << " iterations=" << iterations << " exhausted=" << exhausted << " residual=" << maxResidual
        << " angular=" << maxAngularSpeed << " post=" << maxContactSpeed << " final=" << maxFinalSpeed;
    if (isMatrix)
    {
        if (firstWorldContact >= 0 && firstWorldContact < 20)
        {
            report("early", {totalTimes.begin() + firstWorldContact, totalTimes.begin() + 20});
        }
        report("world", worldTimes);
        report("total", totalTimes);
    }
    std::cout << '\n';
    // 立位から倒れる間の速度は、刻みを240〜960 Hzまで細かくしても約3 m/sに達する。
    // 自由重力の全期間は3.5 m/sを上限とし、静止後はisStableの最終5秒2 m/sで判定する。
    const float speedLimit = isGravityDiagnostic ? 3.5f : 2.0f;
    const bool isBounded = maxDistance <= 2.0f && maxSpeed <= speedLimit && maxAnchor <= .05f;
    std::cout << "EI605 bounded=" << isBounded << '\n';
    const bool isStable = maxNormalWork <= 1.0e-5f && maxFrictionWork <= 1.0e-5f && contactSteps > 0 && std::isfinite(maxAnchor) && std::isfinite(maxAngle)
        && maxAnchor <= .05f && maxDistance <= 2.0f && maxFinalSpeed <= 2.0f
        && maxPenetration <= .01f && passedThrough == 0 && reversed == 0
        && (isGravityDiagnostic == false || isMotorEnabled || energyRise <= .05 * initialEnergy);
    std::cout << "RC05 stable=" << isStable << '\n';
    return isStable && (isMatrix || isBounded);
}
}

bool RunRealAssetContactCompletionTests(bool isGravityDiagnostic, int hz, bool isMatrix)
{
    constexpr auto dynamic = Raven::BodyType::Dynamic;
    constexpr auto fixed = Raven::BodyType::Static;
    constexpr auto box = Raven::ColliderType::Box;
    if (CheckContactFaces() == false || CheckCachedShapes() == false
        || CheckSurfaceResponse(box, false, false, false) == false
        || CheckSurfaceResponse(Raven::ColliderType::Plane, false, false, false) == false
        || CheckSurfaceResponse(box, true, false, false) == false
        || CheckSurfaceResponse(box, false, true, false) == false
        || CheckSurfaceResponse(box, false, false, true) == false
        || CheckJointPair(1, dynamic, dynamic) == false
        || CheckJointPair(10, dynamic, dynamic) == false || CheckJointPair(1, fixed, dynamic) == false
        || CheckJointPair(1, dynamic, fixed) == false || CheckJointPair(1, fixed, fixed) == false
        || CheckJointPair(1, Raven::BodyType::Kinematic, dynamic) == false
        || CheckJointRegistration() == false || CheckSurfaceMotions() == false)
    {
        std::cerr << "RC contact regression failed\n";
        return false;
    }
    const std::string path = "Raven/Assets/Models/Human/UAL1_Standard.glb";
    std::string error;
    std::vector<Raven::Gltf::ImportedSkin> skins;
    if (Raven::Gltf::SkinImporter::LoadFromGlb(path, skins, &error) == false || skins.empty())
    {
        std::cerr << "skin: " << error << '\n';
        return false;
    }
    const auto& skin = skins.front();
    std::vector<Raven::Gltf::ImportedAnimationClip> clips;
    if (Raven::Gltf::AnimationImporter::LoadFromGlb(path, skin, clips, &error) == false)
    {
        std::cerr << "animation: " << error << '\n';
        return false;
    }
    const auto idle = std::find_if(clips.begin(), clips.end(), [](const auto& clip) {return clip.Name == "Idle_Loop";});
    const auto walk = std::find_if(clips.begin(), clips.end(), [](const auto& clip) {return clip.Name == "Walk_Loop";});
    if (idle == clips.end() || walk == clips.end() || idle->Clip.GetDuration() <= 0 || walk->Clip.GetDuration() <= 0)
    {
        return false;
    }
    std::cout << "EI605 asset bones=" << skin.SkeletonData.GetBoneCount() << " clips=" << clips.size() << '\n';
    const bool disabled = RunContact(skin.SkeletonData, idle->Clip, walk->Clip, false, isGravityDiagnostic, hz, isMatrix);
    const bool enabled = RunContact(skin.SkeletonData, idle->Clip, walk->Clip, true, isGravityDiagnostic, hz, isMatrix);
    const bool passed = disabled && enabled;
    std::cout << "EI605 asset contact failures=" << (passed ? 0 : 1) << '\n';
    return passed;
}
