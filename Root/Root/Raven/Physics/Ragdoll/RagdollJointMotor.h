#pragma once
#include "Raven/Physics/Ragdoll/RagdollConstraintSolver.h"
#include "Raven/Physics/Ragdoll/RagdollPhysicsBridge.h"
#include "Raven/Math/Control/OrientationController.h"

namespace Raven
{
struct RagdollJointMotorSettings
{
    bool Enabled = false;
    math::control::OrientationControllerConfig<float> Controller{};
    // 固定Stepの秒数。正の値ならStep後の角速度を見込んだ半陰的なPDを使う。
    // 0は従来の陽的なPD。軽い剛体では Kd * dt / 慣性 が2を超えると角速度が反転して増える。
    float FixedDeltaTime = 0.0f;
};

struct JointMotorTarget
{
    math::Quat RelativeRotation = math::Quat::Identity();
    math::Vec3 RelativeAngularVelocity{};
};

struct JointMotorResult
{
    bool IsValid = false;
    bool IsApplied = false;
    bool IsTargetLimited = false;
    math::Quat EffectiveTarget = math::Quat::Identity();
    math::control::OrientationControlResult<float> Control{};
};

// Animation のローカル Bone 回転の積から親子の目標相対姿勢を作ります。
[[nodiscard]] std::optional<JointMotorTarget> MakeJointMotorTarget(const Skeleton& skeleton,
    const SkeletonPose& pose, const RagdollJointConstraint& joint);

// 呼出側が Physics 固定 Step の直前に一度だけ呼びます。Entity は呼出中だけ取得します。
[[nodiscard]] JointMotorResult ApplyRagdollJointMotor(Scene& scene, const RagdollPhysicsBridge& bridge,
    const RagdollJointConstraint& joint, const RagdollJointMotorSettings& settings, const JointMotorTarget& target);
}
