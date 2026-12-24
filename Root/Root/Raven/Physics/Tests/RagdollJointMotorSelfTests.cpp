#include "Raven/Physics/Tests/RagdollJointMotorSelfTests.h"
#include "Raven/Physics/Ragdoll/RagdollJointMotor.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Scene/Scene.h"
#include <iostream>

namespace Raven::ph::tests
{
namespace
{
bool RunSingleBodyMotorTest()
{
    for (int hz : {30, 60, 120, 240})
    {
        Scene scene;
        Entity entity = scene.CreateEntity("OrientationMotor");
        auto& transform = entity.GetComponent<TransformComponent>();
        auto& body = entity.AddComponent<RigidBodyComponent>();
        auto& collider = entity.AddComponent<ColliderComponent>();
        collider.Type = ColliderType::Sphere;
        collider.Radius = .5f;
        body.SetBodyType(BodyType::Dynamic);
        body.SetMass(1.0f);
        body.UseGravity = false;
        body.AllowSleep = false;
        body.Orientation = math::Quat::FromAxisAngle({0, 0, 1}, .5f);
        body.OrientationInitialized = true;
        transform.Rotation = body.Orientation.ToEulerXYZ();
        const auto inverse = ComputeWorldInverseInertia(&transform, &body, &collider);
        const float inertia = 1.0f / inverse[2][2];
        if (std::isfinite(inertia) == false || inertia <= 0)
        {
            return false;
        }
        for (int step = 0; step < hz * 3; ++step)
        {
            const auto control = math::control::EvaluateOrientationPD(math::control::OrientationControllerConfig<float>{16 * inertia, 8 * inertia, 20 * inertia},
                body.Orientation, math::Quat::Identity(), body.AngularVelocity, {});
            if (control.Status != math::control::ControlStatus::Success)
            {
                return false;
            }
            scene.GetPhysicsWorld().AddTorque(scene, entity, control.AppliedTorqueWorld);
            scene.GetPhysicsWorld().Step(scene, 1.0f / static_cast<float>(hz));
        }
        const auto error = math::lie::SO3Log(body.Orientation);
        if (error.has_value() == false || std::isfinite(body.AngularVelocity.Length()) == false)
        {
            return false;
        }
        std::cout << "Orientation body Hz=" << hz << " inertia=" << inertia << " error_rad=" << error->Length()
            << " omega=" << body.AngularVelocity.Length() << '\n';
        if (hz >= 120 && (error->Length() > .01f || body.AngularVelocity.Length() > .05f))
        {
            return false;
        }
    }
    return true;
}

// 実Asset試験の足と同じ寸法・質量と固定ゲインで、軽い剛体のmotorが時間刻みによらず収束することを確認する。
// 陽的なPDは Kd * dt / 慣性 が2を超えると発散するため、30 / 60 Hzの結果を比較用に表示する。
bool RunLightBodyMotorTest(float parentMass, bool isParentFixed, float initialSpeed, int hz, bool isImplicit)
{
    Skeleton skeleton;
    Bone parentBone{};
    parentBone.Name = "Shin";
    parentBone.Parent = InvalidBoneIndex;
    skeleton.AddBone(parentBone);
    Bone childBone{};
    childBone.Name = "Foot";
    childBone.Parent = 0;
    childBone.BindLocalTransform.Translation = {0, .6f, 0};
    skeleton.AddBone(childBone);
    RagdollDefinition definition{};
    definition.Bodies = {{"Shin", parentMass, .065f, .08f}, {"Foot", 1, .065f, .08f}};
    RagdollJointDefinition jointDefinition{};
    jointDefinition.ParentBoneName = "Shin";
    jointDefinition.ChildBoneName = "Foot";
    definition.Joints.push_back(jointDefinition);
    SkeletonPose pose;
    pose.ResetToBindPose(skeleton);
    RagdollRuntime ragdoll;
    RagdollConstraintSolver solver;
    RagdollPhysicsBridge bridge;
    Scene scene;
    if (ragdoll.Build(skeleton, definition) == false || ragdoll.CaptureAnimationPose(pose) == false ||
        solver.Initialize(ragdoll) == false || bridge.CreateBodies(scene, ragdoll) == false)
    {
        return false;
    }
    Entity parent = bridge.FindEntity(0);
    Entity child = bridge.FindEntity(1);
    auto& parentBody = parent.GetComponent<RigidBodyComponent>();
    auto& childBody = child.GetComponent<RigidBodyComponent>();
    parentBody.UseGravity = false;
    childBody.UseGravity = false;
    if (isParentFixed)
    {
        parentBody.SetBodyType(BodyType::Static);
    }
    childBody.AngularVelocity = {0, initialSpeed, 0};
    const float dt = 1.0f / static_cast<float>(hz);
    const auto& joint = solver.GetConstraints().front();
    const RagdollJointMotorSettings settings{true, {2.0f, .4f, 4.0f}, isImplicit ? dt : 0.0f};
    const JointMotorTarget target{math::Quat::FromAxisAngle({0, 1, 0}, .3f), {}};
    float maximumTorqueSum = 0.0f;
    int reversals = 0;
    float previousSpeed = initialSpeed;
    for (int step = 0; step < 3 * hz; ++step)
    {
        const auto motor = ApplyRagdollJointMotor(scene, bridge, joint, settings, target);
        if (motor.IsValid == false || motor.Control.AppliedTorqueWorld.Length() > 4.0f * 1.00001f)
        {
            return false;
        }
        // motorの内力は親子の角運動量の和を変えない。固定側にはトルクを残さない。
        const auto torque = isParentFixed ? parentBody.Torque : parentBody.Torque + childBody.Torque;
        maximumTorqueSum = std::max(maximumTorqueSum, torque.Length());
        scene.GetPhysicsWorld().Step(scene, dt);
        const float speed = childBody.AngularVelocity.y - parentBody.AngularVelocity.y;
        if (speed * previousSpeed < 0.0f && std::abs(speed) > .01f)
        {
            ++reversals;
        }
        previousSpeed = speed;
    }
    const auto relative = parentBody.Orientation.Conjugate() * childBody.Orientation;
    const auto error = math::lie::SO3Log(target.RelativeRotation * relative.Conjugate());
    if (error.has_value() == false)
    {
        return false;
    }
    std::cout << "Ragdoll light motor mass_ratio=" << parentMass << " fixed=" << isParentFixed << " hz=" << hz
        << " implicit=" << isImplicit << " initial_omega=" << initialSpeed << " error_rad=" << error->Length()
        << " omega=" << std::abs(previousSpeed) << " reversals=" << reversals << '\n';
    if (maximumTorqueSum > 4.0e-5f)
    {
        return false;
    }
    return isImplicit == false || (error->Length() < .01f && std::abs(previousSpeed) < .05f);
}

bool RunLightBodyMotorTests()
{
    for (bool isImplicit : {false, true})
    {
        for (int hz : {30, 60, 120})
        {
            for (float parentMass : {1.0f, 3.0f})
            {
                for (bool isParentFixed : {false, true})
                {
                    for (float initialSpeed : {0.0f, 5.0f})
                    {
                        if (RunLightBodyMotorTest(parentMass, isParentFixed, initialSpeed, hz, isImplicit) == false)
                        {
                            return false;
                        }
                    }
                }
            }
        }
    }
    return true;
}

bool RunChainMotorTest()
{
    Skeleton skeleton;
    RagdollDefinition definition{};
    for (BoneIndex index = 0; index < 3; ++index)
    {
        Bone bone{};
        bone.Name = "MotorBone" + std::to_string(index);
        bone.Parent = index == 0 ? InvalidBoneIndex : index - 1;
        if (index != 0)
        {
            bone.BindLocalTransform.Translation = {0, .5f, 0};
            RagdollJointDefinition joint{};
            joint.ParentBoneName = "MotorBone" + std::to_string(index - 1);
            joint.ChildBoneName = bone.Name;
            definition.Joints.push_back(joint);
        }
        skeleton.AddBone(bone);
        definition.Bodies.push_back({bone.Name, 1, .1f, .2f});
    }
    SkeletonPose pose;
    pose.ResetToBindPose(skeleton);
    RagdollRuntime ragdoll;
    RagdollConstraintSolver solver;
    RagdollPhysicsBridge bridge;
    Scene scene;
    if (ragdoll.Build(skeleton, definition) == false || ragdoll.CaptureAnimationPose(pose) == false ||
        solver.Initialize(ragdoll) == false || bridge.CreateBodies(scene, ragdoll) == false)
    {
        return false;
    }
    for (const auto& binding : bridge.GetBindings())
    {
        Entity bodyEntity = binding.BodyEntity;
        bodyEntity.GetComponent<RigidBodyComponent>().UseGravity = false;
    }
    bridge.FindEntity(0).GetComponent<RigidBodyComponent>().SetBodyType(BodyType::Static);
    const Entity sample = bridge.FindEntity(1);
    const auto inverse = ComputeWorldInverseInertia(&sample.GetComponent<TransformComponent>(),
        &sample.GetComponent<RigidBodyComponent>(), &sample.GetComponent<ColliderComponent>());
    if (inverse[1][1] <= 0 || std::isfinite(inverse[1][1]) == false)
    {
        return false;
    }
    const float inertia = 1.0f / inverse[1][1];
    for (int step = 0; step < 360; ++step)
    {
        for (std::size_t k = 0; k < solver.GetConstraints().size(); ++k)
        {
            const auto& joint = solver.GetConstraints()[k];
            const float effectiveInertia = k == 0 ? inertia : inertia * .5f;
            const RagdollJointMotorSettings settings{true, {16 * effectiveInertia, 8 * effectiveInertia, 20 * effectiveInertia}};
            auto local = pose.GetLocalTransform(joint.ChildBone);
            local.Rotation = math::Quat::FromAxisAngle({0, 1, 0}, step >= static_cast<int>(k) * 60 ? .2f : 0.0f);
            if (pose.SetLocalTransform(joint.ChildBone, local) == false)
            {
                return false;
            }
            const auto target = MakeJointMotorTarget(skeleton, pose, joint);
            if (target.has_value() == false || ApplyRagdollJointMotor(scene, bridge, joint, settings, *target).IsValid == false)
            {
                return false;
            }
        }
        scene.GetPhysicsWorld().Step(scene, 1.0f / 120.0f);
        if (bridge.SyncPhysicsToRagdoll(scene, ragdoll) == false || solver.Solve(ragdoll) == false || bridge.SyncRagdollToPhysics(scene, ragdoll, false) == false)
        {
            return false;
        }
    }
    float maximumAngleError = 0;
    float maximumAnchorError = 0;
    for (const auto& joint : solver.GetConstraints())
    {
        const auto* pParent = ragdoll.FindBody(joint.ParentBone);
        const auto* pChild = ragdoll.FindBody(joint.ChildBone);
        const auto desired = MakeJointMotorTarget(skeleton, pose, joint);
        if (pParent == nullptr || pChild == nullptr || desired.has_value() == false)
        {
            return false;
        }
        const auto relative = pParent->Rotation.Conjugate() * pChild->Rotation;
        const auto error = math::lie::SO3Log(desired->RelativeRotation * relative.Conjugate());
        const auto parentAnchor = pParent->Position + pParent->Rotation.Rotate(joint.ParentLocalAnchor);
        const auto childAnchor = pChild->Position + pChild->Rotation.Rotate(joint.ChildLocalAnchor);
        if (error.has_value() == false || error->Length() > .05f || (parentAnchor - childAnchor).Length() > .03f)
        {
            return false;
        }
        maximumAngleError = std::max(maximumAngleError, error->Length());
        maximumAnchorError = std::max(maximumAnchorError, (parentAnchor - childAnchor).Length());
    }
    std::cout << "Ragdoll chain angle_rad=" << maximumAngleError << " anchor_m=" << maximumAnchorError << '\n';
    return true;
}
}

bool RunRagdollJointMotorSelfTests()
{
    Skeleton skeleton;
    Bone root{};
    root.Name = "Root";
    root.Parent = InvalidBoneIndex;
    const auto rootIndex = skeleton.AddBone(root);
    Bone child{};
    child.Name = "Child";
    child.Parent = rootIndex;
    child.BindLocalTransform.Translation = {0, .5f, 0};
    const auto childIndex = skeleton.AddBone(child);
    RagdollDefinition definition{};
    definition.Bodies.push_back({"Root", 1, .1f, .2f});
    definition.Bodies.push_back({"Child", 1, .1f, .2f});
    RagdollJointDefinition jointDefinition{};
    jointDefinition.ParentBoneName = "Root";
    jointDefinition.ChildBoneName = "Child";
    jointDefinition.TwistMinRadians = -.5f;
    jointDefinition.TwistMaxRadians = .5f;
    definition.Joints.push_back(jointDefinition);
    SkeletonPose pose;
    pose.ResetToBindPose(skeleton);
    RagdollRuntime ragdoll;
    RagdollConstraintSolver constraintSolver;
    Scene scene;
    RagdollPhysicsBridge bridge;
    if (ragdoll.Build(skeleton, definition) == false || ragdoll.CaptureAnimationPose(pose) == false ||
        constraintSolver.Initialize(ragdoll) == false || bridge.CreateBodies(scene, ragdoll) == false)
    {
        return false;
    }
    const auto& joint = constraintSolver.GetConstraints().front();
    Entity parent = bridge.FindEntity(rootIndex);
    Entity childEntity = bridge.FindEntity(childIndex);
    auto& parentBody = parent.GetComponent<RigidBodyComponent>();
    auto& childBody = childEntity.GetComponent<RigidBodyComponent>();
    parentBody.UseGravity = false;
    childBody.UseGravity = false;
    auto animationTarget = pose.GetLocalTransform(childIndex);
    animationTarget.Rotation = math::Quat::FromAxisAngle({0, 1, 0}, .8f);
    if (pose.SetLocalTransform(childIndex, animationTarget) == false)
    {
        return false;
    }
    const auto sampledTarget = MakeJointMotorTarget(skeleton, pose, joint);
    if (sampledTarget.has_value() == false)
    {
        return false;
    }
    auto target = *sampledTarget;
    RagdollJointMotorSettings settings{};
    const auto disabled = ApplyRagdollJointMotor(scene, bridge, joint, settings, target);
    if (disabled.IsValid == false || disabled.IsApplied || parentBody.Torque.LengthSq() != 0 || childBody.Torque.LengthSq() != 0)
    {
        return false;
    }
    settings.Enabled = true;
    settings.Controller = {16, 8, 20};
    const auto pair = ApplyRagdollJointMotor(scene, bridge, joint, settings, target);
    if (pair.IsValid == false || pair.IsTargetLimited == false || (parentBody.Torque + childBody.Torque).Length() > 1e-5f || childBody.Torque.LengthSq() == 0)
    {
        return false;
    }
    auto missingJoint = joint;
    missingJoint.ChildBone = InvalidBoneIndex;
    const auto previousParentTorque = parentBody.Torque;
    if (ApplyRagdollJointMotor(scene, bridge, missingJoint, settings, target).IsValid ||
        (parentBody.Torque - previousParentTorque).LengthSq() != 0)
    {
        return false;
    }
    parentBody.Torque = {};
    childBody.Torque = {};
    parentBody.SetBodyType(BodyType::Static);
    childBody.Orientation = math::Quat::FromAxisAngle({0, 1, 0}, .5f);
    childBody.OrientationInitialized = true;
    auto& childTransform = childEntity.GetComponent<TransformComponent>();
    childTransform.Rotation = childBody.Orientation.ToEulerXYZ();
    const auto inverse = ComputeWorldInverseInertia(&childTransform, &childBody, &childEntity.GetComponent<ColliderComponent>());
    const float inertia = 1.0f / inverse[1][1];
    if (std::isfinite(inertia) == false || inertia <= 0)
    {
        return false;
    }
    settings.Controller = {16 * inertia, 8 * inertia, 20 * inertia};
    target.RelativeRotation = math::Quat::Identity();
    for (int step = 0; step < 360; ++step)
    {
        if (ApplyRagdollJointMotor(scene, bridge, joint, settings, target).IsValid == false)
        {
            return false;
        }
        scene.GetPhysicsWorld().Step(scene, 1.0f / 120.0f);
        if (bridge.SyncPhysicsToRagdoll(scene, ragdoll) == false || constraintSolver.Solve(ragdoll) == false || bridge.SyncRagdollToPhysics(scene, ragdoll, false) == false)
        {
            return false;
        }
    }
    const auto error = math::lie::SO3Log(childBody.Orientation);
    if (error.has_value() == false)
    {
        return false;
    }
    std::cout << "Ragdoll joint inertia=" << inertia << " angle_rad=" << error->Length() << " omega=" << childBody.AngularVelocity.Length() << '\n';
    return error->Length() <= .02f && childBody.AngularVelocity.Length() <= .05f && RunSingleBodyMotorTest() && RunChainMotorTest()
        && RunLightBodyMotorTests();
}
}
