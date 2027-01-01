#include "Raven/Physics/RigidBody/RigidBodyWorld.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <utility>

namespace Raven::ph
{
namespace
{

std::uint64_t IssueWorldId()
{
    static std::atomic<std::uint64_t> s_NextWorldId{ 1 };
    return s_NextWorldId.fetch_add(1, std::memory_order_relaxed);
}

bool IsNonNegativeFinite(float value)
{
    return std::isfinite(value) && value >= 0.0f;
}

bool IsValidMaterial(const RigidBodyMaterial& material)
{
    return IsNonNegativeFinite(material.Restitution) && IsNonNegativeFinite(material.StaticFriction)
        && IsNonNegativeFinite(material.DynamicFriction);
}

RigidBodyState MakeState(const RigidBodyDescription& description)
{
    RigidBodyState state{};
    state.SetBodyType(description.Type);
    state.SetMass(description.Mass);
    if (description.Type == BodyType::Kinematic)
    {
        // Kinematicは力で動かないため、質量を持たせません。
        state.Mass = 0.0f;
        state.InverseMass = 0.0f;
    }
    state.LinearVelocity = description.LinearVelocity;
    state.AngularVelocity = description.AngularVelocity;
    state.LinearDamping = description.LinearDamping;
    state.AngularDamping = description.AngularDamping;
    state.UseGravity = description.UseGravity;
    state.AllowSleep = description.AllowSleep;
    state.SleepThreshold = description.SleepThreshold;
    state.AngularSleepThreshold = description.AngularSleepThreshold;
    state.SleepTimeThreshold = description.SleepTimeThreshold;
    EnsurePhysicsOrientation(description.Pose.Rotation, state);
    return state;
}

// reserve()だけを繰り返すと1件ごとに再確保する実装があるため、2倍ずつ広げます。
void ReserveAtLeast(std::vector<std::uint32_t>& values, std::size_t count)
{
    if (values.capacity() < count)
    {
        values.reserve(std::max(count, values.capacity() * 2u));
    }
}

bool IsZero(const math::Vec3& value)
{
    return value.x == 0.0f && value.y == 0.0f && value.z == 0.0f;
}

} // namespace

RigidBodyWorld::RigidBodyWorld()
    : m_WorldId(IssueWorldId())
    , m_pGravity(std::make_shared<UniformGravityField>())
{
}

RigidBodyWorld::~RigidBodyWorld() = default;

// ============================================================================
// 剛体の作成と破棄
// ============================================================================

bool RigidBodyWorld::IsValidDescription(const RigidBodyDescription& description)
{
    if (IsFiniteCenterOfMassVector(description.Pose.Position) == false
        || IsFiniteCenterOfMassVector(description.Pose.Rotation) == false
        || IsValidMaterial(description.Material) == false)
    {
        return false;
    }

    const RigidBodyState state = MakeState(description);
    if (IsValidRigidBodyState(state) == false)
    {
        return false;
    }
    if (description.Type == BodyType::Static
        && (IsZero(description.LinearVelocity) == false || IsZero(description.AngularVelocity) == false))
    {
        return false;
    }

    Body body{};
    body.Pose = description.Pose;
    body.Shape = description.Shape;
    body.pMesh = description.pMesh;
    body.PlaneNormal = description.PlaneNormal;
    body.PlaneOffset = description.PlaneOffset;
    if (description.Shape.Type == ColliderType::Plane)
    {
        PlaneGeometry plane{};
        return description.Type == BodyType::Static && TryBuildBodyPlane(body, plane) == true
            && IsValidShape(plane);
    }
    if (description.Shape.Type == ColliderType::StaticMesh)
    {
        const math::Vec3& scale = description.Pose.Scale;
        if (description.Type != BodyType::Static || description.pMesh == nullptr
            || IsFiniteCenterOfMassVector(description.Shape.Offset) == false
            || IsFiniteCenterOfMassVector(scale) == false
            || scale.x == 0.0f || scale.y == 0.0f || scale.z == 0.0f)
        {
            return false;
        }
    }
    else if (IsValidRigidBodyShape(description.Shape) == false
        || (description.Type == BodyType::Dynamic && HasValidInertia(state, description.Shape) == false))
    {
        return false;
    }

    // 各値が有限でも、足し合わせた境界が有限値を超える場合があります。
    AABB bounds{};
    return TryComputeBounds(body, bounds);
}

RigidBodyId RigidBodyWorld::CreateBody(const RigidBodyDescription& description)
{
    if (m_IsStepping == true || IsValidDescription(description) == false)
    {
        return {};
    }

    const bool isNewSlot = m_FreeBodies.empty();
    if (isNewSlot == true && m_Bodies.size() >= RigidBodyId::InvalidIndex)
    {
        return {};
    }
    const std::uint32_t slot = isNewSlot ? static_cast<std::uint32_t>(m_Bodies.size()) : m_FreeBodies.back();

    Body body{};
    body.IsAlive = true;
    body.IsTrigger = description.IsTrigger;
    body.CenterMode = description.CenterMode;
    body.Filter = description.Filter;
    body.Pose = description.Pose;
    body.State = MakeState(description);
    body.Shape = description.Shape;
    body.PlaneNormal = description.PlaneNormal;
    body.PlaneOffset = description.PlaneOffset;
    body.pMesh = description.Shape.Type == ColliderType::StaticMesh ? description.pMesh : nullptr;
    body.Material = description.Material;
    body.UserValue = description.UserValue;
    body.Generation = isNewSlot ? 1u : m_Bodies[slot].Generation;

    // 破棄で失敗しないように、空き番号の領域をここで確保します。確保に失敗しても登録は変わりません。
    ReserveAtLeast(m_FreeBodies, m_Bodies.size() + 1u);
    if (isNewSlot == true)
    {
        // この後で例外が起きた場合、新しい番号は登録されていない空きとして残ります。
        m_Bodies.emplace_back();
        m_FreeBodies.push_back(slot);
    }
    if (body.Shape.Type == ColliderType::Plane)
    {
        m_Planes.insert(std::lower_bound(m_Planes.begin(), m_Planes.end(), slot), slot);
    }
    else
    {
        AABB bounds{};
        TryComputeBounds(body, bounds);
        body.BoundsCenter = bounds.GetCenter();

        ProxyDescription proxy{};
        proxy.Bounds = bounds;
        proxy.UserValue = slot;
        proxy.Motion = body.State.Type == BodyType::Static ? ProxyMotion::Static : ProxyMotion::Dynamic;
        proxy.Filter = body.Filter;
        proxy.IsTrigger = body.IsTrigger;
        body.Proxy = m_BroadPhase.CreateProxy(proxy);
        if (body.Proxy.IsValid() == false)
        {
            return {};
        }
    }

    m_FreeBodies.pop_back();
    m_Bodies[slot] = std::move(body);
    ++m_BodyCount;
    return MakeBodyId(slot);
}

bool RigidBodyWorld::DestroyBody(RigidBodyId id)
{
    if (FindEditableBody(id) == nullptr)
    {
        return false;
    }

    const std::uint32_t slot = id.Index;
    WakeConnectedBodies(slot);
    EraseContacts(slot);
    for (std::uint32_t index = 0; index < m_Joints.size(); ++index)
    {
        const Joint& joint = m_Joints[index];
        if (joint.IsAlive == true && (joint.Parent == slot || joint.Child == slot))
        {
            ReleaseJoint(index);
        }
    }

    const std::uint64_t value = GetBodyValue(slot);
    std::erase_if(m_IgnorePairs, [value](const ProxyPairKey& key) { return key.A == value || key.B == value; });
    ReleaseBody(slot);
    return true;
}

bool RigidBodyWorld::Clear()
{
    if (m_IsStepping == true)
    {
        return false;
    }
    // ReleaseJoint()が残りの関節を調べずに済むように、除外設定を先に消します。
    m_JointIgnorePairs.clear();
    for (std::uint32_t index = 0; index < m_Joints.size(); ++index)
    {
        if (m_Joints[index].IsAlive == true)
        {
            ReleaseJoint(index);
        }
    }
    for (std::uint32_t slot = 0; slot < m_Bodies.size(); ++slot)
    {
        if (m_Bodies[slot].IsAlive == true)
        {
            ReleaseBody(slot);
        }
    }
    m_IgnorePairs.clear();
    m_Contacts.clear();
    m_StepCount = 0;
    m_SimulatedTime = 0.0;
    return true;
}

void RigidBodyWorld::ReleaseBody(std::uint32_t slot)
{
    Body& body = m_Bodies[slot];
    if (body.Proxy.IsValid() == true)
    {
        m_BroadPhase.DestroyProxy(body.Proxy);
    }
    else
    {
        std::erase(m_Planes, slot);
    }

    const std::uint32_t generation = body.Generation + 1u;
    body = Body{};
    body.Generation = generation;
    --m_BodyCount;
    // 世代が一周した番号を再利用すると古いIDと区別できないため、以後は使いません。
    if (generation != 0u)
    {
        m_FreeBodies.push_back(slot);
    }
}

bool RigidBodyWorld::IsAlive(RigidBodyId id) const
{
    return FindBody(id) != nullptr;
}

// ============================================================================
// 設定
// ============================================================================

bool RigidBodyWorld::SetGravity(const math::Vec3& acceleration)
{
    if (m_IsStepping == true || IsFiniteCenterOfMassVector(acceleration) == false)
    {
        return false;
    }
    m_pGravity = std::make_shared<UniformGravityField>(acceleration);
    WakeAllBodies();
    return true;
}

bool RigidBodyWorld::SetGravityField(std::shared_ptr<const GravityField> pField)
{
    if (m_IsStepping == true || pField == nullptr)
    {
        return false;
    }
    m_pGravity = std::move(pField);
    WakeAllBodies();
    return true;
}

bool RigidBodyWorld::SetSettings(const RigidBodyWorldSettings& settings)
{
    const ContactSolverSettings& solver = settings.ContactSolver;
    if (m_IsStepping == true
        || IsNonNegativeFinite(solver.PenetrationSlop) == false
        || IsNonNegativeFinite(solver.PositionCorrectionPercent) == false
        || IsNonNegativeFinite(solver.RestitutionVelocityThreshold) == false)
    {
        return false;
    }
    m_Settings = settings;
    return true;
}

// ============================================================================
// 力と状態の変更
// ============================================================================

bool RigidBodyWorld::CommitState(Body& body, const RigidBodyState& state)
{
    // 有限な入力でも、加えた結果が有限値を超える場合があります。
    if (IsValidRigidBodyState(state) == false)
    {
        return false;
    }
    body.State = state;
    WakeRigidBody(body.State);
    return true;
}

bool RigidBodyWorld::AddForce(RigidBodyId id, const math::Vec3& force)
{
    Body* pBody = FindEditableDynamic(id);
    if (pBody == nullptr)
    {
        return false;
    }
    RigidBodyState state = pBody->State;
    state.Force += force;
    return CommitState(*pBody, state);
}

bool RigidBodyWorld::AddTorque(RigidBodyId id, const math::Vec3& torque)
{
    Body* pBody = FindEditableDynamic(id);
    if (pBody == nullptr)
    {
        return false;
    }
    RigidBodyState state = pBody->State;
    state.Torque += torque;
    return CommitState(*pBody, state);
}

bool RigidBodyWorld::AddImpulse(RigidBodyId id, const math::Vec3& impulse)
{
    Body* pBody = FindEditableDynamic(id);
    if (pBody == nullptr)
    {
        return false;
    }
    RigidBodyState state = pBody->State;
    state.LinearVelocity += impulse * state.InverseMass;
    return CommitState(*pBody, state);
}

bool RigidBodyWorld::AddImpulseAtPoint(RigidBodyId id, const math::Vec3& impulse, const math::Vec3& worldPoint)
{
    Body* pBody = FindEditableDynamic(id);
    if (pBody == nullptr)
    {
        return false;
    }
    RigidBodyState state = pBody->State;
    RigidBodyView view = MakeView(*pBody);
    view.pState = &state;
    ApplyRigidBodyImpulseAtPoint(view, impulse, worldPoint);
    return CommitState(*pBody, state);
}

bool RigidBodyWorld::AddAngularImpulse(RigidBodyId id, const math::Vec3& angularImpulse)
{
    Body* pBody = FindEditableDynamic(id);
    if (pBody == nullptr)
    {
        return false;
    }
    RigidBodyState state = pBody->State;
    RigidBodyView view = MakeView(*pBody);
    view.pState = &state;
    ApplyRigidBodyAngularImpulse(view, angularImpulse);
    return CommitState(*pBody, state);
}

bool RigidBodyWorld::SetVelocity(RigidBodyId id, const math::Vec3& linear, const math::Vec3& angular)
{
    Body* pBody = FindEditableBody(id);
    if (pBody == nullptr || pBody->State.Type == BodyType::Static)
    {
        return false;
    }
    RigidBodyState state = pBody->State;
    state.LinearVelocity = linear;
    state.AngularVelocity = angular;
    return CommitState(*pBody, state);
}

bool RigidBodyWorld::SetPose(RigidBodyId id, const math::Vec3& position, const math::Vec3& rotation)
{
    Body* pBody = FindEditableBody(id);
    if (pBody == nullptr || IsFiniteCenterOfMassVector(position) == false
        || IsFiniteCenterOfMassVector(rotation) == false)
    {
        return false;
    }

    const ShapePose previous = pBody->Pose;
    pBody->Pose.Position = position;
    pBody->Pose.Rotation = rotation;
    if (pBody->Proxy.IsValid() == true)
    {
        AABB bounds{};
        if (TryComputeBounds(*pBody, bounds) == false)
        {
            pBody->Pose = previous;
            return false;
        }
        const math::Vec3 center = bounds.GetCenter();
        m_BroadPhase.UpdateProxy(pBody->Proxy, bounds, center - pBody->BoundsCenter);
        pBody->BoundsCenter = center;
    }
    else
    {
        PlaneGeometry plane{};
        if (TryBuildBodyPlane(*pBody, plane) == false || IsValidShape(plane) == false)
        {
            pBody->Pose = previous;
            return false;
        }
    }

    pBody->State.OrientationInitialized = false;
    EnsurePhysicsOrientation(rotation, pBody->State);
    if (pBody->State.Type == BodyType::Dynamic)
    {
        WakeRigidBody(pBody->State);
    }
    WakeConnectedBodies(id.Index);
    return true;
}

bool RigidBodyWorld::WakeUp(RigidBodyId id)
{
    Body* pBody = FindEditableDynamic(id);
    if (pBody == nullptr)
    {
        return false;
    }
    WakeRigidBody(pBody->State);
    return true;
}

// ============================================================================
// 衝突の除外と関節
// ============================================================================

bool RigidBodyWorld::AddIgnorePair(RigidBodyId a, RigidBodyId b)
{
    if (FindEditableBody(a) == nullptr || FindEditableBody(b) == nullptr || a == b)
    {
        return false;
    }
    m_IgnorePairs.insert(ProxyPairKey::Create(GetBodyValue(a.Index), GetBodyValue(b.Index)));
    return true;
}

bool RigidBodyWorld::RemoveIgnorePair(RigidBodyId a, RigidBodyId b)
{
    if (FindEditableBody(a) == nullptr || FindEditableBody(b) == nullptr)
    {
        return false;
    }
    return m_IgnorePairs.erase(ProxyPairKey::Create(GetBodyValue(a.Index), GetBodyValue(b.Index))) != 0u;
}

bool RigidBodyWorld::IsPairIgnored(RigidBodyId a, RigidBodyId b) const
{
    return FindBody(a) != nullptr && FindBody(b) != nullptr
        && m_IgnorePairs.contains(ProxyPairKey::Create(GetBodyValue(a.Index), GetBodyValue(b.Index)));
}

RigidBodyJointId RigidBodyWorld::CreateJoint(const RigidBodyJointDescription& description)
{
    Body* pParent = FindEditableBody(description.Parent);
    Body* pChild = FindEditableBody(description.Child);
    if (pParent == nullptr || pChild == nullptr || pParent == pChild
        || (pParent->State.Type != BodyType::Dynamic && pChild->State.Type != BodyType::Dynamic))
    {
        return {};
    }

    JointConstraintFrame frame = description.Frame;
    const float axisLength = frame.TwistAxisLocal.Length();
    const float rotationLength = frame.ReferenceRelativeRotation.LengthSq();
    if (IsFiniteCenterOfMassVector(frame.ParentLocalAnchor) == false
        || IsFiniteCenterOfMassVector(frame.ChildLocalAnchor) == false
        || std::isfinite(axisLength) == false || axisLength <= 1.0e-6f
        || std::isfinite(rotationLength) == false || rotationLength <= 1.0e-12f
        || IsNonNegativeFinite(frame.SwingLimitRadians) == false
        || std::isfinite(frame.TwistMinRadians) == false || std::isfinite(frame.TwistMaxRadians) == false
        || frame.TwistMinRadians > frame.TwistMaxRadians)
    {
        return {};
    }
    frame.TwistAxisLocal = frame.TwistAxisLocal / axisLength;
    frame.ReferenceRelativeRotation = frame.ReferenceRelativeRotation.Normalized();

    if (m_FreeJoints.empty() == true)
    {
        if (m_Joints.size() >= RigidBodyJointId::InvalidIndex)
        {
            return {};
        }
        // CreateBody()と同じく、破棄で失敗しないように空き番号の領域を先に確保します。
        ReserveAtLeast(m_FreeJoints, m_Joints.size() + 1u);
        m_Joints.emplace_back();
        m_FreeJoints.push_back(static_cast<std::uint32_t>(m_Joints.size() - 1u));
    }
    const std::uint32_t index = m_FreeJoints.back();
    if (description.CollideConnected == false)
    {
        m_JointIgnorePairs.insert(ProxyPairKey::Create(
            GetBodyValue(description.Parent.Index), GetBodyValue(description.Child.Index)));
    }
    m_FreeJoints.pop_back();

    Joint& joint = m_Joints[index];
    joint.IsAlive = true;
    joint.CollideConnected = description.CollideConnected;
    joint.Parent = description.Parent.Index;
    joint.Child = description.Child.Index;
    joint.Frame = frame;
    ++m_JointCount;

    for (Body* pBody : { pParent, pChild })
    {
        if (pBody->State.Type == BodyType::Dynamic)
        {
            WakeRigidBody(pBody->State);
        }
    }
    return RigidBodyJointId{ index, joint.Generation, m_WorldId };
}

bool RigidBodyWorld::DestroyJoint(RigidBodyJointId id)
{
    if (m_IsStepping == true || IsAlive(id) == false)
    {
        return false;
    }
    ReleaseJoint(id.Index);
    return true;
}

bool RigidBodyWorld::IsAlive(RigidBodyJointId id) const
{
    return id.WorldId == m_WorldId && id.Index < m_Joints.size()
        && m_Joints[id.Index].IsAlive == true && m_Joints[id.Index].Generation == id.Generation;
}

void RigidBodyWorld::ReleaseJoint(std::uint32_t index)
{
    Joint& joint = m_Joints[index];
    for (const std::uint32_t slot : { joint.Parent, joint.Child })
    {
        if (m_Bodies[slot].State.Type == BodyType::Dynamic)
        {
            WakeRigidBody(m_Bodies[slot].State);
        }
    }

    const auto makePairKey = [this](const Joint& target)
    {
        return ProxyPairKey::Create(GetBodyValue(target.Parent), GetBodyValue(target.Child));
    };
    const ProxyPairKey key = makePairKey(joint);
    const std::uint32_t generation = joint.Generation + 1u;
    joint = Joint{};
    joint.Generation = generation;
    --m_JointCount;
    // 同じ2つの剛体を複数の関節がつなぐ場合があるため、除外を求める関節が残っていなければ取り除きます。
    if (m_JointIgnorePairs.contains(key) == true
        && std::none_of(m_Joints.begin(), m_Joints.end(), [&](const Joint& other)
            { return other.IsAlive == true && other.CollideConnected == false && makePairKey(other) == key; }))
    {
        m_JointIgnorePairs.erase(key);
    }
    if (generation != 0u)
    {
        m_FreeJoints.push_back(index);
    }
}

bool RigidBodyWorld::IsPairExcluded(std::uint32_t slotA, std::uint32_t slotB) const
{
    if (m_Bodies[slotA].Filter.Accepts(m_Bodies[slotB].Filter) == false)
    {
        return true;
    }
    if (m_IgnorePairs.empty() == true && m_JointIgnorePairs.empty() == true)
    {
        return false;
    }
    const ProxyPairKey key = ProxyPairKey::Create(GetBodyValue(slotA), GetBodyValue(slotB));
    return m_IgnorePairs.contains(key) || m_JointIgnorePairs.contains(key);
}

// ============================================================================
// 共通処理
// ============================================================================

const RigidBodyWorld::Body* RigidBodyWorld::FindBody(RigidBodyId id) const
{
    if (id.WorldId != m_WorldId || id.Index >= m_Bodies.size())
    {
        return nullptr;
    }
    const Body& body = m_Bodies[id.Index];
    return body.IsAlive == true && body.Generation == id.Generation ? &body : nullptr;
}

RigidBodyWorld::Body* RigidBodyWorld::FindEditableBody(RigidBodyId id)
{
    return m_IsStepping == false && FindBody(id) != nullptr ? &m_Bodies[id.Index] : nullptr;
}

RigidBodyWorld::Body* RigidBodyWorld::FindEditableDynamic(RigidBodyId id)
{
    Body* pBody = FindEditableBody(id);
    return pBody != nullptr && pBody->State.Type == BodyType::Dynamic ? pBody : nullptr;
}

RigidBodyId RigidBodyWorld::MakeBodyId(std::uint32_t slot) const
{
    return RigidBodyId{ slot, m_Bodies[slot].Generation, m_WorldId };
}

std::uint64_t RigidBodyWorld::GetBodyValue(std::uint32_t slot) const
{
    return (static_cast<std::uint64_t>(m_Bodies[slot].Generation) << 32u) | slot;
}

RigidBodyView RigidBodyWorld::MakeView(Body& body)
{
    return RigidBodyView{ &body.Pose.Position, &body.Pose.Rotation, &body.State, &body.Shape, body.CenterMode };
}

bool RigidBodyWorld::TryComputeBounds(const Body& body, AABB& outBounds)
{
    AABB bounds{};
    if (body.Shape.Type == ColliderType::Sphere)
    {
        bounds = ComputeBounds(SphereGeometry{ body.Pose.Position + body.Shape.Offset, body.Shape.Radius });
    }
    else if (body.Shape.Type == ColliderType::Box)
    {
        OBB box{};
        if (TryBuildOBB(body.Pose, body.Shape.Offset, body.Shape.HalfExtents, box) == false)
        {
            return false;
        }
        bounds = ComputeBounds(box);
    }
    else if (body.Shape.Type == ColliderType::Capsule)
    {
        Capsule capsule{};
        if (TryBuildCapsule(body.Pose, body.Shape.Offset, body.Shape.Radius, body.Shape.HalfLength, capsule) == false)
        {
            return false;
        }
        bounds = ComputeBounds(capsule);
    }
    else if (body.Shape.Type == ColliderType::StaticMesh && body.pMesh != nullptr)
    {
        bounds = ComputeTransformedBounds(body.Pose.GetTransform(), body.Shape.Offset,
            body.pMesh->GetLocalMinimum(), body.pMesh->GetLocalMaximum());
    }
    else
    {
        return false;
    }

    if (IsFiniteCenterOfMassVector(bounds.Min) == false || IsFiniteCenterOfMassVector(bounds.Max) == false
        || IsFiniteCenterOfMassVector(bounds.GetCenter()) == false)
    {
        return false;
    }
    outBounds = bounds;
    return true;
}

bool RigidBodyWorld::TryBuildBodyPlane(const Body& body, PlaneGeometry& outPlane)
{
    return TryBuildPlane(body.Pose.Position, body.Shape.Offset, body.PlaneNormal, body.PlaneOffset, outPlane);
}

// 支えや相手を失った剛体が、Sleepしたまま空中に残らないようにします。
void RigidBodyWorld::WakeConnectedBodies(std::uint32_t slot)
{
    for (const RigidBodyContact& contact : m_Contacts)
    {
        if (contact.IsTrigger == true || (contact.A.Index != slot && contact.B.Index != slot))
        {
            continue;
        }
        Body& other = m_Bodies[contact.A.Index == slot ? contact.B.Index : contact.A.Index];
        if (other.State.Type == BodyType::Dynamic)
        {
            WakeRigidBody(other.State);
        }
    }
    for (const Joint& joint : m_Joints)
    {
        if (joint.IsAlive == false || (joint.Parent != slot && joint.Child != slot))
        {
            continue;
        }
        Body& other = m_Bodies[joint.Parent == slot ? joint.Child : joint.Parent];
        if (other.State.Type == BodyType::Dynamic)
        {
            WakeRigidBody(other.State);
        }
    }
}

// 重力を変えると、静止していた剛体の釣り合いも変わります。
void RigidBodyWorld::WakeAllBodies()
{
    for (Body& body : m_Bodies)
    {
        if (body.IsAlive == true && body.State.Type == BodyType::Dynamic)
        {
            WakeRigidBody(body.State);
        }
    }
}

void RigidBodyWorld::EraseContacts(std::uint32_t slot)
{
    std::erase_if(m_Contacts, [slot](const RigidBodyContact& contact)
        { return contact.A.Index == slot || contact.B.Index == slot; });
}

// ============================================================================
// 状態の取得
// ============================================================================

bool RigidBodyWorld::TryGetState(RigidBodyId id, RigidBodyState& outState) const
{
    const Body* pBody = FindBody(id);
    if (pBody == nullptr)
    {
        return false;
    }
    outState = pBody->State;
    return true;
}

bool RigidBodyWorld::TryGetPose(RigidBodyId id, ShapePose& outPose) const
{
    const Body* pBody = FindBody(id);
    if (pBody == nullptr)
    {
        return false;
    }
    outPose = pBody->Pose;
    return true;
}

bool RigidBodyWorld::TryGetCenterOfMass(RigidBodyId id, math::Vec3& outCenter) const
{
    const Body* pBody = FindBody(id);
    if (pBody == nullptr)
    {
        return false;
    }
    outCenter = pBody->Pose.Position;
    if (pBody->CenterMode == CenterOfMassMode::ShapeCenter)
    {
        outCenter += ResolveShapeCenterOffset(pBody->State, pBody->Pose.Rotation, pBody->Shape);
    }
    return true;
}

bool RigidBodyWorld::TryGetUserValue(RigidBodyId id, std::uint64_t& outValue) const
{
    const Body* pBody = FindBody(id);
    if (pBody == nullptr)
    {
        return false;
    }
    outValue = pBody->UserValue;
    return true;
}

bool RigidBodyWorld::TryGetCollider(RigidBodyId id, RigidBodyColliderState& outCollider) const
{
    const Body* pBody = FindBody(id);
    if (pBody == nullptr)
    {
        return false;
    }
    outCollider.Shape = pBody->Shape;
    outCollider.Material = pBody->Material;
    outCollider.IsTrigger = pBody->IsTrigger;
    outCollider.CenterMode = pBody->CenterMode;
    return true;
}

void RigidBodyWorld::GetBodies(std::vector<RigidBodyId>& outBodies) const
{
    outBodies.clear();
    outBodies.reserve(m_BodyCount);
    for (std::uint32_t slot = 0; slot < m_Bodies.size(); ++slot)
    {
        if (m_Bodies[slot].IsAlive == true)
        {
            outBodies.push_back(MakeBodyId(slot));
        }
    }
}

math::Vec3 RigidBodyWorld::EvaluateGravity(const math::Vec3& worldPosition) const
{
    return m_pGravity->Evaluate(worldPosition);
}

std::size_t RigidBodyWorld::GetAllocatedBytes() const
{
    const auto vectorBytes = [](const auto& container)
    {
        return container.capacity() * sizeof(container[0]);
    };
    // unordered系のNodeの大きさは実装で異なるため、要素とPointer 2つ分として見積もります。
    const auto setBytes = [](const auto& container)
    {
        return container.size() * (sizeof(ProxyPairKey) + 2u * sizeof(void*))
            + container.bucket_count() * sizeof(void*);
    };
    const StepScratch& scratch = m_Scratch;
    return vectorBytes(m_Bodies) + vectorBytes(m_FreeBodies) + vectorBytes(m_Planes)
        + vectorBytes(m_Joints) + vectorBytes(m_FreeJoints) + vectorBytes(m_Contacts)
        + m_BroadPhase.GetAllocatedBytes() + setBytes(m_IgnorePairs) + setBytes(m_JointIgnorePairs)
        + vectorBytes(scratch.Backup) + vectorBytes(scratch.Contacts) + vectorBytes(scratch.Constraints)
        + vectorBytes(scratch.JointContacts) + setBytes(scratch.EmittedPairs)
        + vectorBytes(scratch.TriangleCandidates) + vectorBytes(scratch.JointBodies)
        + vectorBytes(scratch.JointBodySlots) + vectorBytes(scratch.SlotToJointBody)
        + vectorBytes(scratch.JointConstraints) + vectorBytes(scratch.Supports)
        + vectorBytes(scratch.SupportSlots) + vectorBytes(scratch.Bounds)
        + scratch.SleepIslands.GetAllocatedBytes();
}

} // namespace Raven::ph
