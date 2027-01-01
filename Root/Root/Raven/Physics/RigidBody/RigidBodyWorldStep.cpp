#include "Raven/Physics/RigidBody/RigidBodyWorld.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "Raven/Physics/Collision/Geometry/ShapeContact.h"
#include "Raven/Physics/Collision/Geometry/TriangleMeshQuery.h"
#include "Raven/Physics/RigidBody/ContactPersistence.h"

// 1Stepの計算です。順序はSceneのPhysicsWorld::Step()と同じにします。

namespace Raven::ph
{
namespace
{

constexpr std::uint32_t InvalidSlot = std::numeric_limits<std::uint32_t>::max();

// 接触関数は、形状の種類について片方の順序だけを用意しています。小さい側を第1形状にします。
int GetContactOrder(ColliderType type)
{
    switch (type)
    {
    case ColliderType::Sphere:
        return 0;
    case ColliderType::Capsule:
        return 1;
    case ColliderType::Box:
        return 2;
    default:
        return 3;
    }
}

bool TryMakeBox(const ShapePose& pose, const RigidBodyShape& shape, OBB& outBox)
{
    return TryBuildOBB(pose, shape.Offset, shape.HalfExtents, outBox);
}

bool TryMakeCapsule(const ShapePose& pose, const RigidBodyShape& shape, Capsule& outCapsule)
{
    return TryBuildCapsule(pose, shape.Offset, shape.Radius, shape.HalfLength, outCapsule);
}

SphereGeometry MakeSphere(const ShapePose& pose, const RigidBodyShape& shape)
{
    return SphereGeometry{ pose.Position + shape.Offset, shape.Radius };
}

} // namespace

RigidBodyStepResult RigidBodyWorld::Step(float dt)
{
    if (m_IsStepping == true)
    {
        return RigidBodyStepResult::Reentrant;
    }
    if (std::isfinite(dt) == false || dt <= 0.0f)
    {
        return RigidBodyStepResult::InvalidTimeStep;
    }

    // 失敗と例外のどちらでも、呼ぶ前の状態へ戻せるように控えます。
    std::vector<BodyBackup>& backup = m_Scratch.Backup;
    backup.clear();
    backup.reserve(m_Bodies.size());
    for (const Body& body : m_Bodies)
    {
        backup.push_back({ body.Pose.Position, body.Pose.Rotation, body.State });
    }

    struct StepScope
    {
        RigidBodyWorld& m_World;
        bool m_IsCompleted = false;

        ~StepScope()
        {
            if (m_IsCompleted == false)
            {
                m_World.RestoreBackup();
            }
            m_World.m_IsStepping = false;
        }
    };
    m_IsStepping = true;
    StepScope scope{ *this };

    for (Body& body : m_Bodies)
    {
        if (body.IsAlive == true)
        {
            ApplyRigidBodyForces(MakeView(body), *m_pGravity, dt);
            ApplyRigidBodyDamping(body.State, dt);
        }
    }

    DetectContacts();
    WakeTouchedBodies();
    SolveContacts(dt);
    SolveJoints(dt);

    for (Body& body : m_Bodies)
    {
        if (body.IsAlive == true)
        {
            IntegrateRigidBodyPose(MakeView(body), dt);
        }
    }
    for (std::uint32_t iteration = 0; iteration < m_Settings.JointPositionIterations && m_JointCount > 0u; ++iteration)
    {
        for (const Joint& joint : m_Joints)
        {
            if (joint.IsAlive == true)
            {
                CorrectJointAnchors(MakeView(m_Bodies[joint.Parent]), MakeView(m_Bodies[joint.Child]), joint.Frame);
            }
        }
    }
    for (Body& body : m_Bodies)
    {
        if (body.IsAlive == true)
        {
            ClearRigidBodyForces(body.State);
        }
    }

    m_Scratch.SleepIslands.UpdateSleep(dt);

    if (ComputeFinalBounds() == false)
    {
        return RigidBodyStepResult::NonFiniteState;
    }

    // ここから先は失敗しません。木の更新は、取り除いたNodeをそのまま再利用します。
    UpdateProxies();
    m_Contacts.swap(m_Scratch.Contacts);
    ++m_StepCount;
    m_SimulatedTime += static_cast<double>(dt);
    scope.m_IsCompleted = true;
    return RigidBodyStepResult::Completed;
}

void RigidBodyWorld::RestoreBackup()
{
    for (std::size_t slot = 0; slot < m_Bodies.size(); ++slot)
    {
        const BodyBackup& backup = m_Scratch.Backup[slot];
        m_Bodies[slot].Pose.Position = backup.Position;
        m_Bodies[slot].Pose.Rotation = backup.Rotation;
        m_Bodies[slot].State = backup.State;
    }
}

// ============================================================================
// 接触の検出
// ============================================================================

void RigidBodyWorld::DetectContacts()
{
    m_Scratch.Contacts.clear();
    m_Scratch.EmittedPairs.clear();
    m_BroadPhase.GeneratePairs(
        false,
        m_Scratch.EmittedPairs,
        [this](ProxyId a, ProxyId b)
        {
            return IsPairExcluded(static_cast<std::uint32_t>(m_BroadPhase.GetUserValue(a)),
                static_cast<std::uint32_t>(m_BroadPhase.GetUserValue(b))) == false;
        },
        [this](ProxyId a, ProxyId b, bool)
        {
            const std::uint32_t slotA = static_cast<std::uint32_t>(m_BroadPhase.GetUserValue(a));
            const std::uint32_t slotB = static_cast<std::uint32_t>(m_BroadPhase.GetUserValue(b));
            std::uint32_t first = std::min(slotA, slotB);
            std::uint32_t second = std::max(slotA, slotB);
            if (GetContactOrder(m_Bodies[first].Shape.Type) > GetContactOrder(m_Bodies[second].Shape.Type))
            {
                std::swap(first, second);
            }
            ContactGeometry geometry{};
            if (GenerateFiniteContact(m_Bodies[first], m_Bodies[second], geometry) == true)
            {
                AddContact(first, second, geometry);
            }
        });

    if (m_Planes.empty() == false)
    {
        // Planeは無限に広がるため、動く剛体すべてと直接調べます。
        for (std::uint32_t slot = 0; slot < m_Bodies.size(); ++slot)
        {
            const Body& body = m_Bodies[slot];
            if (body.IsAlive == false || body.State.Type == BodyType::Static)
            {
                continue;
            }
            for (const std::uint32_t planeSlot : m_Planes)
            {
                ContactGeometry geometry{};
                if (IsPairExcluded(slot, planeSlot) == false
                    && GenerateFiniteContact(body, m_Bodies[planeSlot], geometry) == true)
                {
                    AddContact(slot, planeSlot, geometry);
                }
            }
        }
    }

    // 前のStepの接触から、累積した力積を引き継ぎます。IDは世代を含むため、番号を再利用した剛体とは混同しません。
    RestoreContactImpulses(m_Scratch.Contacts, m_Contacts, [this](RigidBodyId id)
        {
            return MakeView(m_Bodies[id.Index]);
        });
}

void RigidBodyWorld::AddContact(std::uint32_t slotA, std::uint32_t slotB, const ContactGeometry& geometry)
{
    const Body& bodyA = m_Bodies[slotA];
    const Body& bodyB = m_Bodies[slotB];
    RigidBodyContact contact{};
    contact.A = MakeBodyId(slotA);
    contact.B = MakeBodyId(slotB);
    contact.SetGeometry(geometry);
    contact.Restitution = std::min(bodyA.Material.Restitution, bodyB.Material.Restitution);
    contact.StaticFriction = std::sqrt(bodyA.Material.StaticFriction * bodyB.Material.StaticFriction);
    contact.DynamicFriction = std::sqrt(bodyA.Material.DynamicFriction * bodyB.Material.DynamicFriction);
    contact.IsTrigger = bodyA.IsTrigger || bodyB.IsTrigger;
    m_Scratch.Contacts.push_back(contact);
}

// bodyAは、GetContactOrder()がbodyB以下であることが前提です。
bool RigidBodyWorld::GenerateFiniteContact(const Body& bodyA, const Body& bodyB, ContactGeometry& outContact)
{
    const ColliderType typeB = bodyB.Shape.Type;
    PlaneGeometry plane{};
    OBB boxB{};
    Capsule capsuleB{};
    if ((typeB == ColliderType::Plane && TryBuildBodyPlane(bodyB, plane) == false)
        || (typeB == ColliderType::Box && TryMakeBox(bodyB.Pose, bodyB.Shape, boxB) == false)
        || (typeB == ColliderType::Capsule && TryMakeCapsule(bodyB.Pose, bodyB.Shape, capsuleB) == false))
    {
        return false;
    }

    if (bodyA.Shape.Type == ColliderType::Sphere)
    {
        const SphereGeometry sphere = MakeSphere(bodyA.Pose, bodyA.Shape);
        switch (typeB)
        {
        case ColliderType::Sphere:
            return GenerateSphereSphereContact(sphere, MakeSphere(bodyB.Pose, bodyB.Shape), outContact);
        case ColliderType::Capsule:
            return GenerateSphereCapsuleContact(sphere, capsuleB, outContact);
        case ColliderType::Box:
            return GenerateSphereBoxContact(sphere, boxB, outContact);
        case ColliderType::Plane:
            return GenerateSpherePlaneContact(sphere, plane, outContact);
        default:
            return false;
        }
    }

    if (bodyA.Shape.Type == ColliderType::Capsule)
    {
        Capsule capsule{};
        if (TryMakeCapsule(bodyA.Pose, bodyA.Shape, capsule) == false)
        {
            return false;
        }
        switch (typeB)
        {
        case ColliderType::Capsule:
            return GenerateCapsuleCapsuleContact(capsule, capsuleB, outContact);
        case ColliderType::Box:
            return GenerateCapsuleBoxContact(capsule, boxB, outContact);
        case ColliderType::Plane:
            return GenerateCapsulePlaneContact(capsule, plane, outContact);
        case ColliderType::StaticMesh:
        {
            const TriangleMeshInstance instance{ bodyB.pMesh->GetView(), bodyB.Pose, bodyB.Shape.Offset };
            const TriangleBVH& bvh = bodyB.pMesh->GetBVH();
            if (QueryTriangleBVHByWorldAABB(ComputeBounds(capsule), bodyB.Pose, bodyB.Shape.Offset, bvh,
                    m_Scratch.TriangleCandidates) == false)
            {
                return GenerateCapsuleTriangleMeshContact(capsule, instance, outContact);
            }
            return GenerateCapsuleTriangleMeshContact(capsule, instance, bvh, m_Scratch.TriangleCandidates, outContact);
        }
        default:
            return false;
        }
    }

    OBB box{};
    if (bodyA.Shape.Type != ColliderType::Box || TryMakeBox(bodyA.Pose, bodyA.Shape, box) == false)
    {
        return false;
    }
    if (typeB == ColliderType::Box)
    {
        return GenerateBoxBoxContact(box, boxB, outContact);
    }
    return typeB == ColliderType::Plane && GenerateBoxPlaneContact(box, plane, outContact);
}

// 接触と関節でつながる剛体を組にし、起きている剛体に触れられた組や、支えが変わった組を起こします。
void RigidBodyWorld::WakeTouchedBodies()
{
    RigidBodySleepIslands& islands = m_Scratch.SleepIslands;
    islands.Reset(m_Bodies.size());
    for (std::uint32_t slot = 0; slot < m_Bodies.size(); ++slot)
    {
        if (m_Bodies[slot].IsAlive == true)
        {
            islands.SetBody(slot, m_Bodies[slot].State);
        }
    }
    for (const Joint& joint : m_Joints)
    {
        if (joint.IsAlive == true)
        {
            islands.Connect(joint.Parent, joint.Child);
        }
    }
    // 破棄した剛体の接触はDestroyBody()が取り除くため、前のStepの接触も登録中の剛体だけを指します。
    const auto getIndex = [](const RigidBodyContact& contact, bool isA)
    {
        return isA ? contact.A.Index : contact.B.Index;
    };
    ConnectContacts(islands, m_Scratch.Contacts, m_Contacts, getIndex);
    islands.WakeDisturbedIslands();
    MarkSleepingContacts(islands, m_Scratch.Contacts, getIndex);
}

// ============================================================================
// 拘束
// ============================================================================

void RigidBodyWorld::SolveContacts(float dt)
{
    std::vector<ContactConstraint>& constraints = m_Scratch.Constraints;
    constraints.clear();
    constraints.reserve(m_Scratch.Contacts.size());
    for (RigidBodyContact& contact : m_Scratch.Contacts)
    {
        constraints.push_back({ &contact, MakeView(m_Bodies[contact.A.Index]), MakeView(m_Bodies[contact.B.Index]) });
    }
    SolveContactConstraints(constraints, dt, m_Settings.ContactSolver);
}

std::uint32_t RigidBodyWorld::AddJointBody(std::uint32_t slot)
{
    std::uint32_t& index = m_Scratch.SlotToJointBody[slot];
    if (index == InvalidSlot)
    {
        index = static_cast<std::uint32_t>(m_Scratch.JointBodies.size());
        Body& body = m_Bodies[slot];
        m_Scratch.JointBodies.push_back({ MakeView(body), body.Material.StaticFriction,
            body.Material.DynamicFriction, body.IsTrigger });
        m_Scratch.JointBodySlots.push_back(slot);
    }
    return index;
}

void RigidBodyWorld::SolveJoints(float dt)
{
    if (m_JointCount == 0u)
    {
        return;
    }

    StepScratch& scratch = m_Scratch;
    scratch.JointBodies.clear();
    scratch.JointBodySlots.clear();
    scratch.SlotToJointBody.assign(m_Bodies.size(), InvalidSlot);
    scratch.JointConstraints.clear();
    for (const Joint& joint : m_Joints)
    {
        if (joint.IsAlive == true)
        {
            const std::uint32_t parent = AddJointBody(joint.Parent);
            const std::uint32_t child = AddJointBody(joint.Child);
            scratch.JointConstraints.push_back({ parent, child, &joint.Frame });
        }
    }

    scratch.Supports.clear();
    scratch.SupportSlots.clear();
    for (std::uint32_t slot = 0; slot < m_Bodies.size(); ++slot)
    {
        const Body& body = m_Bodies[slot];
        if (body.IsAlive == false || body.IsTrigger == true || body.State.Type != BodyType::Static)
        {
            continue;
        }
        StaticSupport support{};
        support.IsPlane = body.Shape.Type == ColliderType::Plane;
        support.StaticFriction = body.Material.StaticFriction;
        support.DynamicFriction = body.Material.DynamicFriction;
        const bool isBuilt = support.IsPlane == true ? TryBuildBodyPlane(body, support.Plane)
            : body.Shape.Type == ColliderType::Box && TryMakeBox(body.Pose, body.Shape, support.Box);
        if (isBuilt == true)
        {
            scratch.Supports.push_back(support);
            scratch.SupportSlots.push_back(slot);
        }
    }

    // SolveContacts()のConstraintsと同じ接触から、関節の剛体が関わるものだけを渡します。
    scratch.JointContacts.clear();
    for (std::size_t index = 0; index < scratch.Contacts.size(); ++index)
    {
        const RigidBodyContact& contact = scratch.Contacts[index];
        if (contact.IsTrigger == false && (scratch.SlotToJointBody[contact.A.Index] != InvalidSlot
            || scratch.SlotToJointBody[contact.B.Index] != InvalidSlot))
        {
            scratch.JointContacts.push_back(scratch.Constraints[index]);
        }
    }

    JointContactInput input{};
    input.Supports = scratch.Supports;
    input.IsIgnored = [this](std::size_t body, std::size_t support)
    {
        return IsPairExcluded(m_Scratch.JointBodySlots[body], m_Scratch.SupportSlots[support]);
    };
    input.Contacts = scratch.JointContacts;
    SolveJointConstraintVelocities(scratch.JointBodies, scratch.JointConstraints, input, dt);
}

// ============================================================================
// 結果の確定
// ============================================================================

bool RigidBodyWorld::ComputeFinalBounds()
{
    m_Scratch.Bounds.assign(m_Bodies.size(), AABB{});
    for (std::size_t slot = 0; slot < m_Bodies.size(); ++slot)
    {
        const Body& body = m_Bodies[slot];
        if (body.IsAlive == false || body.State.Type == BodyType::Static)
        {
            continue;
        }
        if (IsFiniteCenterOfMassVector(body.Pose.Position) == false
            || IsFiniteCenterOfMassVector(body.Pose.Rotation) == false
            || IsValidRigidBodyState(body.State) == false
            || TryComputeBounds(body, m_Scratch.Bounds[slot]) == false)
        {
            return false;
        }
    }
    return true;
}

void RigidBodyWorld::UpdateProxies()
{
    for (std::size_t slot = 0; slot < m_Bodies.size(); ++slot)
    {
        Body& body = m_Bodies[slot];
        if (body.IsAlive == true && body.State.Type != BodyType::Static)
        {
            const math::Vec3 center = m_Scratch.Bounds[slot].GetCenter();
            m_BroadPhase.UpdateProxy(body.Proxy, m_Scratch.Bounds[slot], center - body.BoundsCenter);
            body.BoundsCenter = center;
        }
    }
}

} // namespace Raven::ph
