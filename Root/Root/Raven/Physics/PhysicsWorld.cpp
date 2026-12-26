#include "Raven/Diagnostics/Generated/MessageMetadata.generated.h"
#include <algorithm>
#include <cmath>
#include <limits>

#include "Raven/Core/CPUProfiler.h"
#include "Raven/Diagnostics/DiagnosticAPI.h"
#include "Raven/Diagnostics/DiagnosticMeasurement.h"
#include "Raven/Core/Containers/FrameVector.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Physics/Collision/AABB.h"
#include "Raven/Physics/Collision/BroadPhase.inl"
#include "Raven/Physics/Collision/Capsule.h"
#include "Raven/Physics/Collision/CollisionDetection.h"
#include "Raven/Physics/Collision/OBB.h"
#include "Raven/Physics/Collision/StaticSDFCollider.h"
#include "Raven/Physics/Solver/ContactSolver.h"

namespace Raven
{
namespace ph
{
namespace
{
// PhysicsWorld内ユーティリティ:
// 接触再利用やRayCast共通処理を局所化し、Step本体の見通しを保ちます。
// 次のシミュレーションステップで参加するように、剛体を起床させます。
void WakeRigidBody(RigidBodyComponent& rigidBody)
{
    rigidBody.IsSleeping = false;
    rigidBody.SleepTimer = 0.0f;
}

// 接触ペアの順序が入れ替わっていても、同じ接触として扱えるようにします。
bool IsSamePair(const ContactManifold& a, const ContactManifold& b)
{
    return (a.A == b.A && a.B == b.B)
        || (a.A == b.B && a.B == b.A);
}

// 剛体に明示的なQuaternion姿勢がある場合はその向きを使用し、
// 未初期化ならTransformのEuler角から接触計算用の姿勢を求めます。
// そうでない場合は Transform のオイラー角から接触向きを求めます。
math::Quat GetContactOrientation(
    const TransformComponent& transform,
    const RigidBodyComponent* body)
{
    return (body && body->OrientationInitialized)
        ? body->Orientation.Normalized()
        : PhysicsOrientationFromEuler(transform.Rotation);
}

// ワールド空間の接触点を剛体ローカル空間へ変換します。
// Persistent Contactで回転後も同じ接触を対応付けるために使用します。
// 回転や微小な移動後でも永続接触を正しく対応付けできるようにします。
math::Vec3 ContactLocalAnchor(
    const TransformComponent& transform,
    const RigidBodyComponent* body,
    const math::Vec3& worldPoint)
{
    return GetContactOrientation(transform, body)
        .Conjugate()
        .Rotate(worldPoint - transform.Position);
}

// 2つの接触特徴量が同じ幾何特徴の組み合わせを指しているかを確認します。
// これにより、回転しても Warm Start 用の接触点を安定して再利用できます。
// -----------------------------------------------------------------------
// Feature IDが同じ幾何特徴を表すか確認します。
// Entity順序が前フレームと逆転している場合はA/Bを入れ替えて比較します。
bool FeatureMatches(
    const ContactFeatureID& current,
    const ContactFeatureID& previous,
    bool sameOrder)
{
    if (!current.IsValid() || !previous.IsValid())
    {
        return false;
    }

    if (sameOrder)
    {
        return current == previous;
    }

    return current.TypeA == previous.TypeB
        && current.IndexA == previous.IndexB
        && current.TypeB == previous.TypeA
        && current.IndexB == previous.IndexA;
}

// Sphereに対するRayCastです。
// 二次方程式を解き、maxFraction以内で最も手前の交点を返します。
// -----------------------------------------------------------------------
// 球体とレイの交差方程式を解き、レイ上で最も近いヒット位置を返します。
bool RayCastSphere(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const math::Vec3& center,
    float radius,
    float& outFraction,
    math::Vec3& outNormal)
{
    const math::Vec3 m = origin - center;
    const float a = math::Vec3::Dot(direction, direction);
    if (a <= 1.0e-12f)
    {
        return false;
    }

    const float c = math::Vec3::Dot(m, m) - radius * radius;
    if (c <= 0.0f)
    {
        // Ray始点がSphere内部の場合はfraction=0として扱います。
        // -----------------------------------------------------------------------
        // 二次方程式 a*t^2 + 2b*t + c = 0 を解いて最短交点を選択します。
        // tは origin + direction * t のパラメータです。
        outFraction = 0.0f;
        const float lengthSquared = m.LengthSq();
        outNormal = lengthSquared > 1.0e-12f
            ? m / std::sqrt(lengthSquared)
            : -direction.Normalized();
        return true;
    }

    const float b = math::Vec3::Dot(m, direction);
    const float discriminant = b * b - a * c;
    if (discriminant < 0.0f)
    {
        return false;
    }

    outFraction = (-b - std::sqrt(discriminant)) / a;
    if (outFraction < 0.0f || outFraction > maxFraction)
    {
        return false;
    }

    outNormal = (origin + direction * outFraction - center).Normalized();
    return true;
}

// Planeに対するRayCastです。
// Planeは無限形状なのでBroad Phase Treeには載せず直接判定します。
// ----------------------------------------------------------------------------
// 平面コライダーに対して、平面方程式を用いてワールド空間上のレイ交差を求めます。
bool RayCastPlane(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const TransformComponent& transform,
    const ColliderComponent& collider,
    float& outFraction,
    math::Vec3& outNormal)
{
    math::Vec3 normal = collider.PlaneNormal.Normalized();
    if (normal.LengthSq() <= 1.0e-12f)
    {
        return false;
    }

    const float denominator = math::Vec3::Dot(normal, direction);
    const float distance = math::Vec3::Dot(
        normal,
        origin - (transform.Position + collider.Offset));

    if (std::abs(denominator) <= 1.0e-8f)
    {
        // RayとPlaneが平行で、始点がPlane上でもない場合は交差しません。
        if (std::abs(distance) > 1.0e-6f)
        {
            return false;
        }

        outFraction = 0.0f;
        outNormal = normal;
        return true;
    }

    const float fraction = -distance / denominator;
    if (fraction < 0.0f || fraction > maxFraction)
    {
        return false;
    }

    outFraction = fraction;
    outNormal = denominator < 0.0f ? normal : -normal;
    return true;
}

// Collider種別ごとのRayCast実装へ振り分けます。
// --------------------------------------------
// コライダーの形状に応じて、適切なレイキャスト処理へ振り分けます。
bool RayCastCollider(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const TransformComponent& transform,
    const ColliderComponent& collider,
    float& outFraction,
    math::Vec3& outNormal)
{
    if (collider.Type == ColliderType::Sphere)
    {
        return RayCastSphere(
            origin,
            direction,
            maxFraction,
            transform.Position + collider.Offset,
            std::max(collider.Radius, 0.0f),
            outFraction,
            outNormal);
    }

    if (collider.Type == ColliderType::Box)
    {
        OBB box{};
        return ComputeBoxOBB(transform, collider, box)
            && box.RayCast(origin, direction, maxFraction, outFraction, &outNormal);
    }

    if (collider.Type == ColliderType::Capsule)
    {
        Capsule capsule{};
        if (ComputeCapsule(transform, collider, capsule) == false)
        {
            return false;
        }

        return RayCastCapsule(
            origin,
            direction,
            maxFraction,
            capsule,
            outFraction,
            outNormal);
    }

    if (collider.Type == ColliderType::StaticMesh)
    {
        // StaticMeshはBroad PhaseでMesh全体AABBまで絞り込まれています。
        // ここで実TriangleへRayCastし、AABBだけのfalse positiveを除外します。
        return RayCastStaticMeshCollider(
            origin,
            direction,
            maxFraction,
            transform,
            collider,
            outFraction,
            outNormal);
    }

    if (collider.Type == ColliderType::Plane)
    {
        return RayCastPlane(
            origin,
            direction,
            maxFraction,
            transform,
            collider,
            outFraction,
            outNormal);
    }

    return false;
}

// ============================================================================
// RayCast Filter判定
// ============================================================================
// RigidBodyを持たないColliderは「動かないScene形状」とみなしStaticとして扱います。
// これによりFloorのような Transform + Collider のみのEntityも一貫してFilterできます。
bool PassesRayCastFilter(
    Scene& scene,
    Entity entity,
    const ColliderComponent& collider,
    const PhysicsRayCastFilter& filter)
{
    if (collider.Type == ColliderType::Plane && !filter.IncludePlanes)
    {
        return false;
    }

    const auto* rigidBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
    if (!rigidBody)
    {
        return filter.IncludeStatic;
    }

    switch (rigidBody->Type)
    {
    case BodyType::Static:
        return filter.IncludeStatic;
    case BodyType::Kinematic:
        return filter.IncludeKinematic;
    case BodyType::Dynamic:
        return filter.IncludeDynamic;
    default:
        return false;
    }
}
} // namespace

void PhysicsWorld::SetGravity(const math::Vec3& gravity)
{
    m_GravityField.SetAcceleration(gravity);
    // 設定変更時のみ発行し、毎フレームのPhysics Hot Pathを汚染しません。
    RAVEN_MESSAGE(Diagnostics::Messages::PhysicsGravityUpdated,
        Diagnostics::Messages::MakePhysicsGravityUpdated(gravity.x, gravity.y, gravity.z));
}

const math::Vec3& PhysicsWorld::GetGravity() const
{
    return m_GravityField.GetAcceleration();
}

// Solver実行前にDynamic剛体へ蓄積済みForce/Torqueを反映します。
void PhysicsWorld::ApplyForces(Scene& scene, float dt)
{
    RAVEN_PROFILE_SCOPE("Physics.ApplyForces");
    for (auto [entity, transform, rigidBody, collider]
        : scene.View<TransformComponent, RigidBodyComponent, ColliderComponent>())
    {
        static_cast<void>(entity);

        if (rigidBody.Type != BodyType::Dynamic
            || rigidBody.IsSleeping || rigidBody.IsCenterOfMassBlocked()
            || rigidBody.InverseMass <= 0.0f)
        {
            continue;
        }

        math::Vec3 acceleration{};
        if (rigidBody.UseGravity == true)
        {
            // GravityFieldはForceではなくworld-space加速度を返します。
            // 位置をField契約へ渡し、将来の非一様重力場でも積分経路を変更せず利用できるようにします。
            acceleration += m_GravityField.Evaluate(GetWorldCenterOfMass(&rigidBody, transform, &collider));
        }

        acceleration += rigidBody.Force * rigidBody.InverseMass;
        rigidBody.LinearVelocity += acceleration * dt;

        // Torqueはworld-space逆慣性テンソルを通して角加速度へ変換します。
        EnsurePhysicsOrientation(transform, rigidBody);
        rigidBody.AngularVelocity +=
            (ComputeWorldInverseInertia(&transform, &rigidBody, &collider) * rigidBody.Torque) * dt;
    }
}

// 線形速度・角速度へDampingを適用します。
// ----------------------------------------------------------
// 力が加わっていないときに、線形速度と角速度が自然に減衰するように調整します。
void PhysicsWorld::IntegrateVelocities(Scene& scene, float dt)
{
    RAVEN_PROFILE_SCOPE("Physics.IntegrateVelocities");
    for (auto [entity, rigidBody] : scene.View<RigidBodyComponent>())
    {
        static_cast<void>(entity);

        if (rigidBody.Type != BodyType::Dynamic || rigidBody.IsSleeping || rigidBody.IsCenterOfMassBlocked())
        {
            continue;
        }

        rigidBody.LinearVelocity *=
            1.0f / (1.0f + std::max(rigidBody.LinearDamping, 0.0f) * dt);
        rigidBody.AngularVelocity *=
            1.0f / (1.0f + std::max(rigidBody.AngularDamping, 0.0f) * dt);
    }
}

namespace
{
math::Vec3 ComputeAngularVelocity(const math::Quat& orientation, const math::Vec3& inverseInertia,
    const math::Vec3& angularMomentum)
{
    const math::Mat3 rotation = orientation.ToMat3();
    const math::Vec3 local = rotation.Transposed() * angularMomentum;
    return rotation * math::Vec3{ local.x * inverseInertia.x, local.y * inverseInertia.y, local.z * inverseInertia.z };
}

// 主慣性が軸ごとに異なる剛体は、外力がなくても姿勢とともに角速度が変わります。角速度を固定して姿勢だけを進めると
// 角運動量が変わるため、角運動量を固定し、進めた姿勢から角速度を求め直します（ジャイロ項に相当します）。
void IntegrateOrientation(TransformComponent& transform, RigidBodyComponent& body, const ColliderComponent* pCollider, float dt)
{
    const math::Mat3 inverse = ComputeLocalInverseInertia(&body, pCollider);
    const math::Vec3 inverseInertia{ inverse[0][0], inverse[1][1], inverse[2][2] };
    const bool canRotate = inverseInertia.x > 0.0f && inverseInertia.y > 0.0f && inverseInertia.z > 0.0f;
    const bool isIsotropic = inverseInertia.x == inverseInertia.y && inverseInertia.y == inverseInertia.z;
    if (dt <= 0.0f || canRotate == false || isIsotropic)
    {
        // Kinematicは指定された角速度を保ち、等方的な慣性では角速度が変わりません。
        IntegratePhysicsOrientation(transform, body, dt);
        return;
    }

    EnsurePhysicsOrientation(transform, body);
    const math::Quat initialOrientation = body.Orientation.Normalized();
    const math::Mat3 rotation = initialOrientation.ToMat3();
    const math::Vec3 local = rotation.Transposed() * body.AngularVelocity;
    const math::Vec3 angularMomentum = rotation
        * math::Vec3{ local.x / inverseInertia.x, local.y / inverseInertia.y, local.z / inverseInertia.z };

    // Step開始時の角速度で進めると運動エネルギーが増え続けるため、中間の姿勢の角速度を使います（中点法）。
    IntegratePhysicsOrientation(transform, body, 0.5f * dt);
    body.AngularVelocity = ComputeAngularVelocity(body.Orientation, inverseInertia, angularMomentum);
    body.Orientation = initialOrientation;
    IntegratePhysicsOrientation(transform, body, dt);
    body.AngularVelocity = ComputeAngularVelocity(body.Orientation, inverseInertia, angularMomentum);
}
}

// 現在の速度をTransformへ積分します。
// --------------------------------------------------------
// 速度更新後に、剛体の位置と向きを実際に移動させます。
void PhysicsWorld::IntegratePositions(Scene& scene, float dt)
{
    RAVEN_PROFILE_SCOPE("Physics.IntegratePositions");
    for (auto [entity, transform, rigidBody]
        : scene.View<TransformComponent, RigidBodyComponent>())
    {
        static_cast<void>(entity);

        if (rigidBody.Type == BodyType::Static || rigidBody.IsCenterOfMassBlocked()
            || (rigidBody.Type == BodyType::Dynamic && rigidBody.IsSleeping))
        {
            continue;
        }

        if (UsesShapeCenter(&rigidBody))
        {
            const auto* pCollider = scene.TryGetComponent<ColliderComponent>(entity.GetIndex());
            if (pCollider != nullptr)
            {
                const math::Vec3 center = GetWorldCenterOfMass(&rigidBody, transform, pCollider)
                    + rigidBody.LinearVelocity * dt;
                IntegrateOrientation(transform, rigidBody, pCollider, dt);
                SetOriginFromCenter(transform, rigidBody, *pCollider, center);
            }
            continue;
        }

        transform.Position += rigidBody.LinearVelocity * dt;
        IntegrateOrientation(transform, rigidBody, scene.TryGetComponent<ColliderComponent>(entity.GetIndex()), dt);
    }
}

// Broad Phase候補から有限形状同士のContact Manifoldを生成します。
// Planeは無限形状でTreeに載せないため、後半でSphere/Box/Capsuleとの組み合わせを別途処理します。
// ----------------------------------------------------------------------------------
// Broad Phase で見つかったコライダーの組み合わせから、新しい接触マニホールドを生成します。
void PhysicsWorld::DetectCollisions(Scene& scene)
{
    RAVEN_PROFILE_SCOPE("Physics.DetectCollisions");
    // ------------------------------------------------------------
    // 前フレーム接触を退避し、今フレーム結果を作り直します。
    // 後段のRestorePersistentContactsでWarm Start再利用先として参照します。
    // ------------------------------------------------------------
    // 前フレーム接触を退避し、Warm Start用の参照元として保持します。
    m_PreviousManifolds = std::move(m_Manifolds);
    m_Manifolds.clear();

    // BroadPhase PairはこのPhysics Step内だけ必要な一時データです。
    // STLAllocatorAdapter経由でPhysics専用FrameAllocatorから確保し、通常heapへの
    // 毎step allocationを避けます。Debug表示用m_LastPairsだけはBroadPhase側で永続vectorへコピーします。
    FrameVector<BroadPhasePair> pairs{ STLAllocatorAdapter<BroadPhasePair>(m_FrameAllocator) };
    {
        Diagnostics::ProfiledTraceScope trace("Physics.DetectCollisions.BroadPhase", Diagnostics::DiagnosticCategory::Physics);
        m_BroadPhase.ComputePairs(scene, pairs);
    }
    CPUProfiler::Get().AddCounter("Physics.Collision.BroadPhasePairs", static_cast<double>(pairs.size()));
    Diagnostics::RecordCounter("Physics.Collision.BroadPhasePairs", static_cast<double>(pairs.size()), Diagnostics::DiagnosticCategory::Physics);
    std::uint64_t validNarrowPhasePairs = 0;

    // Broad Phase で抽出された候補ペアだけを調べ、実際に接触が起きるかを判定します。
    // ------------------------------------------------------------------------------
    // Broad Phaseが抽出した有限形状の候補だけをNarrow Phaseへ渡します。
    {
        Diagnostics::ProfiledTraceScope trace("Physics.DetectCollisions.FiniteNarrowPhase", Diagnostics::DiagnosticCategory::Physics);
        for (const auto& pair : pairs)
        {
            if (!scene.IsEntityAlive(pair.A) || !scene.IsEntityAlive(pair.B))
            {
                continue;
            }

            auto* transformA = scene.TryGetComponent<TransformComponent>(pair.A.GetIndex());
            auto* transformB = scene.TryGetComponent<TransformComponent>(pair.B.GetIndex());
            auto* colliderA = scene.TryGetComponent<ColliderComponent>(pair.A.GetIndex());
            auto* colliderB = scene.TryGetComponent<ColliderComponent>(pair.B.GetIndex());

            if (!transformA || !transformB || !colliderA || !colliderB)
            {
                continue;
            }

            ContactManifold manifold{};
            bool generated = false;
            ++validNarrowPhasePairs;

            // 形状組み合わせごとに専用Narrow Phaseへ振り分けます。
            if (colliderA->Type == ColliderType::Sphere
                && colliderB->Type == ColliderType::Sphere)
            {
                generated = GenerateSphereSphereManifold(
                    pair.A, *transformA, *colliderA,
                    pair.B, *transformB, *colliderB,
                    manifold);
            }
            else if (colliderA->Type == ColliderType::Sphere
                && colliderB->Type == ColliderType::Box)
            {
                generated = GenerateSphereBoxManifold(
                    pair.A, *transformA, *colliderA,
                    pair.B, *transformB, *colliderB,
                    manifold);
            }
            else if (colliderA->Type == ColliderType::Box
                && colliderB->Type == ColliderType::Sphere)
            {
                generated = GenerateSphereBoxManifold(
                    pair.B, *transformB, *colliderB,
                    pair.A, *transformA, *colliderA,
                    manifold);
            }
            else if (colliderA->Type == ColliderType::Box
                && colliderB->Type == ColliderType::Box)
            {
                generated = GenerateBoxBoxManifold(
                    pair.A, *transformA, *colliderA,
                    pair.B, *transformB, *colliderB,
                    manifold);
            }
            else if (colliderA->Type == ColliderType::Sphere
                && colliderB->Type == ColliderType::Capsule)
            {
                generated = GenerateSphereCapsuleManifold(
                    pair.A, *transformA, *colliderA,
                    pair.B, *transformB, *colliderB,
                    manifold);
            }
            else if (colliderA->Type == ColliderType::Capsule
                && colliderB->Type == ColliderType::Sphere)
            {
                generated = GenerateSphereCapsuleManifold(
                    pair.B, *transformB, *colliderB,
                    pair.A, *transformA, *colliderA,
                    manifold);
            }
            else if (colliderA->Type == ColliderType::Capsule
                && colliderB->Type == ColliderType::Capsule)
            {
                generated = GenerateCapsuleCapsuleManifold(
                    pair.A, *transformA, *colliderA,
                    pair.B, *transformB, *colliderB,
                    manifold);
            }
            else if (colliderA->Type == ColliderType::Capsule
                && colliderB->Type == ColliderType::Box)
            {
                generated = GenerateCapsuleBoxManifold(
                    pair.A, *transformA, *colliderA,
                    pair.B, *transformB, *colliderB,
                    manifold);
            }
            else if (colliderA->Type == ColliderType::Box
                && colliderB->Type == ColliderType::Capsule)
            {
                generated = GenerateCapsuleBoxManifold(
                    pair.B, *transformB, *colliderB,
                    pair.A, *transformA, *colliderA,
                    manifold);
            }
            else if (colliderA->Type == ColliderType::Capsule
                && colliderB->Type == ColliderType::StaticMesh)
            {
                // RigidBody接触もCharacter CapsuleCastと同じBVH候補抽出を利用します。
                // BVH利用不能時は関数内部で従来の全Triangle走査へfallbackします。
                generated = GenerateCapsuleStaticMeshBVHManifold(
                    pair.A, *transformA, *colliderA,
                    pair.B, *transformB, *colliderB,
                    manifold);
            }
            else if (colliderA->Type == ColliderType::StaticMesh
                && colliderB->Type == ColliderType::Capsule)
            {
                // ManifoldのA->B法線規約をCapsule起点へ統一するため、pair順序とは逆でも
                // CapsuleをA、StaticMeshをBとして専用Narrow Phaseへ渡します。
                generated = GenerateCapsuleStaticMeshBVHManifold(
                    pair.B, *transformB, *colliderB,
                    pair.A, *transformA, *colliderA,
                    manifold);
            }

            if (generated)
            {
                m_Manifolds.push_back(manifold);
            }
        }
    }

    // 有効な両Colliderを確認したPair数です。実接触数とは区別し、発行はループ外で行います。
    Diagnostics::RecordCounter("Physics.Collision.FiniteNarrowPhase.ValidPairs",
        static_cast<double>(validNarrowPhasePairs), Diagnostics::DiagnosticCategory::Physics);

    // Planeは無限形状なので通常のBroad Phase Treeには登録しません。
    // Sphere / Box / Capsuleとの組み合わせをここで別途処理します。
    // -----------------------------------------------------------------------------
    // Plane は通常の Broad Phase では扱わないため、別途有限形状との組み合わせを確認します。
    {
        Diagnostics::ProfiledTraceScope trace("Physics.DetectCollisions.PlaneNarrowPhase", Diagnostics::DiagnosticCategory::Physics);

        // PlaneはTree外ですが、形状ごとに全Colliderを探し直す必要はありません。
        // Step中にECS構造を変更する処理は呼ばないため、Componentへの非所有参照は
        // このScope内で有効です。FrameVectorを破棄してからStep末尾でArenaをResetします。
        // Scene Viewの列挙順を保存し、従来のshape -> planeという接触生成順を維持します。
        struct PlaneReference
        {
            Entity EntityValue;
            const TransformComponent* Transform;
            const ColliderComponent* Collider;
        };
        FrameVector<PlaneReference> planes{ STLAllocatorAdapter<PlaneReference>(m_FrameAllocator) };
        uint64_t colliderCount = 0u;
        uint64_t planePairTests = 0u;
        {
            RAVEN_PROFILE_SCOPE("Physics.DetectCollisions.CollectPlanes");
            for (auto [entity, transform, collider] : scene.View<TransformComponent, ColliderComponent>())
            {
                ++colliderCount;
                if (collider.Type == ColliderType::Plane)
                {
                    planes.push_back({ entity, &transform, &collider });
                }
            }
        }

        // PlaneがないSceneでは有限形状の再走査も不要です。
        if (planes.empty() == false)
        {
            for (auto [shapeEntity, shapeTransform, shapeCollider]
                : scene.View<TransformComponent, ColliderComponent>())
            {
                if (shapeCollider.Type != ColliderType::Sphere
                    && shapeCollider.Type != ColliderType::Box
                    && shapeCollider.Type != ColliderType::Capsule)
                {
                    continue;
                }

                for (const PlaneReference& plane : planes)
                {
                    // 外側は有限形状、一覧内はPlaneだけなので同一Entity同士にはなりません。
                    const Entity planeEntity = plane.EntityValue;
                    const TransformComponent& planeTransform = *plane.Transform;
                    const ColliderComponent& planeCollider = *plane.Collider;
                    ++planePairTests;

                    ContactManifold manifold{};
                    bool generated = false;

                    if (shapeCollider.Type == ColliderType::Sphere)
                    {
                        generated = GenerateSpherePlaneManifold(
                            shapeEntity, shapeTransform, shapeCollider,
                            planeEntity, planeTransform, planeCollider,
                            manifold);
                    }
                    else if (shapeCollider.Type == ColliderType::Box)
                    {
                        generated = GenerateBoxPlaneManifold(
                            shapeEntity, shapeTransform, shapeCollider,
                            planeEntity, planeTransform, planeCollider,
                            manifold);
                    }
                    else if (shapeCollider.Type == ColliderType::Capsule)
                    {
                        generated = GenerateCapsulePlaneManifold(
                            shapeEntity, shapeTransform, shapeCollider,
                            planeEntity, planeTransform, planeCollider,
                            manifold);
                    }

                    if (generated)
                    {
                        m_Manifolds.push_back(manifold);
                    }
                }
            }
        }
        CPUProfiler& profiler = CPUProfiler::Get();
        // 規模はStepごとの値なのでcatch-up時はAverage、実判定の総仕事量は
        // PlanePairTestsのSumで確認します。Timer/Profiler登録は内側のループに置きません。
        profiler.AddCounter("Physics.Collision.ColliderCount", static_cast<double>(colliderCount));
        profiler.AddCounter("Physics.Collision.PlaneCount", static_cast<double>(planes.size()));
        profiler.AddCounter("Physics.Collision.PlanePairTests", static_cast<double>(planePairTests));
        Diagnostics::RecordCounter("Physics.Collision.PlanePairTests", static_cast<double>(planePairTests), Diagnostics::DiagnosticCategory::Physics);
    }

    // SDFはworld-spaceの静的Fieldです。SphereのOffsetは従来と同じworld軸契約を用います。
    for (auto [boundaryEntity, boundaryTransform, boundary]
        : scene.View<TransformComponent, StaticSDFColliderComponent>())
    {
        const auto* boundaryBody = scene.TryGetComponent<RigidBodyComponent>(boundaryEntity.GetIndex());
        if (boundary.Boundary == nullptr || (boundaryBody != nullptr && boundaryBody->Type != BodyType::Static))
        {
            continue;
        }
        for (auto [sphereEntity, transform, collider, body]
            : scene.View<TransformComponent, ColliderComponent, RigidBodyComponent>())
        {
            if (sphereEntity == boundaryEntity || collider.Type != ColliderType::Sphere ||
                body.Type != BodyType::Dynamic || collider.Radius <= 0.0f)
            {
                continue;
            }
            SDFSphereContact contact{};
            if (GenerateSDFSphereContact(*boundary.Boundary, transform.Position + collider.Offset, collider.Radius, contact))
            {
                // ContactSolverの法線規約はSphere Aから境界 Bへ向く方向です。
                m_Manifolds.push_back(MakeContactManifold({sphereEntity, boundaryEntity,
                    contact.SurfacePosition, -contact.OutwardNormal, contact.Penetration,
                    std::min(std::max(collider.Restitution, 0.0f), std::max(boundary.Restitution, 0.0f)),
                    std::sqrt(std::max(collider.StaticFriction, 0.0f) * std::max(boundary.StaticFriction, 0.0f)),
                    std::sqrt(std::max(collider.DynamicFriction, 0.0f) * std::max(boundary.DynamicFriction, 0.0f)),
                    collider.IsTrigger}));
            }
        }
    }

    if (m_CenterOfMassBodies.empty() == false)
    {
        const auto isBlocked = [this, &scene](Entity entity)
        {
            const auto* pBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
            if (pBody != nullptr)
            {
                return pBody->IsCenterOfMassBlocked();
            }
            return std::any_of(m_CenterOfMassBodies.begin(), m_CenterOfMassBodies.end(),
                [entity](const auto& entry) { return entry.m_IsActive && entry.m_Entity == entity.GetHandle(); });
        };
        std::erase_if(m_Manifolds, [&isBlocked](const ContactManifold& manifold)
        {
            return isBlocked(manifold.A) || isBlocked(manifold.B);
        });
    }
    RestorePersistentContacts(scene);

    m_SolverDebugStatistics.ManifoldCount = static_cast<uint32_t>(m_Manifolds.size());
    for (const auto& manifold : m_Manifolds)
    {
        m_SolverDebugStatistics.ContactPointCount += static_cast<uint32_t>(manifold.PointCount);

        for (std::size_t i = 0; i < manifold.PointCount; ++i)
        {
            m_SolverDebugStatistics.MaxPenetration = std::max(
                m_SolverDebugStatistics.MaxPenetration,
                std::max(manifold.Points[i].Penetration, 0.0f));
        }
    }
}

// 前フレームの接触点を再利用して、同じ幾何形状の接触を滑らかに継続できるようにします。
// これにより、ソルバーの安定性が上がり、接触の揺れが抑えられます。
// ----------------------------------------------------------------------
// 前フレームの接触点を再利用して、同じ幾何形状の接触を滑らかに継続します。
// Feature ID -> Local Anchor -> World Positionの順に対応付けを試みます。
void PhysicsWorld::RestorePersistentContacts(Scene& scene)
{
    RAVEN_PROFILE_SCOPE("Physics.RestorePersistentContacts");
    constexpr float WorldDistanceSq = 0.05f * 0.05f;
    constexpr float LocalAnchorDistanceSq = 0.075f * 0.075f;
    constexpr float NormalThreshold = 0.9f;

    for (auto& current : m_Manifolds)
    {
        if (current.IsTrigger || current.PointCount == 0)
        {
            continue;
        }

        const ContactManifold* previous = nullptr;
        bool sameOrder = true;

        // 前フレームの接触点と現在の接触点を対応付け、同じ接触として再利用できるかを確認します。
        for (const auto& candidate : m_PreviousManifolds)
        {
            if (candidate.IsTrigger
                || candidate.PointCount == 0
                || !IsSamePair(current, candidate))
            {
                continue;
            }

            const bool same = current.A == candidate.A && current.B == candidate.B;
            const math::Vec3 previousNormal = same ? candidate.Normal : -candidate.Normal;

            // 法線が大きく変化した接触は同じContactとして再利用しません。
            if (math::Vec3::Dot(
                    current.Normal.Normalized(),
                    previousNormal.Normalized()) >= NormalThreshold)
            {
                previous = &candidate;
                sameOrder = same;
                break;
            }
        }

        if (!previous)
        {
            continue;
        }

        ++m_SolverDebugStatistics.PersistentManifoldCount;

        auto* transformA = scene.TryGetComponent<TransformComponent>(current.A.GetIndex());
        auto* transformB = scene.TryGetComponent<TransformComponent>(current.B.GetIndex());
        auto* bodyA = scene.TryGetComponent<RigidBodyComponent>(current.A.GetIndex());
        auto* bodyB = scene.TryGetComponent<RigidBodyComponent>(current.B.GetIndex());

        bool used[ContactManifold::MaxContactPointCount]{};

        for (std::size_t i = 0; i < current.PointCount; ++i)
        {
            std::size_t best = ContactManifold::MaxContactPointCount;
            float bestScore = std::numeric_limits<float>::max();

            const math::Vec3 currentLocalA = transformA
                ? ContactLocalAnchor(*transformA, bodyA, current.Points[i].Position)
                : math::Vec3{};
            const math::Vec3 currentLocalB = transformB
                ? ContactLocalAnchor(*transformB, bodyB, current.Points[i].Position)
                : math::Vec3{};

            for (std::size_t j = 0; j < previous->PointCount; ++j)
            {
                if (used[j])
                {
                    continue;
                }

                const ContactPoint& old = previous->Points[j];
                float score = std::numeric_limits<float>::max();

                // まずは接触特徴 ID が一致するものを優先し、回転しても Warm Start が維持されるようにします。
                // --------------------------------------------------------------------------------------------
                // 1. Feature ID一致を最優先します。
                if (FeatureMatches(current.Points[i].Feature, old.Feature, sameOrder))
                {
                    score = 0.0f;
                }

                // 接触特徴 ID が一致しない場合は、ローカルアンカーの近さで候補を探します。
                // ---------------------------------------------------------------------------------------------
                // 2. Feature IDで決まらなければLocal Anchorの近さを使います。
                if (score == std::numeric_limits<float>::max()
                    && old.PositionAnchorsInitialized
                    && transformA
                    && transformB)
                {
                    const math::Vec3 oldA = sameOrder ? old.LocalAnchorA : old.LocalAnchorB;
                    const math::Vec3 oldB = sameOrder ? old.LocalAnchorB : old.LocalAnchorA;
                    const float distanceA = (currentLocalA - oldA).LengthSq();
                    const float distanceB = (currentLocalB - oldB).LengthSq();

                    if (distanceA <= LocalAnchorDistanceSq
                        && distanceB <= LocalAnchorDistanceSq)
                    {
                        score = 1.0f + distanceA + distanceB;
                    }
                }

                // それでも見つからない場合は、ワールド空間上の接触点の距離で最後の判定を行います。
                // -----------------------------------------------------------------------------------------------
                // 3. 最後のfallbackとしてWorld接触点距離を使います。
                if (score == std::numeric_limits<float>::max())
                {
                    const float distance =
                        (current.Points[i].Position - old.Position).LengthSq();
                    if (distance <= WorldDistanceSq)
                    {
                        score = 2.0f + distance;
                    }
                }

                // scoreが小さいほど同一接触の確度が高いという単純序列で選択します。

                if (score < bestScore)
                {
                    bestScore = score;
                    best = j;
                }
            }

            if (best == ContactManifold::MaxContactPointCount)
            {
                continue;
            }

            used[best] = true;
            // ほぼ同じ接触であれば、前フレームのインパルスを初期値として引き継ぎます。
            // -------------------------------------------------------------------------
            // 同じ接触と判断できた場合、前フレームImpulseを引き継いでWarm Startします。
            const ContactPoint& source = previous->Points[best];
            ContactPoint& destination = current.Points[i];
            destination.AccumulatedNormalImpulse = source.AccumulatedNormalImpulse;
            // A/B交換ではBへ加えるWorld摩擦Impulseを一度だけ反転します。
            // 接線とスカラーを両方反転すると元の方向へ戻ってしまいます。
            destination.AccumulatedTangentImpulse = source.AccumulatedTangentImpulse;
            destination.CachedTangent = sameOrder
                ? source.CachedTangent
                : -source.CachedTangent;

            ++m_SolverDebugStatistics.PersistentContactPointCount;
        }
    }
}

// フィルタを省略したRayCastは、現在の主用途であるMouse Picking向けに
// Dynamic Bodyのみ・Plane除外のデフォルト設定を使用します。
bool PhysicsWorld::RayCast(
    Scene& scene,
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    PhysicsRayCastHit& outHit)
{
    return RayCast(
        scene,
        origin,
        direction,
        maxFraction,
        PhysicsRayCastFilter{},
        outHit);
}

// シーン内をRayCastし、Filterを通過した候補の中から最も近い実形状へのHitを返します。
//
// 重要:
// Filterは最短Hit決定後ではなく「候補ごとの実形状RayCast前」に適用します。
// したがって手前のFloor/Static Shapeを除外しても、その奥にあるDynamic Bodyの探索を
// 継続できます。
bool PhysicsWorld::RayCast(
    Scene& scene,
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const PhysicsRayCastFilter& filter,
    PhysicsRayCastHit& outHit)
{
    if (scene.EvaluateWorldTransforms() == false)
    {
        return false;
    }
    if (maxFraction < 0.0f || direction.LengthSq() <= 1.0e-12f)
    {
        return false;
    }

    bool hit = false;
    float closest = maxFraction;
    PhysicsRayCastHit result{};

    // Broad Phase側RayCastはFat AABB候補のみ返すため、ここで実形状に対する最終判定を行います。
    m_BroadPhase.RayCast(
        scene,
        origin,
        direction,
        maxFraction,
        [&](Entity entity, uint32_t, float, const math::Vec3&, float current) -> float
        {
            auto* transform = scene.TryGetComponent<TransformComponent>(entity.GetIndex());
            auto* collider = scene.TryGetComponent<ColliderComponent>(entity.GetIndex());
            if (!transform || !collider || collider->Type == ColliderType::Plane)
            {
                return current;
            }

            // ---------------------------------------------------------------
            // Query Filterは実形状RayCastより先に適用します。
            // 除外Entityが手前に存在してもclosestを縮めないため、奥の候補を探索できます。
            // ---------------------------------------------------------------
            if (!PassesRayCastFilter(scene, entity, *collider, filter))
            {
                return current;
            }

            float fraction = 0.0f;
            math::Vec3 normal{};
            if (!RayCastCollider(
                origin,
                direction,
                current,
                *transform,
                *collider,
                fraction,
                normal))
            {
                return current;
            }

            if (!hit || fraction < closest)
            {
                hit = true;
                closest = fraction;
                result.HitEntity = entity;
                result.Fraction = fraction;
                result.Point = origin + direction * fraction;
                result.Normal = normal;
            }

            return closest;
        });

    // Planeは無限形状なのでTreeに載せず、全Planeを別途評価します。
    // IncludePlanes=falseなら、このループでは1つも交差判定しません。
    if (filter.IncludePlanes)
    {
        for (auto [entity, transform, collider]
            : scene.View<TransformComponent, ColliderComponent>())
        {
            if (collider.Type != ColliderType::Plane
                || !PassesRayCastFilter(scene, entity, collider, filter))
            {
                continue;
            }

            float fraction = 0.0f;
            math::Vec3 normal{};
            if (RayCastPlane(
                    origin,
                    direction,
                    closest,
                    transform,
                    collider,
                    fraction,
                    normal)
                && (!hit || fraction < closest))
            {
                hit = true;
                closest = fraction;
                result.HitEntity = entity;
                result.Fraction = fraction;
                result.Point = origin + direction * fraction;
                result.Normal = normal;
            }
        }
    }

    if (hit)
    {
        outHit = result;
    }

    return hit;
}

// 指定した AABB と重なっているコライダーを持つエンティティをすべて収集します。
// -----------------------------------------------------------------------------
// 指定AABBと重なるColliderをBroad Phase候補から収集します。
void PhysicsWorld::QueryAABB(
    Scene& scene,
    const AABB& queryBounds,
    std::vector<Entity>& outEntities)
{
    outEntities.clear();
    if (scene.EvaluateWorldTransforms() == false)
    {
        return;
    }
    if (!queryBounds.IsValid())
    {
        return;
    }

    m_BroadPhase.QueryAABB(
        scene,
        queryBounds,
        [&](Entity entity, uint32_t) -> bool
        {
            auto* transform = scene.TryGetComponent<TransformComponent>(entity.GetIndex());
            auto* collider = scene.TryGetComponent<ColliderComponent>(entity.GetIndex());
            if (!transform || !collider)
            {
                return true;
            }

            AABB bounds{};
            // AABB と重なっているコライダーだけを結果に追加します。
            if (ComputeColliderAABB(*transform, *collider, bounds)
                && bounds.Overlaps(queryBounds))
            {
                outEntities.push_back(entity);
            }

            return true;
        });
}

// 有効な接触制約を解き、結果として得られたインパルスをデバッグ統計に反映します。
// -----------------------------------------------------------------------------
// 有効なContact Manifoldを解き、Solver統計を更新します。
void PhysicsWorld::SolveCollisions(Scene& scene, float dt)
{
    Diagnostics::ProfiledTraceScope trace("Physics.SolveCollisions", Diagnostics::DiagnosticCategory::Physics);
    if (m_SolverSettings.EnableWarmStart)
    {
        // Warm Start が有効な場合、前フレームのインパルスを持つ接触だけを数えます。
        for (const auto& manifold : m_Manifolds)
        {
            for (std::size_t i = 0; i < manifold.PointCount; ++i)
            {
                if (!manifold.IsTrigger
                    && (manifold.Points[i].AccumulatedNormalImpulse > 0.0f
                        || std::abs(manifold.Points[i].AccumulatedTangentImpulse) > 1.0e-8f))
                {
                    ++m_SolverDebugStatistics.WarmStartedConstraintCount;
                }
            }
        }
    }

    // Solver内部で最小1反復に丸めるため、表示値も同じ基準へ揃えます。
    // ----------------------------------------------------------------------------
    // Solver内部と同じく最低1回は反復する前提で統計値を記録します。
    m_SolverDebugStatistics.VelocityIterations =
        std::max(m_SolverSettings.VelocityIterations, 1u);

    // 実際の接触制約解決を実行し、結果のインパルスをデバッグ統計に反映します。
    SolveContactManifolds(scene, m_Manifolds, dt, m_SolverSettings);
    UpdateSolverDebugStatisticsAfterSolve();
}

void PhysicsWorld::SetJointVelocityConstraint(const JointVelocityConstraint& constraint)
{
    for (auto& current : m_JointVelocityConstraints)
    {
        if (current.Parent == constraint.Parent && current.Child == constraint.Child)
        {
            current = constraint;
            return;
        }
    }
    m_JointVelocityConstraints.push_back(constraint);
}

void PhysicsWorld::RemoveJointVelocityConstraintsForEntity(Entity entity)
{
    std::erase_if(m_JointVelocityConstraints, [&](const JointVelocityConstraint& constraint)
        { return constraint.Parent == entity || constraint.Child == entity; });
}

// 接触を解いた後、関節と接触の速度を同じ姿勢で解き直します。
void PhysicsWorld::SolveJoints(Scene& scene, float dt)
{
    if (m_JointVelocityConstraints.empty())
    {
        return;
    }
    RAVEN_PROFILE_SCOPE("Physics.SolveJoints");
    // 登録元が解除せずにEntityを破棄した場合も、再利用されたIndexを古い関節で動かさない。
    std::erase_if(m_JointVelocityConstraints, [&](const JointVelocityConstraint& constraint)
        { return scene.IsEntityAlive(constraint.Parent) == false || scene.IsEntityAlive(constraint.Child) == false; });
    SolveJointVelocities(scene, *this, m_JointVelocityConstraints, m_Manifolds, m_SolverSettings, dt);
    UpdateSolverDebugStatisticsAfterSolve();
}

// ソルバーの結果をデバッグしやすい統計情報としてまとめます。
// --------------------------------------------------------------------------------
// Solver後の最大Impulseをデバッグ統計へ反映します。
void PhysicsWorld::UpdateSolverDebugStatisticsAfterSolve()
{
    // 解法後のインパルス分布を走査し、フレーム内ピーク値を保持します。
    // 収束悪化時はこれらの値が急上昇するため、チューニング指標として使えます。
    for (const auto& manifold : m_Manifolds)
    {
        for (std::size_t i = 0; i < manifold.PointCount; ++i)
        {
            const ContactPoint& point = manifold.Points[i];

            m_SolverDebugStatistics.MaxNormalImpulse = std::max(
                m_SolverDebugStatistics.MaxNormalImpulse,
                std::max(point.AccumulatedNormalImpulse, 0.0f));
            m_SolverDebugStatistics.MaxFrictionImpulse = std::max(
                m_SolverDebugStatistics.MaxFrictionImpulse,
                std::abs(point.AccumulatedTangentImpulse));
        }
    }
}

// 設定された閾値まで静止した剛体を睡眠状態に移行させます。
// ---------------------------------------------------------------------------------
// 設定された閾値まで静止したDynamic BodyをSleepingへ移行します。
void PhysicsWorld::UpdateSleeping(Scene& scene, float dt)
{
    RAVEN_PROFILE_SCOPE("Physics.UpdateSleeping");
    for (auto [entity, rigidBody] : scene.View<RigidBodyComponent>())
    {
        static_cast<void>(entity);

        if (rigidBody.Type != BodyType::Dynamic || rigidBody.IsCenterOfMassBlocked())
        {
            continue;
        }

        if (!rigidBody.AllowSleep)
        {
            WakeRigidBody(rigidBody);
            continue;
        }

        if (rigidBody.IsSleeping)
        {
            rigidBody.LinearVelocity = {};
            rigidBody.AngularVelocity = {};
            continue;
        }

        const float linearThreshold = std::max(rigidBody.SleepThreshold, 0.0f);
        const float angularThreshold = std::max(rigidBody.AngularSleepThreshold, 0.0f);

        // 速度が十分に小さければ睡眠候補と見なし、しきい値を超えたら実際に睡眠状態へ移行します。
        if (rigidBody.LinearVelocity.LengthSq() <= linearThreshold * linearThreshold
            && rigidBody.AngularVelocity.LengthSq() <= angularThreshold * angularThreshold)
        {
            rigidBody.SleepTimer += dt;

            const float threshold = std::max(rigidBody.SleepTimeThreshold, 0.0f);
            if (rigidBody.SleepTimer >= threshold)
            {
                rigidBody.IsSleeping = true;
                rigidBody.LinearVelocity = {};
                rigidBody.AngularVelocity = {};
                rigidBody.SleepTimer = threshold;
            }
        }
        else
        {
            rigidBody.SleepTimer = 0.0f;
        }
    }
}

// 1ステップの終わりに、蓄積済みの Force / Torque をクリアして二重加算を防ぎます。
// -------------------------------------------------------------------------------
// Force/Torqueは1step分だけ蓄積するためStep末尾でクリアします。
void PhysicsWorld::ClearForces(Scene& scene)
{
    RAVEN_PROFILE_SCOPE("Physics.ClearForces");
    for (auto [entity, rigidBody] : scene.View<RigidBodyComponent>())
    {
        static_cast<void>(entity);
        rigidBody.Force = {};
        rigidBody.Torque = {};
    }
}

// 動的剛体に Force を加え、即座に反応するように起床させます。
// -------------------------------------------------------------------------------
// Dynamic剛体へForceを追加し、Sleeping中なら起床させます。
void PhysicsWorld::AddForce(Scene& scene, Entity entity, const math::Vec3& force)
{
    if (!scene.IsEntityAlive(entity))
    {
        return;
    }

    auto* rigidBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
    if (!rigidBody
        || rigidBody->Type != BodyType::Dynamic
        || rigidBody->InverseMass <= 0.0f)
    {
        return;
    }

    if ((UsesShapeCenter(rigidBody) || rigidBody->IsCenterOfMassBlocked())
        && (IsCenterOfMassBodyAvailable(scene, entity, rigidBody) == false
            || IsFiniteCenterOfMassVector(force) == false))
    {
        return;
    }
    WakeRigidBody(*rigidBody);
    // Forceは1step分を蓄積し、Step末尾のClearForcesで必ずリセットされます。
    rigidBody->Force += force;
}

// 速度へ即時的に Impulse を与え、必要に応じて起床させます。
// --------------------------------------------------------------------------------
// ImpulseをDynamic剛体のLinearVelocityへ即時反映します。
void PhysicsWorld::AddImpulse(Scene& scene, Entity entity, const math::Vec3& impulse)
{
    if (!scene.IsEntityAlive(entity))
    {
        return;
    }

    auto* rigidBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
    if (!rigidBody
        || rigidBody->Type != BodyType::Dynamic
        || rigidBody->InverseMass <= 0.0f)
    {
        return;
    }

    if ((UsesShapeCenter(rigidBody) || rigidBody->IsCenterOfMassBlocked())
        && (IsCenterOfMassBodyAvailable(scene, entity, rigidBody) == false
            || IsFiniteCenterOfMassVector(impulse) == false))
    {
        return;
    }
    WakeRigidBody(*rigidBody);
    // Impulseは即時速度へ反映され、次の制約解法に直接影響します。
    rigidBody->LinearVelocity += impulse * rigidBody->InverseMass;
}

// 睡眠中の動的剛体でも、すぐに起床させます。
// -------------------------------------------------------------------------------
// Dynamic剛体を明示的に起床させます。
void PhysicsWorld::WakeUp(Scene& scene, Entity entity)
{
    if (!scene.IsEntityAlive(entity))
    {
        return;
    }

    auto* rigidBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
    if (rigidBody && rigidBody->Type == BodyType::Dynamic)
    {
        WakeRigidBody(*rigidBody);
    }
}

// 1フレーム分の物理シミュレーションをまとめて進めます。
// 力の適用、移動、衝突検出、接触解決、睡眠更新の順で処理します。
// -------------------------------------------------------------------------------
// 1固定step分のPhysics処理を進めます。
// 元の処理順序を維持し、今回の修正では変更していません。
void PhysicsWorld::Step(Scene& scene, float dt)
{
    Diagnostics::ProfiledTraceScope trace("PhysicsStep", Diagnostics::DiagnosticCategory::Physics);
    if (dt <= 0.0f || m_IsStepping
        || (m_CenterOfMassBodies.empty() == false && &scene.GetPhysicsWorld() != this))
    {
        return;
    }

    // 単独Step入口でも親→子を確定してからCollider/Forceへ渡します。
    if (scene.EvaluateWorldTransforms() == false)
    {
        CPUProfiler::Get().AddCounter("Physics.Transform.SynchronizationFailures", 1.0);
        return;
    }
    ValidateCenterOfMassBodies(scene);
    for (auto [entity, transform, body] : scene.View<TransformComponent, RigidBodyComponent>())
    {
        if (UsesShapeCenter(&body)
            && (body.m_CenterOfMass.m_pScene != &scene || body.m_CenterOfMass.m_Entity != entity.GetHandle()))
        {
            body.m_CenterOfMass.m_IsBlocked = true;
            InvalidateCenterOfMassContacts(entity);
            CPUProfiler::Get().AddCounter("Physics.CenterOfMass.InvalidBody", 1.0);
        }
        if (body.Type == BodyType::Kinematic && body.IsCenterOfMassBlocked() == false)
        {
            // Kinematic入力は毎Step Gameplay/Animationが所有します。前StepのQuaternionで上書きしません。
            body.Orientation = PhysicsOrientationFromEuler(transform.Rotation);
            body.OrientationInitialized = true;
        }
    }

    m_IsStepping = true;
    struct StepScope
    {
        bool& m_IsStepping;
        ~StepScope() { m_IsStepping = false; }
    };
    const StepScope stepScope{ m_IsStepping };
    m_SolverDebugStatistics.Reset();

    // 1) Force/Torque反映
    // 2) Damping適用
    // 3) Collision Detection
    // 4) Contact Solver
    // 5) 登録済みの関節と接触の速度を連立して解く
    // 6) Position/Orientation積分
    // 7) Sleeping更新
    // 8) Force/Torqueクリア
    ApplyForces(scene, dt);
    IntegrateVelocities(scene, dt);
    DetectCollisions(scene);
    SolveCollisions(scene, dt);
    SolveJoints(scene, dt);
    IntegratePositions(scene, dt);
    UpdateSleeping(scene, dt);
    ClearForces(scene);

    // SolverのWorld出力からLocalを更新し、Coupling/Queryが読む子Colliderも同じ姿勢へ揃えます。
    if (scene.EvaluateWorldTransforms() == false)
    {
        CPUProfiler::Get().AddCounter("Physics.Transform.SynchronizationFailures", 1.0);
    }

    // ========================================================================
    // Physics Frame Allocator Statistics / Reset
    // ========================================================================
    // DetectCollisions()内のFrameVectorはここへ到達する前に破棄済みです。
    // そのためResetFrame()で一時Arenaを先頭へ戻しても、以降参照されるPairはありません。
    // Debug Overlay用のBroadPhase Snapshotは通常vectorへコピー済みなので影響を受けません。
    m_FrameAllocatorStatistics.LastFrameUsedMemory = m_FrameAllocator.GetUsedMemory();
    m_FrameAllocatorStatistics.PeakUsedMemory = m_FrameAllocator.GetPeakUsedMemory();
    m_FrameAllocatorStatistics.LastFrameAllocationCount = m_FrameAllocator.GetAllocationCount();

    // StatisticsPanelの既存CPU Counter集計をそのまま利用できるよう、byte数とallocation回数を登録します。
    // Hot loop内ではなくstep末尾で1回だけ登録するため、Profiler自身による測定汚染を最小限に抑えます。
    CPUProfiler::Get().AddCounter(
        "Physics.FrameAllocator.UsedBytes",
        static_cast<double>(m_FrameAllocatorStatistics.LastFrameUsedMemory));
    CPUProfiler::Get().AddCounter(
        "Physics.FrameAllocator.PeakBytes",
        static_cast<double>(m_FrameAllocatorStatistics.PeakUsedMemory));
    CPUProfiler::Get().AddCounter(
        "Physics.FrameAllocator.AllocationCount",
        static_cast<double>(m_FrameAllocatorStatistics.LastFrameAllocationCount));

    CPUProfiler::Get().AddCounter("Physics.Collision.Manifolds",
        static_cast<double>(m_SolverDebugStatistics.ManifoldCount));
    // M2の試験導入はStep末尾の集計値だけとし、衝突Hot loopへ発行処理を持ち込みません。
    Diagnostics::RecordCounter("Physics.Collision.Manifolds",
        static_cast<double>(m_SolverDebugStatistics.ManifoldCount), Diagnostics::DiagnosticCategory::Physics);
    CPUProfiler::Get().AddCounter("Physics.Collision.ContactPoints",
        static_cast<double>(m_SolverDebugStatistics.ContactPointCount));
    Diagnostics::RecordCounter("Physics.Collision.ContactPoints", m_SolverDebugStatistics.ContactPointCount,
        Diagnostics::DiagnosticCategory::Physics);
    Diagnostics::RecordCounter("Physics.Solver.WarmStartedConstraints", m_SolverDebugStatistics.WarmStartedConstraintCount,
        Diagnostics::DiagnosticCategory::Physics);
    Diagnostics::RecordCounter("Physics.Solver.VelocityIterations", m_SolverDebugStatistics.VelocityIterations,
        Diagnostics::DiagnosticCategory::Physics);

    m_FrameAllocator.ResetFrame();
}

} // namespace ph
} // namespace Raven
