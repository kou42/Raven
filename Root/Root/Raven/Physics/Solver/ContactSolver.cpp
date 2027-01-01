#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Physics/Solver/ContactSolver.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"

namespace Raven
{
namespace ph
{
namespace
{
// EntityのComponentを指すViewを求めます。接触を解けない相手ならfalseを返します。
bool TryMakeView(Scene& scene, Entity entity, RigidBodyView& outView)
{
    if (scene.IsEntityAlive(entity) == false)
    {
        return false;
    }
    auto* pTransform = scene.TryGetComponent<TransformComponent>(entity.GetIndex());
    auto* pBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
    if (pTransform == nullptr || (pBody != nullptr && pBody->IsCenterOfMassBlocked()))
    {
        return false;
    }
    outView = MakeRigidBodyView(*pTransform, pBody, scene.TryGetComponent<ColliderComponent>(entity.GetIndex()));
    return true;
}
} // namespace

void AddContactConstraint(Scene& scene, ContactManifold& manifold, std::vector<ContactConstraint>& constraints)
{
    if (manifold.IsTrigger || manifold.PointCount == 0)
    {
        return;
    }
    ContactConstraint constraint{};
    constraint.pData = &manifold;
    if (TryMakeView(scene, manifold.A, constraint.A) && TryMakeView(scene, manifold.B, constraint.B))
    {
        constraints.push_back(constraint);
    }
}

void SolveContactManifolds(
    Scene& scene,
    std::vector<ContactManifold>& manifolds,
    float dt,
    const ContactSolverSettings& settings)
{
    if (dt <= 0.0f)
    {
        return;
    }

    std::vector<ContactConstraint> constraints;
    constraints.reserve(manifolds.size());
    for (ContactManifold& manifold : manifolds)
    {
        AddContactConstraint(scene, manifold, constraints);
    }
    SolveContactConstraints(constraints, dt, settings);
}

void SolveContactManifold(Scene& scene, ContactManifold& manifold, float dt)
{
    std::vector<ContactManifold> one{ manifold };
    SolveContactManifolds(scene, one, dt);
    manifold = one.front();
}

} // namespace ph
} // namespace Raven
