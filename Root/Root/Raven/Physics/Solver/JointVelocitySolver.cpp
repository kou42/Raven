#include "Raven/Physics/Solver/JointVelocitySolver.h"

#include <algorithm>
#include <optional>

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

// 剛体の番号を返す。entitiesとbodiesは同じ番号で対応する。
std::optional<std::size_t> FindOrAddBody(Scene& scene, Entity entity,
    std::vector<JointBody>& bodies, std::vector<Entity>& entities)
{
    for (std::size_t index = 0; index < entities.size(); ++index)
    {
        if (entities[index] == entity)
        {
            return index;
        }
    }
    if (scene.IsEntityAlive(entity) == false)
    {
        return std::nullopt;
    }
    auto* pBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
    auto* pTransform = scene.TryGetComponent<TransformComponent>(entity.GetIndex());
    const auto* pCollider = scene.TryGetComponent<ColliderComponent>(entity.GetIndex());
    if (pBody == nullptr || pTransform == nullptr || pBody->IsCenterOfMassBlocked())
    {
        return std::nullopt;
    }
    JointBody body{};
    body.View = MakeRigidBodyView(*pTransform, pBody, pCollider);
    if (pCollider != nullptr)
    {
        body.StaticFriction = pCollider->StaticFriction;
        body.DynamicFriction = pCollider->DynamicFriction;
        body.IsTrigger = pCollider->IsTrigger;
    }
    bodies.push_back(body);
    entities.push_back(entity);
    return bodies.size() - 1;
}

void CollectStaticShapes(Scene& scene, std::vector<StaticSupport>& shapes, std::vector<Entity>& entities)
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
        StaticSupport shape{};
        shape.StaticFriction = collider.StaticFriction;
        shape.DynamicFriction = collider.DynamicFriction;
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
            shape.IsPlane = true;
            shape.Plane.Normal = collider.PlaneNormal / length;
            shape.Plane.Point = transform.Position + collider.Offset + shape.Plane.Normal * collider.PlaneOffset;
        }
        shapes.push_back(shape);
        entities.push_back(entity);
    }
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
    std::vector<JointBody> bodies;
    bodies.reserve(joints.size() + 1);
    std::vector<Entity> bodyEntities;
    bodyEntities.reserve(joints.size() + 1);
    std::vector<JointConstraint> constraints;
    constraints.reserve(joints.size());
    for (const auto& joint : joints)
    {
        // 片方だけが有効な場合も、その剛体は静的な形状との接触の対象に残す。
        const auto parent = FindOrAddBody(scene, joint.Parent, bodies, bodyEntities);
        const auto child = FindOrAddBody(scene, joint.Child, bodies, bodyEntities);
        if (parent.has_value() && child.has_value())
        {
            constraints.push_back({ *parent, *child, &joint });
        }
    }
    if (constraints.empty())
    {
        return;
    }

    std::vector<StaticSupport> supports;
    std::vector<Entity> supportEntities;
    CollectStaticShapes(scene, supports, supportEntities);

    // 検出済みの接触のうち、関節側の剛体が関わるものだけを一緒に反復する。
    // 累積インパルスはManifoldが保持するため、通常の接触解決の続きになる。
    std::vector<ContactConstraint> related;
    for (auto& manifold : manifolds)
    {
        const bool isRelated = std::any_of(bodyEntities.begin(), bodyEntities.end(), [&](Entity entity)
            { return entity == manifold.A || entity == manifold.B; });
        if (isRelated)
        {
            AddContactConstraint(scene, manifold, related);
        }
    }

    JointContactInput input{};
    input.Supports = supports;
    input.IsIgnored = [&](std::size_t body, std::size_t support)
    {
        return world.IsCollisionPairIgnored(bodyEntities[body], supportEntities[support]);
    };
    input.Contacts = related;
    SolveJointConstraintVelocities(bodies, constraints, input, settings, dt);
}

} // namespace ph
} // namespace Raven
