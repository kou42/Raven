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
// 前Stepで外側にあった面を使う。深い貫入で最短脱出面が裏側に変わるのを防ぐ。
// 線分両端の投影を使い、回転による端点の移動も考慮する。
bool FindCrossedFace(const ph::OBB& box, const ph::Capsule& previous,
    const ph::Capsule& current, math::Vec3& normal, float& depth)
{
    float bestGap = std::numeric_limits<float>::max();
    for (int axis = 0; axis < 3; ++axis)
    {
        for (float sign : {-1.0f, 1.0f})
        {
            const auto outward = box.Axis[axis] * sign;
            const auto gap = [&](const ph::Capsule& capsule)
            {
                return std::min(math::Vec3::Dot(capsule.SegmentA - box.Center, outward),
                    math::Vec3::Dot(capsule.SegmentB - box.Center, outward))
                    - capsule.Radius - box.HalfExtents[axis];
            };
            const float before = gap(previous);
            const float after = gap(current);
            if (before < -0.002f || after > 0.0f || before >= bestGap)
            {
                continue;
            }
            const float fraction = std::clamp(before / std::max(before - after, 1.0e-8f), 0.0f, 1.0f);
            const auto a = box.ToLocalPoint(previous.SegmentA + (current.SegmentA - previous.SegmentA) * fraction);
            const auto b = box.ToLocalPoint(previous.SegmentB + (current.SegmentB - previous.SegmentB) * fraction);
            bool overlaps = true;
            for (int other = 0; other < 3; ++other)
            {
                if (other == axis)
                {
                    continue;
                }
                const float extent = box.HalfExtents[other] + current.Radius;
                if (std::min(a[other], b[other]) > extent || std::max(a[other], b[other]) < -extent)
                {
                    overlaps = false;
                }
            }
            if (overlaps)
            {
                bestGap = before;
                normal = outward;
                depth = -after;
            }
        }
    }
    return bestGap < std::numeric_limits<float>::max();
}

