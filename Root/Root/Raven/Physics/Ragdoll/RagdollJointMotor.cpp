#include "Raven/Physics/Ragdoll/RagdollJointMotor.h"
#include "Raven/Math/Rotation/QuaternionOperations.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Scene/Scene.h"

namespace Raven
{
std::optional<JointMotorTarget> MakeJointMotorTarget(const Skeleton& skeleton, const SkeletonPose& pose, const RagdollJointConstraint& joint)
{
    if (pose.GetBoneCount() != skeleton.GetBoneCount() || joint.ParentBone >= skeleton.GetBoneCount() || joint.ChildBone >= skeleton.GetBoneCount())
    {
        return std::nullopt;
    }
    const auto globalRotation = [&](BoneIndex index) -> std::optional<math::Quat> {
        math::Quat result = math::Quat::Identity();
        while (index != InvalidBoneIndex)
        {
            const auto& local = pose.GetLocalTransform(index).Rotation;
            if (std::isfinite(local.LengthSq()) == false || local.LengthSq() <= math::Epsilon)
            {
                return std::nullopt;
            }
            result = (local.Normalized() * result).Normalized();
            index = skeleton.GetBone(index).Parent;
        }
        return result;
    };
    const auto parent = globalRotation(joint.ParentBone);
    const auto child = globalRotation(joint.ChildBone);
    if (parent.has_value() == false || child.has_value() == false)
    {
        return std::nullopt;
    }
    return JointMotorTarget{parent->Conjugate() * *child, {}};
}

JointMotorResult ApplyRagdollJointMotor(Scene& scene, const RagdollPhysicsBridge& bridge,
    const RagdollJointConstraint& joint, const RagdollJointMotorSettings& settings, const JointMotorTarget& target)
{
    JointMotorResult result{};
    if (settings.Enabled == false)
    {
        result.IsValid = true;
        return result;
    }
    const Entity parent = bridge.FindEntity(joint.ParentBone);
    const Entity child = bridge.FindEntity(joint.ChildBone);
    if (parent == child || scene.IsEntityAlive(parent) == false || scene.IsEntityAlive(child) == false)
    {
        return result;
    }
    const auto* pParent = scene.TryGetComponent<RigidBodyComponent>(parent.GetIndex());
    const auto* pChild = scene.TryGetComponent<RigidBodyComponent>(child.GetIndex());
    const auto* pParentTransform = scene.TryGetComponent<TransformComponent>(parent.GetIndex());
    const auto* pChildTransform = scene.TryGetComponent<TransformComponent>(child.GetIndex());
    if (pParent == nullptr || pChild == nullptr || pParentTransform == nullptr || pChildTransform == nullptr ||
        std::isfinite(settings.FixedDeltaTime) == false || settings.FixedDeltaTime < 0.0f ||
        std::isfinite(joint.SwingLimitRadians) == false || joint.SwingLimitRadians < 0 ||
        std::isfinite(joint.TwistMinRadians) == false || std::isfinite(joint.TwistMaxRadians) == false || joint.TwistMinRadians > joint.TwistMaxRadians)
    {
        return result;
    }
    auto parentRotation = pParent->OrientationInitialized ? pParent->Orientation : math::Quat::FromEulerXYZ(pParentTransform->Rotation.x, pParentTransform->Rotation.y, pParentTransform->Rotation.z);
    auto childRotation = pChild->OrientationInitialized ? pChild->Orientation : math::Quat::FromEulerXYZ(pChildTransform->Rotation.x, pChildTransform->Rotation.y, pChildTransform->Rotation.z);
    if (std::isfinite(parentRotation.LengthSq()) == false || std::isfinite(childRotation.LengthSq()) == false ||
        parentRotation.LengthSq() <= math::Epsilon || childRotation.LengthSq() <= math::Epsilon)
    {
        return result;
    }
    parentRotation.Normalize();
    childRotation.Normalize();
    // 既存 Constraint と同じく、開始時の相対姿勢からの差分を Swing/Twist で制限します。
    const auto delta = joint.ReferenceRelativeRotation.Conjugate() * target.RelativeRotation;
    const auto decomposition = math::DecomposeSwingTwist(delta, joint.TwistAxisLocal);
    if (decomposition.has_value() == false)
    {
        return result;
    }
    const auto swingError = math::lie::SO3Log(decomposition->m_Swing);
    if (swingError.has_value() == false)
    {
        return result;
    }
    const float angle = swingError->Length();
    const float limitedTwist = std::clamp(decomposition->m_TwistAngle, joint.TwistMinRadians, joint.TwistMaxRadians);
    const auto limitedSwing = math::lie::SO3Exp(angle > joint.SwingLimitRadians ? *swingError * (joint.SwingLimitRadians / angle) : *swingError);
    if (limitedSwing.has_value() == false)
    {
        return result;
    }
    result.IsTargetLimited = angle > joint.SwingLimitRadians || limitedTwist != decomposition->m_TwistAngle;
    result.EffectiveTarget = (joint.ReferenceRelativeRotation * *limitedSwing * math::Quat::FromAxisAngle(joint.TwistAxisLocal, limitedTwist)).Normalized();
    result.Control = math::control::EvaluateOrientationPD(settings.Controller, childRotation,
        parentRotation * result.EffectiveTarget, pChild->AngularVelocity - pParent->AngularVelocity,
        parentRotation.Rotate(target.RelativeAngularVelocity));
    if (result.Control.Status != math::control::ControlStatus::Success)
    {
        return result;
    }
    if (settings.FixedDeltaTime > 0.0f)
    {
        // Step後の相対角速度 w' = w + dt * A * torque と角度誤差 e - dt * w' を使って解く。
        // Aは親子の世界逆慣性の和。固定側はゼロになるため、動く側の応答だけを見込む。
        const float dt = settings.FixedDeltaTime;
        const auto response = ph::ComputeWorldInverseInertia(pParentTransform, pParent,
            scene.TryGetComponent<ColliderComponent>(parent.GetIndex())) + ph::ComputeWorldInverseInertia(pChildTransform,
            pChild, scene.TryGetComponent<ColliderComponent>(child.GetIndex()));
        const auto system = math::Mat3::Identity()
            + response * (dt * (settings.Controller.Kd + settings.Controller.Kp * dt));
        const auto inverse = system.Inverse();
        const auto velocityError = parentRotation.Rotate(target.RelativeAngularVelocity)
            - (pChild->AngularVelocity - pParent->AngularVelocity);
        if (inverse.has_value() == false)
        {
            result.Control.Status = math::control::ControlStatus::NumericalFailure;
            return result;
        }
        const auto torque = *inverse * (result.Control.RawTorqueWorld + velocityError * (settings.Controller.Kp * dt));
        const float magnitude = torque.Length();
        if (std::isfinite(magnitude) == false)
        {
            result.Control.Status = math::control::ControlStatus::NumericalFailure;
            return result;
        }
        // 従来と同じノルム上限を、解いた後のトルクへ適用する。
        result.Control.RawTorqueWorld = torque;
        result.Control.IsSaturated = magnitude > settings.Controller.MaximumTorque;
        result.Control.AppliedTorqueWorld = result.Control.IsSaturated
            ? torque * (settings.Controller.MaximumTorque / magnitude) : torque;
    }
    result.IsValid = scene.GetPhysicsWorld().AddTorquePair(scene, parent, child, result.Control.AppliedTorqueWorld);
    result.IsApplied = result.IsValid && (pParent->Type == BodyType::Dynamic || pChild->Type == BodyType::Dynamic);
    return result;
}
}
