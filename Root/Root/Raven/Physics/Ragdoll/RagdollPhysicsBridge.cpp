// Raven/Physics/Ragdoll/RagdollPhysicsBridge.cpp
#include "Raven/Physics/Ragdoll/RagdollPhysicsBridge.h"

#include <algorithm>
#include <cmath>
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Physics/Collision/Capsule.h"
#include "Raven/Physics/Collision/CollisionDetection.h"
#include "Raven/Physics/Ragdoll/RagdollConstraintSolver.h"
#include <limits>
#include <string>
#include <utility>

#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"

namespace Raven
{
namespace
{

bool SetError(std::string* errorMessage, const std::string& message)
{
    if (errorMessage != nullptr)
    {
        *errorMessage = message;
    }

    return false;
}

bool IsFinite(const math::Vec3& value)
{
    return std::isfinite(value.x)
        && std::isfinite(value.y)
        && std::isfinite(value.z);
}

} // namespace

const RagdollBodyDefinition* RagdollPhysicsBridge::FindBodyDefinition(
    const RagdollDefinition& definition,
    BoneIndex boneIndex,
    const Skeleton& skeleton) const
{
    if (boneIndex >= skeleton.GetBoneCount())
    {
        return nullptr;
    }

    const std::string& boneName = skeleton.GetBone(boneIndex).Name;
    for (const RagdollBodyDefinition& bodyDefinition : definition.Bodies)
    {
        if (bodyDefinition.BoneName == boneName)
        {
            return &bodyDefinition;
        }
    }

    return nullptr;
}

bool RagdollPhysicsBridge::CreateBodies(
    Scene& scene,
    RagdollRuntime& ragdoll,
    const std::string& entityNamePrefix,
    std::string* errorMessage)
{
    if (errorMessage != nullptr)
    {
        errorMessage->clear();
    }

    if (ragdoll.IsBuilt() == false)
    {
        return SetError(errorMessage, "Physics Body生成にはBuild済みRagdollRuntimeが必要です");
    }
    if (m_Bindings.empty() == false)
    {
        return SetError(errorMessage, "Ragdoll Physics Bodyは既に生成されています");
    }

    const Skeleton* skeleton = ragdoll.GetSkeleton();
    if (skeleton == nullptr)
    {
        return SetError(errorMessage, "Ragdoll Skeletonがnullptrです");
    }

    const RagdollDefinition& definition = ragdoll.GetDefinition();
    std::vector<RagdollPhysicsBodyBinding> bindings;
    bindings.reserve(ragdoll.GetBodies().size());

    for (const RagdollBodyState& bodyState : ragdoll.GetBodies())
    {
        const RagdollBodyDefinition* bodyDefinition = FindBodyDefinition(
            definition,
            bodyState.Bone,
            *skeleton);
        if (bodyDefinition == nullptr)
        {
            return SetError(errorMessage, "Ragdoll BodyDefinitionをBoneIndexから解決できません");
        }

        if (IsFinite(bodyState.Position) == false
            || std::isfinite(bodyState.Rotation.LengthSq()) == false
            || bodyState.Rotation.LengthSq() <= math::Epsilon)
        {
            return SetError(errorMessage, "Ragdoll Body初期Poseが不正です: " + bodyDefinition->BoneName);
        }

        Entity entity = scene.CreateEntity(entityNamePrefix + "_" + bodyDefinition->BoneName);
        if (static_cast<bool>(entity) == false)
        {
            return SetError(errorMessage, "Ragdoll Physics Entityの生成に失敗しました");
        }

        TransformComponent& transform = entity.GetComponent<TransformComponent>();
        transform.Position = bodyState.Position;
        transform.Rotation = ph::PhysicsEulerFromOrientation(bodyState.Rotation.Normalized());

        RigidBodyComponent& rigidBody = entity.AddComponent<RigidBodyComponent>();
        rigidBody.SetBodyType(BodyType::Dynamic);
        rigidBody.SetMass(bodyDefinition->Mass);
        rigidBody.LinearVelocity = bodyState.LinearVelocity;
        rigidBody.AngularVelocity = bodyState.AngularVelocity;
        rigidBody.Orientation = bodyState.Rotation.Normalized();
        rigidBody.OrientationInitialized = true;
        rigidBody.UseGravity = true;
        // 連結剛体の高速な回転が投影を繰り返すのを抑える。減衰率の単位は 1/s。
        constexpr float angularDampingPerSecond = 2.0f;
        rigidBody.AngularDamping = angularDampingPerSecond;
        rigidBody.AllowSleep = false;
        rigidBody.IsSleeping = false;

        ColliderComponent& collider = entity.AddComponent<ColliderComponent>();

        // ====================================================================
        // Ragdoll Body -> Capsule Collider
        // ====================================================================
        // RagdollBodyDefinitionのRadius / HalfLengthは最初からCapsule向けの意味で定義しているため、
        // Collider側にも同じ値をそのまま渡します。CapsuleはBoneローカル+Yを長軸とし、
        // Transformの回転に追従します。
        //
        // 以前のBox近似では四隅が床や隣接Bodyへ引っ掛かりやすく、肩・肘・膝などで
        // 不自然なContactが生まれていました。Capsule化により四肢の断面が連続曲面となり、
        // Ragdollの回転運動と接触がより自然になります。
        collider.Type = ColliderType::Capsule;
        collider.Radius = bodyDefinition->Radius;
        collider.HalfLength = bodyDefinition->HalfLength;
        collider.Restitution = 0.0f;
        collider.StaticFriction = 0.7f;
        collider.DynamicFriction = 0.5f;
        collider.IsTrigger = false;

        RagdollPhysicsBodyBinding binding{};
        binding.Bone = bodyState.Bone;
        binding.BodyEntity = entity;
        bindings.emplace_back(binding);
    }

    m_Bindings = std::move(bindings);

    // ========================================================================
    // Joint Parent / Child Bodyの自己衝突除外
    // ========================================================================
    // Ragdollでは関節で直接つながるBody同士が常に近接するため、通常のCollider衝突を
    // 同時に解くと「Jointは近づける / Contactは離す」という競合が発生します。
    // その結果、肩・肘・膝などが震えたり、Constraint Projectionが不安定になります。
    //
    // そこでDefinitionのJointごとにParent/Child Physics Entityを解決し、PhysicsWorldの
    // Ignore Pairへ登録します。隣接していないBody同士の自己衝突は残るため、腕が胴体を
    // 貫通するようなケースは従来通りContact Solverで処理されます。
    ph::PhysicsWorld& physicsWorld = scene.GetPhysicsWorld();
    for (const RagdollJointDefinition& jointDefinition : definition.Joints)
    {
        const BoneIndex parentBone = skeleton->FindBone(jointDefinition.ParentBoneName);
        const BoneIndex childBone = skeleton->FindBone(jointDefinition.ChildBoneName);
        if (parentBone == InvalidBoneIndex || childBone == InvalidBoneIndex)
        {
            return SetError(
                errorMessage,
                "Ragdoll Jointの衝突除外対象Boneを解決できません: "
                + jointDefinition.ParentBoneName + " -> " + jointDefinition.ChildBoneName);
        }

        const Entity parentEntity = FindEntity(parentBone);
        const Entity childEntity = FindEntity(childBone);
        if (static_cast<bool>(parentEntity) == false
            || static_cast<bool>(childEntity) == false)
        {
            return SetError(
                errorMessage,
                "Ragdoll Jointに対応するPhysics Entityを解決できません: "
                + jointDefinition.ParentBoneName + " -> " + jointDefinition.ChildBoneName);
        }

        physicsWorld.AddIgnoreCollisionPair(parentEntity, childEntity);
    }

    return true;
}

void RagdollPhysicsBridge::DestroyBodies(Scene& scene)
{
    ph::PhysicsWorld& physicsWorld = scene.GetPhysicsWorld();

    for (const RagdollPhysicsBodyBinding& binding : m_Bindings)
    {
        // Entity破棄前に、このBodyを含むIgnore Pairを明示的に解除します。
        // BroadPhase側にも孤立Pairの自動掃除がありますが、Bridgeが生成した設定は
        // Bridge自身で片付けることでLifetimeの責務を明確にします。
        physicsWorld.RemoveIgnoreCollisionPairsForEntity(binding.BodyEntity);
        physicsWorld.RemoveJointVelocityConstraintsForEntity(binding.BodyEntity);

        if (scene.IsEntityAlive(binding.BodyEntity))
        {
            scene.QueueDestroyEntity(binding.BodyEntity);
        }
    }

    m_Bindings.clear();
}

Entity RagdollPhysicsBridge::FindEntity(BoneIndex boneIndex) const
{
    for (const RagdollPhysicsBodyBinding& binding : m_Bindings)
    {
        if (binding.Bone == boneIndex)
        {
            return binding.BodyEntity;
        }
    }

    return Entity{};
}

bool RagdollPhysicsBridge::SyncRagdollToPhysics(
    Scene& scene,
    const RagdollRuntime& ragdoll,
    bool syncVelocities,
    std::string* errorMessage) const
{
    if (errorMessage != nullptr)
    {
        errorMessage->clear();
    }

    if (m_Bindings.empty())
    {
        return SetError(errorMessage, "Ragdoll Physics Bodyが生成されていません");
    }

    for (const RagdollPhysicsBodyBinding& binding : m_Bindings)
    {
        if (scene.IsEntityAlive(binding.BodyEntity) == false)
        {
            return SetError(errorMessage, "Ragdoll Physics Entityが破棄されています");
        }

        const RagdollBodyState* bodyState = ragdoll.FindBody(binding.Bone);
        if (bodyState == nullptr)
        {
            return SetError(errorMessage, "Bindingに対応するRagdoll Bodyがありません");
        }

        TransformComponent* transform = scene.TryGetComponent<TransformComponent>(
            binding.BodyEntity.GetIndex());
        RigidBodyComponent* rigidBody = scene.TryGetComponent<RigidBodyComponent>(
            binding.BodyEntity.GetIndex());
        if (transform == nullptr || rigidBody == nullptr)
        {
            return SetError(errorMessage, "Ragdoll Physics Entityの必須Componentがありません");
        }

        if (rigidBody->Type != BodyType::Dynamic)
        {
            continue;
        }
        transform->Position = bodyState->Position;
        transform->Rotation = ph::PhysicsEulerFromOrientation(bodyState->Rotation.Normalized());
        rigidBody->Orientation = bodyState->Rotation.Normalized();
        rigidBody->OrientationInitialized = true;
        rigidBody->IsSleeping = false;
        rigidBody->SleepTimer = 0.0f;

        if (syncVelocities)
        {
            rigidBody->LinearVelocity = bodyState->LinearVelocity;
            rigidBody->AngularVelocity = bodyState->AngularVelocity;
        }
    }

    return true;
}

bool RagdollPhysicsBridge::SyncPhysicsToRagdoll(
    const Scene& scene,
    RagdollRuntime& ragdoll,
    std::string* errorMessage) const
{
    if (errorMessage != nullptr)
    {
        errorMessage->clear();
    }

    if (m_Bindings.empty())
    {
        return SetError(errorMessage, "Ragdoll Physics Bodyが生成されていません");
    }

    for (const RagdollPhysicsBodyBinding& binding : m_Bindings)
    {
        if (scene.IsEntityAlive(binding.BodyEntity) == false)
        {
            return SetError(errorMessage, "Ragdoll Physics Entityが破棄されています");
        }

        const TransformComponent* transform = scene.TryGetComponent<TransformComponent>(
            binding.BodyEntity.GetIndex());
        const RigidBodyComponent* rigidBody = scene.TryGetComponent<RigidBodyComponent>(
            binding.BodyEntity.GetIndex());
        if (transform == nullptr || rigidBody == nullptr)
        {
            return SetError(errorMessage, "Ragdoll Physics Entityの必須Componentがありません");
        }

        RagdollBodyState state{};
        state.Bone = binding.Bone;
        state.Position = transform->Position;
        state.Rotation = rigidBody->OrientationInitialized
            ? rigidBody->Orientation.Normalized()
            : ph::PhysicsOrientationFromEuler(transform->Rotation);
        state.LinearVelocity = rigidBody->LinearVelocity;
        state.AngularVelocity = rigidBody->AngularVelocity;
        state.SceneInverseMass = rigidBody->Type == BodyType::Dynamic ? rigidBody->InverseMass : 0.0f;
        const auto* pCollider = scene.TryGetComponent<ColliderComponent>(binding.BodyEntity.GetIndex());
        state.WorldInverseInertia = ph::ComputeWorldInverseInertia(transform, rigidBody, pCollider);

        if (ragdoll.SetBodyState(binding.Bone, state, errorMessage) == false)
        {
            return false;
        }
    }

    return true;
}

namespace
{
// カプセルの中心線のうち、面の範囲内にある部分で最も低い点を求める。
// 床端からはみ出した端点で高さを測ると、面が外側へ続いているように支えてしまうため。
bool FindLowestPointOnFace(const ph::OBB& box, const ph::Capsule& capsule, int axis,
    const math::Vec3& outward, math::Vec3& point)
{
    const auto a = box.ToLocalPoint(capsule.SegmentA);
    const auto b = box.ToLocalPoint(capsule.SegmentB);
    float begin = 0.0f;
    float end = 1.0f;
    for (int other = 0; other < 3; ++other)
    {
        if (other == axis)
        {
            continue;
        }
        const float extent = box.HalfExtents[other];
        const float delta = b[other] - a[other];
        if (std::abs(delta) <= 1.0e-8f)
        {
            if (std::abs(a[other]) > extent)
            {
                return false;
            }
            continue;
        }
        const float first = (-extent - a[other]) / delta;
        const float second = (extent - a[other]) / delta;
        begin = std::max(begin, std::min(first, second));
        end = std::min(end, std::max(first, second));
    }
    if (begin > end)
    {
        return false;
    }
    const auto direction = capsule.SegmentB - capsule.SegmentA;
    point = capsule.SegmentA + direction * (math::Vec3::Dot(direction, outward) > 0.0f ? begin : end);
    return true;
}

// 前Stepで外側にあった面を使う。深い貫入で最短脱出面が裏側に変わるのを防ぐ。
// 面の範囲内にある中心線の最下点を使い、回転による端点の移動も考慮する。
// 面の範囲外だけで接する辺・角の接触は、通常のCapsule–Box判定に任せる。
bool FindCrossedFace(const ph::OBB& box, const ph::Capsule& previous,
    const ph::Capsule& current, math::Vec3& normal, float& depth, math::Vec3& contactPoint)
{
    float bestGap = std::numeric_limits<float>::max();
    for (int axis = 0; axis < 3; ++axis)
    {
        for (float sign : {-1.0f, 1.0f})
        {
            const auto outward = box.Axis[axis] * sign;
            const auto gap = [&](const ph::Capsule& capsule, const math::Vec3& point)
            {
                return math::Vec3::Dot(point - box.Center, outward) - capsule.Radius - box.HalfExtents[axis];
            };
            // 線分上の点の高さは両端の間に収まる。両端だけで不成立と分かる面は、範囲の計算を省く。
            // 余裕は丸め誤差で判定が変わらないためのもの。
            constexpr float margin = 1.0e-3f;
            if (std::min(gap(current, current.SegmentA), gap(current, current.SegmentB)) > margin
                || std::max(gap(previous, previous.SegmentA), gap(previous, previous.SegmentB)) < -0.002f - margin)
            {
                continue;
            }
            math::Vec3 point{};
            if (FindLowestPointOnFace(box, current, axis, outward, point) == false)
            {
                continue;
            }
            const float after = gap(current, point);
            // 前Stepで面の範囲外にいた場合は、端点の高さで外側にあったかを判断する。
            math::Vec3 oldPoint{};
            if (FindLowestPointOnFace(box, previous, axis, outward, oldPoint) == false)
            {
                oldPoint = math::Vec3::Dot(previous.SegmentA, outward) < math::Vec3::Dot(previous.SegmentB, outward)
                    ? previous.SegmentA : previous.SegmentB;
            }
            const float before = gap(previous, oldPoint);
            if (before < -0.002f || after > 0.0f || before >= bestGap)
            {
                continue;
            }
            bestGap = before;
            normal = outward;
            depth = -after;
            contactPoint = point - outward * current.Radius;
        }
    }
    return bestGap < std::numeric_limits<float>::max();
}

struct ContactPair
{
    Entity Obstacle;
    const TransformComponent* pTransform = nullptr;
    const ColliderComponent* pCollider = nullptr;
    ph::OBB Box{};
    float StaticFriction = 0.0f;
    float DynamicFriction = 0.0f;
    float NormalImpulse = 0.0f;
    math::Vec3 TangentImpulse{};
    math::Vec3 Normal{};
    math::Vec3 ContactPoint{};
    bool HasContact = false;
};

struct ProjectedBody
{
    Entity Body;
    RagdollBodyState* pState = nullptr;
    const ColliderComponent* pShape = nullptr;
    ph::Capsule Start{};
    std::vector<ContactPair> Pairs;
};

// 接触点に作用するインパルスの法線・接線成分は同じStep内で累積する。
// 通常の接触解決分は既に速度に含まれるため、差分だけを適用する。
void ProjectContact(RagdollBodyState& state, const math::Vec3& contactPoint,
    const math::Vec3& normal, float depth, ContactPair& pair, RagdollContactStatistics& statistics)
{
    constexpr float contactSlop = 0.0005f;
    const float correction = std::max(depth - contactSlop, 0.0f);
    const auto arm = contactPoint - state.Position;
    state.Position += normal * correction;
    statistics.LastCorrection = std::max(statistics.LastCorrection, depth);
    statistics.PenetrationResidual = std::max(statistics.PenetrationResidual, depth - correction);
    if (math::Vec3::Dot(pair.Normal, normal) < 0.99f)
    {
        pair.NormalImpulse = 0.0f;
        pair.TangentImpulse = {};
    }
    pair.Normal = normal;
    pair.ContactPoint = state.Position + arm;
    pair.HasContact = true;
    const auto spin = math::Vec3::Cross(arm, normal);
    const auto response = state.WorldInverseInertia * spin;
    const float effective = state.SceneInverseMass + math::Vec3::Dot(spin, response);
    const float incoming = math::Vec3::Dot(state.LinearVelocity + math::Vec3::Cross(state.AngularVelocity, arm), normal);
    if (effective <= 1.0e-12f)
    {
        return;
    }
    const float impulse = std::max(-incoming / effective, 0.0f);
    // インパルスの仕事は接触点の更新前後の平均速度との内積。
    statistics.MaxNormalWork = std::max(statistics.MaxNormalWork,
        impulse * (incoming + 0.5f * impulse * effective));
    pair.NormalImpulse += impulse;
    state.LinearVelocity += normal * (impulse * state.SceneInverseMass);
    state.AngularVelocity += response * impulse;
    const auto velocity = state.LinearVelocity + math::Vec3::Cross(state.AngularVelocity, arm);
    const auto tangent = velocity - normal * math::Vec3::Dot(velocity, normal);
    const float speed = tangent.Length();
    if (speed > 1.0e-6f && pair.NormalImpulse > 0.0f && incoming <= 0.0f)
    {
        const auto direction = tangent / speed;
        const auto torque = math::Vec3::Cross(arm, direction);
        const auto angular = state.WorldInverseInertia * torque;
        const float mass = state.SceneInverseMass + math::Vec3::Dot(torque, angular);
        auto candidate = pair.TangentImpulse - direction * (speed / mass);
        const float length = candidate.Length();
        if (length > pair.StaticFriction * pair.NormalImpulse)
        {
            candidate *= std::min(1.0f, pair.DynamicFriction * pair.NormalImpulse / length);
        }
        const auto delta = candidate - pair.TangentImpulse;
        // 接線の向きが反転しても、摩擦で滑りを加速させない。
        const auto deltaAngular = state.WorldInverseInertia * math::Vec3::Cross(arm, delta);
        const auto deltaVelocity = delta * state.SceneInverseMass + math::Vec3::Cross(deltaAngular, arm);
        const float work = math::Vec3::Dot(delta, velocity + deltaVelocity * 0.5f);
        if (work <= 0.0f)
        {
            pair.TangentImpulse = candidate;
            state.LinearVelocity += delta * state.SceneInverseMass;
            state.AngularVelocity += deltaAngular;
            statistics.MaxFrictionWork = std::max(statistics.MaxFrictionWork, work);
        }
    }
}

void ResolvePair(ProjectedBody& body, ContactPair& pair, RagdollContactStatistics& statistics)
{
    auto& state = *body.pState;
    // Quaternionを正規姿勢として、そのまま端点を求める。Euler往復による誤差を避ける。
    const auto center = state.Position + state.Rotation.Rotate(body.pShape->Offset);
    const auto half = state.Rotation.Rotate({0.0f, std::abs(body.pShape->HalfLength), 0.0f});
    const ph::Capsule current{center - half, center + half, std::abs(body.pShape->Radius)};
    TransformComponent pose{};
    if (pair.pCollider->Type == ColliderType::Plane)
    {
        pose.Position = state.Position;
        pose.Rotation = ph::PhysicsEulerFromOrientation(state.Rotation);
    }
    ph::ContactManifold contact{};
    if (pair.pCollider->Type == ColliderType::Box)
    {
        ++statistics.BoxQueries;
        math::Vec3 normal{};
        float depth = 0.0f;
        math::Vec3 contactPoint{};
        if (FindCrossedFace(pair.Box, body.Start, current, normal, depth, contactPoint))
        {
            ProjectContact(state, contactPoint, normal, depth, pair, statistics);
            return;
        }
        ++statistics.FallbackQueries;
        if (ph::GenerateCapsuleBoxManifold(body.Body, current, *body.pShape,
            pair.Obstacle, pair.Box, *pair.pCollider, contact) == false)
        {
            pair.NormalImpulse = 0.0f;
            pair.TangentImpulse = {};
            pair.HasContact = false;
            return;
        }
    }
    else if (ph::GenerateCapsulePlaneManifold(body.Body, pose, *body.pShape, pair.Obstacle,
        *pair.pTransform, *pair.pCollider, contact) == false)
    {
        pair.NormalImpulse = 0.0f;
        pair.TangentImpulse = {};
        pair.HasContact = false;
        return;
    }
    const auto normal = -contact.Normal;
    // 面で寝ている場合は低い側の端点を使う。Boxの外へ出た端点では支えられないため、判定が返した接触点を使う。
    const auto endpoint = math::Vec3::Dot(current.SegmentA, normal) < math::Vec3::Dot(current.SegmentB, normal)
        ? current.SegmentA : current.SegmentB;
    auto contactPoint = endpoint - normal * current.Radius;
    if (pair.pCollider->Type == ColliderType::Box)
    {
        const auto local = pair.Box.ToLocalPoint(contactPoint);
        for (int axis = 0; axis < 3; ++axis)
        {
            if (std::abs(local[axis]) > pair.Box.HalfExtents[axis] + 0.002f)
            {
                contactPoint = contact.Points[0].Position;
                break;
            }
        }
    }
    ProjectContact(state, contactPoint, normal, contact.Points[0].Penetration, pair, statistics);
}

bool HasConverged(const RagdollRuntime& ragdoll, const RagdollConstraintSolver& solver,
    std::vector<RagdollBodyState>& last, RagdollContactStatistics& statistics)
{
    const auto& bodies = ragdoll.GetBodies();
    bool isStable = true;
    for (std::size_t index = 0; index < bodies.size(); ++index)
    {
        const auto& state = bodies[index];
        const auto& old = last[index];
        const auto rotation = state.Rotation * old.Rotation.Inversed();
        const math::Vec3 delta{rotation.x, rotation.y, rotation.z};
        if ((state.Position - old.Position).LengthSq() > 1.0e-8f || delta.LengthSq() > 1.0e-8f
            || (state.LinearVelocity - old.LinearVelocity).LengthSq() > 1.0e-6f
            || (state.AngularVelocity - old.AngularVelocity).LengthSq() > 1.0e-4f)
        {
            isStable = false;
        }
        last[index] = state;
    }
    statistics.AnchorResidual = 0.0f;
    for (const auto& joint : solver.GetConstraints())
    {
        const auto* pParent = ragdoll.FindBody(joint.ParentBone);
        const auto* pChild = ragdoll.FindBody(joint.ChildBone);
        const auto parentAnchor = pParent->Position + pParent->Rotation.Rotate(joint.ParentLocalAnchor);
        const auto childAnchor = pChild->Position + pChild->Rotation.Rotate(joint.ChildLocalAnchor);
        statistics.AnchorResidual = std::max(statistics.AnchorResidual, (parentAnchor - childAnchor).Length());
    }
    return isStable && statistics.PenetrationResidual <= 0.0006f && statistics.VelocityResidual <= 0.01f
        && statistics.AnchorResidual <= 0.05f;
}
}

bool RagdollPhysicsBridge::SolveAfterPhysics(Scene& scene, RagdollRuntime& ragdoll,
    const RagdollConstraintSolver& solver, const RagdollConstraintSolverSettings& settings,
    std::string* errorMessage, RagdollContactStatistics* pStatistics) const
{
    RagdollContactStatistics statistics{};
    // 前回の同期姿勢はこの呼び出し内だけ保持する。破棄済みEntityの接触履歴を持ち越さない。
    const auto previous = ragdoll.GetBodies();
    if (SyncPhysicsToRagdoll(scene, ragdoll, errorMessage) == false)
    {
        return false;
    }
    // SceneとRagdollはこの呼び出し中に構造変更しない。参照は同期後に取得し、
    // 次のStepやEntityの再生成まで持ち越さない。
    std::vector<ContactPair> obstacles;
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
        ContactPair obstacle{};
        obstacle.Obstacle = entity;
        obstacle.pTransform = &transform;
        obstacle.pCollider = &collider;
        if (collider.Type == ColliderType::Box && ph::ComputeBoxOBB(transform, collider, obstacle.Box) == false)
        {
            continue;
        }
        obstacles.push_back(obstacle);
    }
    std::vector<ProjectedBody> bodies;
    bodies.reserve(previous.size());
    for (const auto& old : previous)
    {
        ProjectedBody body{};
        body.pState = ragdoll.FindBody(old.Bone);
        if (body.pState == nullptr)
        {
            return SetError(errorMessage, "Ragdoll Bodyが見つかりません");
        }
        if (body.pState->SceneInverseMass <= 0.0f)
        {
            continue;
        }
        body.Body = FindEntity(old.Bone);
        body.pShape = scene.TryGetComponent<ColliderComponent>(body.Body.GetIndex());
        if (body.pShape == nullptr)
        {
            return SetError(errorMessage, "Ragdoll Colliderが見つかりません");
        }
        TransformComponent pose{};
        pose.Position = old.Position;
        pose.Rotation = ph::PhysicsEulerFromOrientation(old.Rotation);
        if (body.pShape->IsTrigger || ph::ComputeCapsule(pose, *body.pShape, body.Start) == false)
        {
            continue;
        }
        for (auto pair : obstacles)
        {
            if (scene.GetPhysicsWorld().IsCollisionPairIgnored(body.Body, pair.Obstacle))
            {
                continue;
            }
            pair.StaticFriction = std::sqrt(std::max(0.0f, body.pShape->StaticFriction)
                * std::max(0.0f, pair.pCollider->StaticFriction));
            pair.DynamicFriction = std::sqrt(std::max(0.0f, body.pShape->DynamicFriction)
                * std::max(0.0f, pair.pCollider->DynamicFriction));
            for (const auto& contact : scene.GetPhysicsWorld().GetContactManifolds())
            {
                const bool isA = contact.A == body.Body && contact.B == pair.Obstacle;
                const bool isB = contact.B == body.Body && contact.A == pair.Obstacle;
                if (contact.IsTrigger || (isA == false && isB == false))
                {
                    continue;
                }
                pair.Normal = isA ? -contact.Normal : contact.Normal;
                for (std::size_t index = 0; index < contact.PointCount; ++index)
                {
                    const auto& point = contact.Points[index];
                    pair.NormalImpulse += point.AccumulatedNormalImpulse;
                    pair.TangentImpulse += point.CachedTangent * (isA ? -point.AccumulatedTangentImpulse : point.AccumulatedTangentImpulse);
                }
            }
            body.Pairs.push_back(pair);
        }
        bodies.push_back(std::move(body));
    }
    auto iteration = settings;
    iteration.Iterations = 1;
    constexpr std::size_t maxPasses = 48;
    const auto requested = settings.ContactIterationLimit == 0 ? settings.Iterations * 6 : settings.ContactIterationLimit;
    const auto passes = std::min(requested, maxPasses);
    auto last = ragdoll.GetBodies();
    std::size_t stablePasses = 0;
    for (std::size_t pass = 0; pass < passes; ++pass)
    {
        statistics.Iterations = pass + 1;
        statistics.LastCorrection = 0.0f;
        statistics.PenetrationResidual = 0.0f;
        statistics.VelocityResidual = 0.0f;
        if (solver.Solve(ragdoll, iteration, errorMessage) == false)
        {
            return false;
        }
        for (auto& body : bodies)
        {
            for (auto& pair : body.Pairs)
            {
                ResolvePair(body, pair, statistics);
            }
        }
        for (const auto& body : bodies)
        {
            const auto& state = *body.pState;
            for (const auto& pair : body.Pairs)
            {
                if (pair.HasContact)
                {
                    const auto velocity = state.LinearVelocity
                        + math::Vec3::Cross(state.AngularVelocity, pair.ContactPoint - state.Position);
                    statistics.VelocityResidual = std::max(statistics.VelocityResidual, -math::Vec3::Dot(velocity, pair.Normal));
                }
            }
        }
        statistics.MaxCorrection = std::max(statistics.MaxCorrection, statistics.LastCorrection);
        stablePasses = HasConverged(ragdoll, solver, last, statistics) ? stablePasses + 1 : 0;
        if (statistics.Iterations >= settings.Iterations && stablePasses >= 2)
        {
            break;
        }
    }
    statistics.IsExhausted = passes > 0 && stablePasses < 2;
    if (pStatistics != nullptr)
    {
        *pStatistics = statistics;
    }
    // SolverのInitializeで基準姿勢が変わることがあるため、毎回現在の定義で上書きする。
    for (const auto& joint : solver.GetConstraints())
    {
        ph::JointVelocityConstraint constraint{};
        constraint.Parent = FindEntity(joint.ParentBone);
        constraint.Child = FindEntity(joint.ChildBone);
        constraint.ParentLocalAnchor = joint.ParentLocalAnchor;
        constraint.ChildLocalAnchor = joint.ChildLocalAnchor;
        constraint.ReferenceRelativeRotation = joint.ReferenceRelativeRotation;
        constraint.TwistAxisLocal = joint.TwistAxisLocal;
        constraint.SwingLimitRadians = joint.SwingLimitRadians;
        constraint.TwistMinRadians = joint.TwistMinRadians;
        constraint.TwistMaxRadians = joint.TwistMaxRadians;
        scene.GetPhysicsWorld().SetJointVelocityConstraint(constraint);
    }
    return SyncRagdollToPhysics(scene, ragdoll, true, errorMessage);
}

} // namespace Raven