void ProjectContact(RagdollBodyState& state, const ph::Capsule& capsule,
    const math::Vec3& normal, float depth, float friction)
{
    // 微小な接触余裕を残し、次Stepでも通常の摩擦・接触キャッシュを利用できるようにする。
    constexpr float contactSlop = 0.0005f;
    const float correction = std::max(depth - contactSlop, 0.0f);
    state.Position += normal * correction;
    const auto endpoint = math::Vec3::Dot(capsule.SegmentA, normal) < math::Vec3::Dot(capsule.SegmentB, normal)
        ? capsule.SegmentA : capsule.SegmentB;
    const auto arm = endpoint - normal * capsule.Radius - (state.Position - normal * correction);
    const auto spin = math::Vec3::Cross(arm, normal);
    const auto response = state.WorldInverseInertia * spin;
    const float effective = state.SceneInverseMass + math::Vec3::Dot(spin, response);
    const float incoming = math::Vec3::Dot(state.LinearVelocity + math::Vec3::Cross(state.AngularVelocity, arm), normal);
    if (incoming < 0.0f && effective > 1.0e-12f)
    {
        const float impulse = -incoming / effective;
        state.LinearVelocity += normal * (impulse * state.SceneInverseMass);
        state.AngularVelocity += response * impulse;
        // 投影で新たに生じた接触にも、法線インパルスに応じた摩擦を適用する。
        const auto velocity = state.LinearVelocity + math::Vec3::Cross(state.AngularVelocity, arm);
        const auto tangent = velocity - normal * math::Vec3::Dot(velocity, normal);
        const float speed = tangent.Length();
        if (speed > 1.0e-6f)
        {
            const auto direction = tangent / speed;
            const auto torque = math::Vec3::Cross(arm, direction);
            const auto angular = state.WorldInverseInertia * torque;
            const float mass = state.SceneInverseMass + math::Vec3::Dot(torque, angular);
            const float amount = std::min(speed / mass, friction * impulse);
            state.LinearVelocity -= direction * (amount * state.SceneInverseMass);
            state.AngularVelocity -= angular * amount;
        }
    }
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
    // 候補は呼び出し中だけ保持し、各反復で現在のカプセル姿勢を再評価する。
    std::vector<Entity> obstacles;
    for (auto [entity, transform, collider] : scene.View<TransformComponent, ColliderComponent>())
    {
        if (collider.IsTrigger || (collider.Type != ColliderType::Box && collider.Type != ColliderType::Plane))
        {
            continue;
        }
        const auto* pBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
        if (pBody == nullptr || pBody->Type == BodyType::Static)
        {
            obstacles.push_back(entity);
        }
    }
    auto iteration = settings;
    iteration.Iterations = 1;
    // 接触を挟むと鎖の上流へ誤差が戻るため、関節のみの反復より多く解く。
    constexpr std::size_t contactPassMultiplier = 6;
    constexpr float contactTolerance = 0.0006f;
    const std::size_t passes = settings.Iterations * contactPassMultiplier;
    // 固定支持では競合する拘束が同じ姿勢に収束しても接触補正量が残る。
    // 反復間の差も調べ、同じ解を繰り返し計算しない。
    auto last = previous;
    const bool isStationary = std::all_of(previous.begin(), previous.end(), [](const RagdollBodyState& state)
    {
        return state.LinearVelocity.LengthSq() == 0.0f && state.AngularVelocity.LengthSq() == 0.0f;
    });
    bool converged = false;
    for (std::size_t pass = 0; pass < passes; ++pass)
    {
        statistics.Iterations = pass + 1;
        statistics.LastCorrection = 0.0f;
        if (solver.Solve(ragdoll, iteration, errorMessage) == false)
        {
            return false;
        }
        for (const auto& old : previous)
        {
            auto* pState = ragdoll.FindBody(old.Bone);
            if (pState == nullptr)
            {
                return SetError(errorMessage, "Ragdoll Bodyが見つかりません");
            }
            if (pState->SceneInverseMass <= 0.0f)
            {
                continue;
            }
            auto entity = FindEntity(old.Bone);
            const auto* pShape = scene.TryGetComponent<ColliderComponent>(entity.GetIndex());
            if (pShape == nullptr)
            {
                return SetError(errorMessage, "Ragdoll Colliderが見つかりません");
            }
            const auto& shape = *pShape;
            if (shape.IsTrigger)
            {
                continue;
            }
            TransformComponent pose{};
            pose.Position = old.Position;
            pose.Rotation = ph::PhysicsEulerFromOrientation(old.Rotation);
            ph::Capsule start{};
            if (ph::ComputeCapsule(pose, shape, start) == false)
            {
                continue;
            }
            pose.Rotation = ph::PhysicsEulerFromOrientation(pState->Rotation);
            for (auto other : obstacles)
            {
                if (scene.GetPhysicsWorld().IsCollisionPairIgnored(entity, other))
                {
                    continue;
                }
                const auto& transform = other.GetComponent<TransformComponent>();
                const auto& collider = other.GetComponent<ColliderComponent>();
                pose.Position = pState->Position;
                ph::Capsule current{};
                if (ph::ComputeCapsule(pose, shape, current) == false)
                {
                    continue;
                }
                const float friction = std::sqrt(std::max(0.0f, shape.StaticFriction * collider.StaticFriction));
                ph::ContactManifold contact{};
                math::Vec3 normal{};
                float depth = 0.0f;
                if (collider.Type == ColliderType::Box)
                {
                    ph::OBB box{};
                    if (ph::ComputeBoxOBB(transform, collider, box)
                        && FindCrossedFace(box, start, current, normal, depth))
                    {
                        statistics.LastCorrection = std::max(statistics.LastCorrection, depth);
                        ProjectContact(*pState, current, normal, depth, friction);
                        continue;
                    }
                    if (ph::GenerateCapsuleBoxManifold(entity, pose, shape, other, transform, collider, contact) == false)
                    {
                        continue;
                    }
                }
                else if (ph::GenerateCapsulePlaneManifold(entity, pose, shape, other, transform, collider, contact) == false)
                {
                    continue;
                }
                statistics.LastCorrection = std::max(statistics.LastCorrection, contact.Points[0].Penetration);
                ProjectContact(*pState, current, -contact.Normal, contact.Points[0].Penetration, friction);
            }
        }
        statistics.MaxCorrection = std::max(statistics.MaxCorrection, statistics.LastCorrection);
        // 関節のみの既定反復を確保し、接触の追加補正が十分小さければ終了する。
        if (statistics.Iterations < settings.Iterations)
        {
            continue;
        }
        converged = statistics.LastCorrection <= contactTolerance;
        if (converged == false && isStationary)
        {
            converged = true;
            const auto& current = ragdoll.GetBodies();
            for (std::size_t index = 0; index < current.size(); ++index)
            {
                const auto& state = current[index];
                const auto& old = last[index];
                const auto rotation = (state.Rotation * old.Rotation.Inversed()).Normalized();
                const math::Vec3 rotationDelta{rotation.x, rotation.y, rotation.z};
                if (state.LinearVelocity.LengthSq() != 0.0f || state.AngularVelocity.LengthSq() != 0.0f
                    || (state.Position - old.Position).LengthSq() > 1.0e-12f
                    || rotationDelta.LengthSq() > 1.0e-12f)
                {
                    converged = false;
                }
                last[index] = state;
            }
        }
        if (converged)
        {
            break;
        }
    }
    statistics.IsExhausted = passes > 0 && converged == false;
    if (pStatistics != nullptr)
    {
        *pStatistics = statistics;
    }
    return SyncRagdollToPhysics(scene, ragdoll, true, errorMessage);
}

} // namespace Raven
