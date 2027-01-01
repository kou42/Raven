#include "Raven/Physics/RigidBody/JointConstraintSolver.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Raven/Math/Lie/Rotation.h"
#include "Raven/Math/Rotation/QuaternionOperations.h"

namespace Raven::ph
{
namespace
{

constexpr std::uint32_t VelocityIterations = 20;
constexpr float LinearTolerance = 1.0e-3f;
constexpr float AngularTolerance = 1.0e-2f;
constexpr float MinimumEffectiveMass = 1.0e-12f;
// 投影側のContactSlopと同じ深さまで沈める。0で止めると接触の検出が毎Step切り替わる。
constexpr float RestingPenetration = 0.0005f;
// 反復中に速度が増えても候補から漏れないように、現在速度による移動量へ加える余裕。
constexpr float CandidateMargin = 0.05f;

struct SolverBody
{
    RigidBodyView View{};
    math::Vec3 Center{};
    math::Mat3 InverseInertia{};
    float InverseMass = 0.0f;
};

// 軸まわりの相対角速度を MaximumSpeed 以下に抑える片側拘束。
struct AngularRow
{
    math::Vec3 Axis{};
    math::Vec3 ResponseA{};
    math::Vec3 ResponseB{};
    float EffectiveMass = 0.0f;
    float MaximumSpeed = 0.0f;
    float Impulse = 0.0f;
};

struct JointRow
{
    std::size_t Parent = 0;
    std::size_t Child = 0;
    math::Vec3 ParentArm{};
    math::Vec3 ChildArm{};
    math::Mat3 InverseMass{};
    AngularRow Limits[3];
    int LimitCount = 0;
};

struct StaticContactRow
{
    std::size_t Body = 0;
    math::Vec3 Arm{};
    math::Vec3 Normal{};
    math::Vec3 NormalResponse{};
    math::Mat3 PointResponse{};
    float NormalMass = 0.0f;
    float MinimumSpeed = 0.0f;
    float StaticFriction = 0.0f;
    float DynamicFriction = 0.0f;
    float NormalImpulse = 0.0f;
    math::Vec3 TangentImpulse{};
};

SolverBody MakeSolverBody(const RigidBodyView& view)
{
    SolverBody body{};
    body.View = view;
    body.Center = GetWorldCenterOfMass(view);
    // Sleep中の剛体は位置を積分しないため、起きている相手からは動かない剛体として扱う。
    if (view.pState->Type == BodyType::Dynamic && view.pState->IsSleeping == false)
    {
        body.InverseMass = view.pState->InverseMass;
        body.InverseInertia = ComputeWorldInverseInertia(*view.pRotation, view.pState, view.pShape);
    }
    return body;
}

math::Quat GetOrientation(const SolverBody& body)
{
    return body.View.pState->OrientationInitialized ? body.View.pState->Orientation.Normalized()
        : PhysicsOrientationFromEuler(*body.View.pRotation);
}

math::Vec3 GetPointVelocity(const SolverBody& body, const math::Vec3& arm)
{
    return body.View.pState->LinearVelocity + math::Vec3::Cross(body.View.pState->AngularVelocity, arm);
}

void ApplyImpulse(SolverBody& body, const math::Vec3& arm, const math::Vec3& impulse)
{
    if (body.InverseMass <= 0.0f)
    {
        return;
    }
    body.View.pState->LinearVelocity += impulse * body.InverseMass;
    body.View.pState->AngularVelocity += body.InverseInertia * math::Vec3::Cross(arm, impulse);
}

// 作用点へのインパルスから、その点の速度変化を求める3x3行列。
math::Mat3 ComputePointResponse(const SolverBody& body, const math::Vec3& arm)
{
    math::Mat3 result{};
    if (body.InverseMass <= 0.0f)
    {
        return result;
    }
    for (int column = 0; column < 3; ++column)
    {
        math::Vec3 direction{};
        direction[column] = 1.0f;
        const auto angular = body.InverseInertia * math::Vec3::Cross(arm, direction);
        const auto response = direction * body.InverseMass + math::Vec3::Cross(angular, arm);
        for (int row = 0; row < 3; ++row)
        {
            result[row][column] = response[row];
        }
    }
    return result;
}

// remainingは可動域の端までの角度。端を越える分はこのStepで残りを使い切る速度まで許す。
// 既に越えている場合は外向きの速度だけを止め、姿勢の戻しは積分後の位置補正に任せる。
void AddLimit(JointRow& joint, const SolverBody& parent, const SolverBody& child,
    const math::Vec3& axis, float remaining, float dt)
{
    AngularRow row{};
    row.Axis = axis;
    row.ResponseA = parent.InverseInertia * axis;
    row.ResponseB = child.InverseInertia * axis;
    row.EffectiveMass = math::Vec3::Dot(axis, row.ResponseA + row.ResponseB);
    row.MaximumSpeed = std::max(remaining, 0.0f) / dt;
    if (std::isfinite(row.MaximumSpeed) == false || row.EffectiveMass <= MinimumEffectiveMass)
    {
        return;
    }
    joint.Limits[joint.LimitCount] = row;
    ++joint.LimitCount;
}

bool BuildJoint(const JointConstraint& joint, float dt, const std::vector<SolverBody>& bodies, JointRow& result)
{
    if (joint.pFrame == nullptr || joint.Parent >= bodies.size() || joint.Child >= bodies.size()
        || joint.Parent == joint.Child)
    {
        return false;
    }
    const JointConstraintFrame& constraint = *joint.pFrame;
    const auto& parent = bodies[joint.Parent];
    const auto& child = bodies[joint.Child];
    if (parent.InverseMass + child.InverseMass <= 0.0f)
    {
        return false;
    }
    result.Parent = joint.Parent;
    result.Child = joint.Child;
    const auto parentRotation = GetOrientation(parent);
    const auto childRotation = GetOrientation(child);
    result.ParentArm = *parent.View.pPosition + parentRotation.Rotate(constraint.ParentLocalAnchor) - parent.Center;
    result.ChildArm = *child.View.pPosition + childRotation.Rotate(constraint.ChildLocalAnchor) - child.Center;
    const auto inverse = (ComputePointResponse(parent, result.ParentArm)
        + ComputePointResponse(child, result.ChildArm)).Inverse();
    if (inverse.has_value() == false)
    {
        return false;
    }
    result.InverseMass = *inverse;

    const auto frame = (parentRotation * constraint.ReferenceRelativeRotation).Normalized();
    const auto delta = (frame.Inversed() * childRotation).Normalized();
    const auto decomposition = math::DecomposeSwingTwist(delta, constraint.TwistAxisLocal);
    if (decomposition.has_value() == false)
    {
        return true;
    }
    const auto swing = math::lie::SO3Log(decomposition->m_Swing);
    if (swing.has_value() && swing->Length() > 1.0e-4f)
    {
        const float angle = swing->Length();
        AddLimit(result, parent, child, frame.Rotate(*swing / angle), constraint.SwingLimitRadians - angle, dt);
    }
    const auto twist = frame.Rotate(constraint.TwistAxisLocal);
    AddLimit(result, parent, child, twist, constraint.TwistMaxRadians - decomposition->m_TwistAngle, dt);
    AddLimit(result, parent, child, twist * -1.0f, decomposition->m_TwistAngle - constraint.TwistMinRadians, dt);
    return true;
}

// カプセルの端点から静的形状への隙間と、形状から離れる向きの法線を求める。
// 端点の中心がBox内部にある深い貫入は、通常の接触と積分後の再評価に任せる。
bool FindGap(const StaticSupport& support, const math::Vec3& endpoint, float radius, math::Vec3& normal, float& gap)
{
    if (support.IsPlane)
    {
        normal = support.Plane.Normal;
        gap = math::Vec3::Dot(endpoint - support.Plane.Point, normal) - radius;
        return true;
    }
    const auto local = support.Box.ToLocalPoint(endpoint);
    math::Vec3 closest{};
    for (int axis = 0; axis < 3; ++axis)
    {
        closest[axis] = std::clamp(local[axis], -support.Box.HalfExtents[axis], support.Box.HalfExtents[axis]);
    }
    const auto offset = endpoint - support.Box.ToWorldPoint(closest);
    const float distance = offset.Length();
    if (distance <= 1.0e-6f)
    {
        return false;
    }
    normal = offset / distance;
    gap = distance - radius;
    return true;
}

void AddStaticContacts(std::span<const StaticSupport> supports,
    const std::function<bool(std::size_t, std::size_t)>& isIgnored, std::size_t bodyIndex,
    const SolverBody& body, const JointBody& material, float dt, std::vector<StaticContactRow>& contacts)
{
    Capsule capsule{};
    const RigidBodyShape* pShape = body.View.pShape;
    if (body.InverseMass <= 0.0f || pShape == nullptr || material.IsTrigger
        || pShape->Type != ColliderType::Capsule
        || TryBuildCapsule({ *body.View.pPosition, *body.View.pRotation }, pShape->Offset,
            pShape->Radius, pShape->HalfLength, capsule) == false)
    {
        return;
    }
    for (std::size_t supportIndex = 0; supportIndex < supports.size(); ++supportIndex)
    {
        const StaticSupport& support = supports[supportIndex];
        if (isIgnored(bodyIndex, supportIndex) == true)
        {
            continue;
        }
        for (const auto& endpoint : { capsule.SegmentA, capsule.SegmentB })
        {
            math::Vec3 normal{};
            float gap = 0.0f;
            if (FindGap(support, endpoint, capsule.Radius, normal, gap) == false)
            {
                continue;
            }
            StaticContactRow row{};
            row.Body = bodyIndex;
            row.Arm = endpoint - normal * capsule.Radius - body.Center;
            if (gap > CandidateMargin + GetPointVelocity(body, row.Arm).Length() * dt)
            {
                continue;
            }
            row.Normal = normal;
            row.PointResponse = ComputePointResponse(body, row.Arm);
            row.NormalResponse = row.PointResponse * normal;
            row.NormalMass = math::Vec3::Dot(normal, row.NormalResponse);
            if (row.NormalMass <= MinimumEffectiveMass)
            {
                continue;
            }
            row.MinimumSpeed = -std::max(gap + RestingPenetration, 0.0f) / dt;
            row.StaticFriction = std::sqrt(std::max(0.0f, material.StaticFriction)
                * std::max(0.0f, support.StaticFriction));
            row.DynamicFriction = std::sqrt(std::max(0.0f, material.DynamicFriction)
                * std::max(0.0f, support.DynamicFriction));
            contacts.push_back(row);
        }
    }
}

void SolveLimit(SolverBody& parent, SolverBody& child, AngularRow& row)
{
    const float speed = math::Vec3::Dot(row.Axis, child.View.pState->AngularVelocity - parent.View.pState->AngularVelocity);
    const float impulse = std::max(row.Impulse + (speed - row.MaximumSpeed) / row.EffectiveMass, 0.0f);
    const float delta = impulse - row.Impulse;
    row.Impulse = impulse;
    if (parent.InverseMass > 0.0f)
    {
        parent.View.pState->AngularVelocity += row.ResponseA * delta;
    }
    if (child.InverseMass > 0.0f)
    {
        child.View.pState->AngularVelocity -= row.ResponseB * delta;
    }
}

void SolveStaticContact(SolverBody& body, StaticContactRow& row)
{
    const float normalSpeed = math::Vec3::Dot(GetPointVelocity(body, row.Arm), row.Normal);
    const float normalImpulse = std::max(row.NormalImpulse + (row.MinimumSpeed - normalSpeed) / row.NormalMass, 0.0f);
    ApplyImpulse(body, row.Arm, row.Normal * (normalImpulse - row.NormalImpulse));
    row.NormalImpulse = normalImpulse;

    const auto velocity = GetPointVelocity(body, row.Arm);
    const auto tangent = velocity - row.Normal * math::Vec3::Dot(velocity, row.Normal);
    auto candidate = row.TangentImpulse;
    const float speed = tangent.Length();
    if (speed > 1.0e-6f)
    {
        const auto direction = tangent / speed;
        const float mass = math::Vec3::Dot(direction, row.PointResponse * direction);
        if (mass > MinimumEffectiveMass)
        {
            candidate -= direction * (speed / mass);
        }
    }
    // 累積した摩擦を現在の法線荷重に対するCoulombの範囲へ収める。
    const float length = candidate.Length();
    if (length > row.StaticFriction * row.NormalImpulse)
    {
        candidate = candidate * std::min(1.0f, row.DynamicFriction * row.NormalImpulse / std::max(length, 1.0e-12f));
    }
    ApplyImpulse(body, row.Arm, candidate - row.TangentImpulse);
    row.TangentImpulse = candidate;
}

// 質量中心への力積に相当する補正を、位置と姿勢へ直接加える。
void ApplyPoseCorrection(const SolverBody& body, const math::Vec3& arm, const math::Vec3& correction)
{
    if (body.InverseMass <= 0.0f)
    {
        return;
    }
    const math::Vec3 translation = correction * body.InverseMass;
    ApplyRigidBodyRotationCorrection(*body.View.pRotation, body.View.pState,
        body.InverseInertia * math::Vec3::Cross(arm, correction));
    if (body.View.UsesShapeCenter() == true)
    {
        SetOriginFromCenter(body.View, body.Center + translation);
        return;
    }
    *body.View.pPosition += translation;
}

} // namespace

void SolveJointConstraintVelocities(
    std::span<const JointBody> jointBodies,
    std::span<const JointConstraint> joints,
    const JointContactInput& input,
    const ContactSolverSettings& settings,
    float dt)
{
    if (joints.empty() || dt <= 0.0f)
    {
        return;
    }
    std::vector<SolverBody> bodies;
    bodies.reserve(jointBodies.size());
    for (const JointBody& body : jointBodies)
    {
        bodies.push_back(MakeSolverBody(body.View));
    }
    std::vector<JointRow> rows;
    rows.reserve(joints.size());
    for (const JointConstraint& joint : joints)
    {
        JointRow row{};
        if (BuildJoint(joint, dt, bodies, row))
        {
            rows.push_back(row);
        }
    }
    if (rows.empty())
    {
        return;
    }

    std::vector<StaticContactRow> contacts;
    for (std::size_t index = 0; index < bodies.size(); ++index)
    {
        AddStaticContacts(input.Supports, input.IsIgnored, index, bodies[index], jointBodies[index], dt, contacts);
    }

    // 前の反復からの速度変化が十分小さければ終える。検出済みの接触による変化も次の反復で判定に入る。
    std::vector<math::Vec3> previous(bodies.size() * 2);
    bool isFirst = true;
    const auto solveJoints = [&]()
    {
        bool isConverged = isFirst == false;
        for (std::size_t index = 0; index < bodies.size(); ++index)
        {
            const auto& body = *bodies[index].View.pState;
            auto& linear = previous[index * 2];
            auto& angular = previous[index * 2 + 1];
            isConverged = isConverged && (body.LinearVelocity - linear).LengthSq() <= LinearTolerance * LinearTolerance
                && (body.AngularVelocity - angular).LengthSq() <= AngularTolerance * AngularTolerance;
            linear = body.LinearVelocity;
            angular = body.AngularVelocity;
        }
        isFirst = false;
        if (isConverged)
        {
            return false;
        }
        for (auto& contact : contacts)
        {
            SolveStaticContact(bodies[contact.Body], contact);
        }
        for (auto& row : rows)
        {
            auto& parent = bodies[row.Parent];
            auto& child = bodies[row.Child];
            for (int limit = 0; limit < row.LimitCount; ++limit)
            {
                SolveLimit(parent, child, row.Limits[limit]);
            }
            const auto velocity = GetPointVelocity(child, row.ChildArm) - GetPointVelocity(parent, row.ParentArm);
            const auto impulse = row.InverseMass * velocity;
            ApplyImpulse(parent, row.ParentArm, impulse);
            ApplyImpulse(child, row.ChildArm, impulse * -1.0f);
        }
        return true;
    };
    SolveContactConstraintVelocities(input.Contacts, settings, VelocityIterations, solveJoints);
}

void CorrectJointAnchors(const RigidBodyView& parentView, const RigidBodyView& childView, const JointConstraintFrame& frame)
{
    const SolverBody parent = MakeSolverBody(parentView);
    const SolverBody child = MakeSolverBody(childView);
    const auto parentAnchor = *parentView.pPosition + GetOrientation(parent).Rotate(frame.ParentLocalAnchor);
    const auto childAnchor = *childView.pPosition + GetOrientation(child).Rotate(frame.ChildLocalAnchor);
    const auto parentArm = parentAnchor - parent.Center;
    const auto childArm = childAnchor - child.Center;
    const auto inverse = (ComputePointResponse(parent, parentArm) + ComputePointResponse(child, childArm)).Inverse();
    if (inverse.has_value() == false)
    {
        return;
    }
    const auto correction = *inverse * (childAnchor - parentAnchor);
    ApplyPoseCorrection(parent, parentArm, correction);
    ApplyPoseCorrection(child, childArm, correction * -1.0f);
}

} // namespace Raven::ph
