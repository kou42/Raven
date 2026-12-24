#include "Raven/Physics/Solver/JointVelocitySolver.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "Raven/Math/Lie/Rotation.h"
#include "Raven/Math/Rotation/QuaternionOperations.h"
#include "Raven/Physics/Collision/Capsule.h"
#include "Raven/Physics/Collision/OBB.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"

namespace Raven
{
namespace ph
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
    Entity Body;
    RigidBodyComponent* pBody = nullptr;
    const TransformComponent* pTransform = nullptr;
    const ColliderComponent* pCollider = nullptr;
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

struct StaticShape
{
    Entity Shape;
    const ColliderComponent* pCollider = nullptr;
    OBB Box{};
    math::Vec3 PlaneNormal{};
    math::Vec3 PlanePoint{};
};

std::optional<std::size_t> FindOrAddBody(Scene& scene, Entity entity, std::vector<SolverBody>& bodies)
{
    for (std::size_t index = 0; index < bodies.size(); ++index)
    {
        if (bodies[index].Body == entity)
        {
            return index;
        }
    }
    if (scene.IsEntityAlive(entity) == false)
    {
        return std::nullopt;
    }
    SolverBody body{};
    body.Body = entity;
    body.pBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
    body.pTransform = scene.TryGetComponent<TransformComponent>(entity.GetIndex());
    body.pCollider = scene.TryGetComponent<ColliderComponent>(entity.GetIndex());
    if (body.pBody == nullptr || body.pTransform == nullptr || body.pBody->IsCenterOfMassBlocked())
    {
        return std::nullopt;
    }
    body.Center = GetWorldCenterOfMass(body.pBody, *body.pTransform, body.pCollider);
    // Sleep中の剛体は位置を積分しないため、起きている相手からは動かない剛体として扱う。
    if (body.pBody->Type == BodyType::Dynamic && body.pBody->IsSleeping == false)
    {
        body.InverseMass = body.pBody->InverseMass;
        body.InverseInertia = ComputeWorldInverseInertia(body.pTransform, body.pBody, body.pCollider);
    }
    bodies.push_back(body);
    return bodies.size() - 1;
}

math::Quat GetOrientation(const SolverBody& body)
{
    return body.pBody->OrientationInitialized ? body.pBody->Orientation.Normalized()
        : PhysicsOrientationFromEuler(body.pTransform->Rotation);
}

math::Vec3 GetPointVelocity(const SolverBody& body, const math::Vec3& arm)
{
    return body.pBody->LinearVelocity + math::Vec3::Cross(body.pBody->AngularVelocity, arm);
}

void ApplyImpulse(SolverBody& body, const math::Vec3& arm, const math::Vec3& impulse)
{
    if (body.InverseMass <= 0.0f)
    {
        return;
    }
    body.pBody->LinearVelocity += impulse * body.InverseMass;
    body.pBody->AngularVelocity += body.InverseInertia * math::Vec3::Cross(arm, impulse);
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

bool BuildJoint(Scene& scene, const JointVelocityConstraint& constraint, float dt,
    std::vector<SolverBody>& bodies, JointRow& result)
{
    const auto parentIndex = FindOrAddBody(scene, constraint.Parent, bodies);
    const auto childIndex = FindOrAddBody(scene, constraint.Child, bodies);
    if (parentIndex.has_value() == false || childIndex.has_value() == false || *parentIndex == *childIndex)
    {
        return false;
    }
    const auto& parent = bodies[*parentIndex];
    const auto& child = bodies[*childIndex];
    if (parent.InverseMass + child.InverseMass <= 0.0f)
    {
        return false;
    }
    result.Parent = *parentIndex;
    result.Child = *childIndex;
    const auto parentRotation = GetOrientation(parent);
    const auto childRotation = GetOrientation(child);
    result.ParentArm = parent.pTransform->Position + parentRotation.Rotate(constraint.ParentLocalAnchor) - parent.Center;
    result.ChildArm = child.pTransform->Position + childRotation.Rotate(constraint.ChildLocalAnchor) - child.Center;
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
bool FindGap(const StaticShape& shape, const math::Vec3& endpoint, float radius, math::Vec3& normal, float& gap)
{
    if (shape.pCollider->Type == ColliderType::Plane)
    {
        normal = shape.PlaneNormal;
        gap = math::Vec3::Dot(endpoint - shape.PlanePoint, normal) - radius;
        return true;
    }
    const auto local = shape.Box.ToLocalPoint(endpoint);
    math::Vec3 closest{};
    for (int axis = 0; axis < 3; ++axis)
    {
        closest[axis] = std::clamp(local[axis], -shape.Box.HalfExtents[axis], shape.Box.HalfExtents[axis]);
    }
    const auto offset = endpoint - shape.Box.ToWorldPoint(closest);
    const float distance = offset.Length();
    if (distance <= 1.0e-6f)
    {
        return false;
    }
    normal = offset / distance;
    gap = distance - radius;
    return true;
}

void CollectStaticShapes(Scene& scene, std::vector<StaticShape>& shapes)
{
    for (auto [entity, transform, collider] : scene.View<TransformComponent, ColliderComponent>())
    {
        if (collider.IsTrigger || (collider.Type != ColliderType::Box && collider.Type != ColliderType::Plane))
        {
            continue;
        }
        const auto* pBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
        if (pBody != nullptr && pBody->Type != BodyType::Static)
        {
            continue;
        }
        StaticShape shape{};
        shape.Shape = entity;
        shape.pCollider = &collider;
        if (collider.Type == ColliderType::Box)
        {
            if (ComputeBoxOBB(transform, collider, shape.Box) == false)
            {
                continue;
            }
        }
        else
        {
            const float length = collider.PlaneNormal.Length();
            if (length <= 1.0e-6f)
            {
                continue;
            }
            shape.PlaneNormal = collider.PlaneNormal / length;
            shape.PlanePoint = transform.Position + collider.Offset + shape.PlaneNormal * collider.PlaneOffset;
        }
        shapes.push_back(shape);
    }
}

void AddStaticContacts(const PhysicsWorld& world, const std::vector<StaticShape>& shapes,
    std::size_t bodyIndex, const SolverBody& body, float dt, std::vector<StaticContactRow>& contacts)
{
    Capsule capsule{};
    if (body.InverseMass <= 0.0f || body.pCollider == nullptr || body.pCollider->IsTrigger
        || body.pCollider->Type != ColliderType::Capsule
        || ComputeCapsule(*body.pTransform, *body.pCollider, capsule) == false)
    {
        return;
    }
    for (const auto& shape : shapes)
    {
        if (world.IsCollisionPairIgnored(body.Body, shape.Shape))
        {
            continue;
        }
        for (const auto& endpoint : { capsule.SegmentA, capsule.SegmentB })
        {
            math::Vec3 normal{};
            float gap = 0.0f;
            if (FindGap(shape, endpoint, capsule.Radius, normal, gap) == false)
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
            row.StaticFriction = std::sqrt(std::max(0.0f, body.pCollider->StaticFriction)
                * std::max(0.0f, shape.pCollider->StaticFriction));
            row.DynamicFriction = std::sqrt(std::max(0.0f, body.pCollider->DynamicFriction)
                * std::max(0.0f, shape.pCollider->DynamicFriction));
            contacts.push_back(row);
        }
    }
}

void SolveLimit(SolverBody& parent, SolverBody& child, AngularRow& row)
{
    const float speed = math::Vec3::Dot(row.Axis, child.pBody->AngularVelocity - parent.pBody->AngularVelocity);
    const float impulse = std::max(row.Impulse + (speed - row.MaximumSpeed) / row.EffectiveMass, 0.0f);
    const float delta = impulse - row.Impulse;
    row.Impulse = impulse;
    if (parent.InverseMass > 0.0f)
    {
        parent.pBody->AngularVelocity += row.ResponseA * delta;
    }
    if (child.InverseMass > 0.0f)
    {
        child.pBody->AngularVelocity -= row.ResponseB * delta;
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

} // namespace

void SolveJointVelocities(Scene& scene, const PhysicsWorld& world,
    const std::vector<JointVelocityConstraint>& joints, std::vector<ContactManifold>& manifolds,
    const ContactSolverSettings& settings, float dt)
{
    if (joints.empty() || dt <= 0.0f)
    {
        return;
    }
    std::vector<SolverBody> bodies;
    bodies.reserve(joints.size() + 1);
    std::vector<JointRow> rows;
    rows.reserve(joints.size());
    for (const auto& joint : joints)
    {
        JointRow row{};
        if (BuildJoint(scene, joint, dt, bodies, row))
        {
            rows.push_back(row);
        }
    }
    if (rows.empty())
    {
        return;
    }

    std::vector<StaticShape> shapes;
    CollectStaticShapes(scene, shapes);
    std::vector<StaticContactRow> contacts;
    for (std::size_t index = 0; index < bodies.size(); ++index)
    {
        AddStaticContacts(world, shapes, index, bodies[index], dt, contacts);
    }

    // 検出済みの接触のうち、関節側の剛体が関わるものだけを一緒に反復する。
    // 累積インパルスはManifoldが保持するため、通常の接触解決の続きになる。
    std::vector<ContactManifold*> related;
    for (auto& manifold : manifolds)
    {
        const bool isRelated = std::any_of(bodies.begin(), bodies.end(), [&](const SolverBody& body)
            { return body.Body == manifold.A || body.Body == manifold.B; });
        if (manifold.IsTrigger == false && isRelated)
        {
            related.push_back(&manifold);
        }
    }

    // 前の反復からの速度変化が十分小さければ終える。検出済みの接触による変化も次の反復で判定に入る。
    std::vector<math::Vec3> previous(bodies.size() * 2);
    bool isFirst = true;
    const auto solveJoints = [&]()
    {
        bool isConverged = isFirst == false;
        for (std::size_t index = 0; index < bodies.size(); ++index)
        {
            const auto& body = *bodies[index].pBody;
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
    SolveContactVelocities(scene, related, settings, VelocityIterations, solveJoints);
}

} // namespace ph
} // namespace Raven
