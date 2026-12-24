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
            const R::RagdollJointMotorSettings settings{isMotorEnabled, {2.0f, .4f, 4.0f}};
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
        for (const auto& state : ragdoll.GetBodies())
        {
            const float mass = bridge.FindEntity(state.Bone).GetComponent<R::RigidBodyComponent>().Mass;
            center += state.Position * mass;
        }
        center = center / massSum;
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
    const bool isBounded = maxDistance <= 2.0f && maxSpeed <= 2.0f && maxAnchor <= .05f;
    std::cout << "EI605 bounded=" << isBounded << '\n';
    const bool isStable = maxNormalWork <= 1.0e-5f && maxFrictionWork <= 1.0e-5f && contactSteps > 0 && std::isfinite(maxAnchor) && std::isfinite(maxAngle)
        && maxAnchor <= .05f && maxDistance <= 2.0f && maxFinalSpeed <= 2.0f
        && maxPenetration <= .01f && passedThrough == 0 && reversed == 0;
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
        || CheckJointPair(1, Raven::BodyType::Kinematic, dynamic) == false)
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
