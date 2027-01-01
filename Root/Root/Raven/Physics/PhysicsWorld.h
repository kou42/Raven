#pragma once

#include <cstdint>
#include <vector>

#include "Raven/Core/Memory/FrameAllocator.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Contact.h"
#include "Raven/Physics/Collision/BroadPhase.h"
#include "Raven/Physics/Field/GravityField.h"
#include "Raven/Physics/RigidBody/RigidBodySleep.h"
#include "Raven/Physics/Solver/ContactSolver.h"
#include "Raven/Physics/Solver/JointVelocitySolver.h"
#include "Raven/Scene/Components.h"

namespace Raven
{
class Entity;
class Scene;

namespace ph
{

struct PhysicsRayCastHit
{
    // RayCastで最終的に採用された最短ヒット情報です。
    // Fractionは origin + direction * Fraction で交点を再構築できます。
    Entity HitEntity{};
    math::Vec3 Point{};
    math::Vec3 Normal{};
    float Fraction = 0.0f;
};

// ============================================================================
// RayCast Query Filter
// ============================================================================
// RayCastの「どのBody/Shapeを候補にするか」を呼び出し側から指定します。
//
// 重要:
// フィルタは「最短Hitを求めた後」に適用するのではなく、各候補を実形状判定する前に
// 適用します。これにより、例えば床Planeを除外したMouse Pickingで、床の奥にある
// Dynamic Sphere/Boxまで正しく探索できます。
//
// 現在のデフォルトはMouse Pickingで最もよく使う設定に合わせ、
// Dynamic Bodyのみ・Plane除外です。全Colliderを対象にしたい用途では All() を使えます。
struct PhysicsRayCastFilter
{
    bool IncludeStatic = false;
    bool IncludeKinematic = false;
    bool IncludeDynamic = true;
    bool IncludePlanes = false;

    static PhysicsRayCastFilter All()
    {
        PhysicsRayCastFilter filter{};
        filter.IncludeStatic = true;
        filter.IncludeKinematic = true;
        filter.IncludeDynamic = true;
        filter.IncludePlanes = true;
        return filter;
    }
};

// ============================================================================
// Ground Query
// ============================================================================
// Character Controller / Ragdoll復帰などが「この位置の直下に歩行可能な床があるか」を
// PhysicsWorldへ問い合わせるための結果です。
//
// Ground QueryはShape固有の接触解決をCharacter側へ持ち出さず、PhysicsWorldのRayCastを
// 再利用して床面のPoint / Normal / Entityを返します。DistanceはQuery開始点からHitまでの
// 下向き距離で、direction=(0,-1,0)を単位ベクトルとしているためRayCast Fractionと一致します。
struct PhysicsGroundQueryHit
{
    Entity HitEntity{};
    math::Vec3 Point{};
    math::Vec3 Normal{ 0.0f, 1.0f, 0.0f };
    float Distance = 0.0f;
};

struct PhysicsGroundQuerySettings
{
    // Query開始点から下方向へ調べる最大距離です。
    float MaxDistance = 1.0f;

    // Walkableとみなす最大斜面角度[rad]です。0なら水平面のみ、PI/2に近いほど急斜面を許可します。
    float MaxSlopeRadians = 0.872664626f; // 50 degrees

    // Characterの足場として通常利用するStatic / Kinematic / Planeを既定対象にします。
    // Dynamic Body上を歩かせたい場合だけIncludeDynamicを明示的に有効化します。
    bool IncludeStatic = true;
    bool IncludeKinematic = true;
    bool IncludeDynamic = false;
    bool IncludePlanes = true;
};

// ============================================================================
// Capsule Shape Cast
// ============================================================================
// Kinematic Characterなど、直立Capsuleを任意方向へ移動したとき最初に触れるColliderを返します。
// PositionはCharacter Controllerと同じ「Capsule最下端の足元位置」を契約とします。
// Capsule中心は Position + WorldUp * (HalfLength + Radius) から内部で構築します。
struct PhysicsCapsuleCastHit
{
    Entity HitEntity{};
    math::Vec3 Position{}; // Hit時点のCapsule足元位置
    math::Vec3 Point{};    // 接触点
    math::Vec3 Normal{};   // 障害物表面からCapsule側を向く法線
    float Fraction = 0.0f; // start + displacement * Fraction
};

struct PhysicsCapsuleCastSettings
{
    float Radius = 0.35f;
    float HalfLength = 0.55f;

    // 実Capsuleより僅かに太くCastし、移動後にColliderへ数値誤差で食い込むことを防ぎます。
    float SkinWidth = 0.02f;

    // 高速移動時のトンネリングを避けるため、移動区間をRadius基準で分割してOverlapを探索します。
    // 最初のOverlap区間を見つけた後は二分探索でTime Of Impactを絞り込みます。
    uint32_t MaxSubsteps = 64u;
    uint32_t BinarySearchIterations = 10u;

    bool IncludeStatic = true;
    bool IncludeKinematic = true;
    bool IncludeDynamic = false;
    bool IncludePlanes = true;
    bool IncludeTriggers = false;
};

struct PhysicsSolverDebugStatistics
{
    // Manifold/Point数はNarrow Phaseの接触量を示します。
    uint32_t ManifoldCount = 0;
    uint32_t ContactPointCount = 0;
    // Persistent系は前フレーム接触の再利用率を示し、値が高いほど安定傾向です。
    uint32_t PersistentManifoldCount = 0;
    uint32_t PersistentContactPointCount = 0;
    // Warm Started制約数は初期インパルス再利用の対象数です。
    uint32_t WarmStartedConstraintCount = 0;
    // 実際に走った反復回数（下限1）を記録します。
    uint32_t VelocityIterations = 0;
    // 収束状態の目安として最大貫通/最大法線インパルス/最大摩擦インパルスを保持します。
    float MaxPenetration = 0.0f;
    float MaxNormalImpulse = 0.0f;
    float MaxFrictionImpulse = 0.0f;

    void Reset() { *this = PhysicsSolverDebugStatistics{}; }
};

// ============================================================================
// Physics Frame Allocator Statistics
// ============================================================================
// Physics Step内だけで使用する一時Arenaの使用量を観測するための統計です。
// LastFrame系はReset前の値、PeakUsedMemoryは起動後のHigh Water Markとして扱い、
// Arena容量を感覚ではなく実測値から調整するために使用します。
struct PhysicsFrameAllocatorStatistics
{
    std::size_t Capacity = 0;
    std::size_t LastFrameUsedMemory = 0;
    std::size_t PeakUsedMemory = 0;
    std::size_t LastFrameAllocationCount = 0;
};

class PhysicsWorld
{
public:
    // PhysicsWorldがPhysics専用FrameAllocatorのBacking Memoryを所有します。
    // FrameAllocatorから得た一時データはResetFrame()を跨いで保持してはいけません。
    PhysicsWorld()
        : m_FrameAllocator(PhysicsFrameAllocatorCapacity)
    {
        m_FrameAllocatorStatistics.Capacity = m_FrameAllocator.GetCapacity();
    }

    // 固定ステップシミュレーション本体。呼び出し側は一定dtで更新する想定です。
    // SetGravity()/GetGravity()は既存互換APIとして維持し、保存先はUniformGravityFieldが所有します。
    void SetGravity(const math::Vec3& gravity);
    const math::Vec3& GetGravity() const;
    const UniformGravityField& GetGravityField() const { return m_GravityField; }
    void Step(Scene& scene, float fixedDeltaTime);

    void SetSolverSettings(const ContactSolverSettings& settings) { m_SolverSettings = settings; }
    ContactSolverSettings& GetSolverSettings() { return m_SolverSettings; }
    const ContactSolverSettings& GetSolverSettings() const { return m_SolverSettings; }
    const PhysicsSolverDebugStatistics& GetSolverDebugStatistics() const { return m_SolverDebugStatistics; }
    const PhysicsFrameAllocatorStatistics& GetFrameAllocatorStatistics() const { return m_FrameAllocatorStatistics; }

    // ========================================================================
    // Collision Ignore Pair API
    // ========================================================================
    // Jointで接続されたBodyなど、特定のEntity同士だけ衝突させないためのAPIです。
    // Layer/Maskのようなカテゴリ単位ではなく、インスタンス単位の除外に使用します。
    // BroadPhase内部ではEntityのGenerationを含むHandle値で管理するため、
    // Entity Indexが再利用されても古い除外設定が新Entityへ漏れません。
    void AddIgnoreCollisionPair(Entity a, Entity b) { m_BroadPhase.AddIgnorePair(a, b); }
    void RemoveIgnoreCollisionPair(Entity a, Entity b) { m_BroadPhase.RemoveIgnorePair(a, b); }
    void RemoveIgnoreCollisionPairsForEntity(Entity entity) { m_BroadPhase.RemoveIgnorePairsForEntity(entity); }
    bool IsCollisionPairIgnored(Entity a, Entity b) const { return m_BroadPhase.IsPairIgnored(a, b); }
    void ClearIgnoreCollisionPairs() { m_BroadPhase.ClearIgnorePairs(); }

    // ========================================================================
    // Joint Velocity Constraint API
    // ========================================================================
    // 登録した関節は、位置積分の直前に接触と一緒に速度を解きます。登録がなければ従来の処理のままです。
    // 同じ親子の組は上書きします。Entityは値で保持し、破棄済みの組は次のStepで取り除きます。
    void SetJointVelocityConstraint(const JointVelocityConstraint& constraint);
    void RemoveJointVelocityConstraintsForEntity(Entity entity);
    const std::vector<JointVelocityConstraint>& GetJointVelocityConstraints() const { return m_JointVelocityConstraints; }

    // ========================================================================
    // 剛体制御用API
    // ========================================================================
    // Force / Torque は次の Step まで蓄積され、Impulse は呼び出した瞬間に速度へ反映されます。
    void AddForce(Scene& scene, Entity entity, const math::Vec3& force);
    void AddImpulse(Scene& scene, Entity entity, const math::Vec3& impulse);
    void AddTorque(Scene& scene, Entity entity, const math::Vec3& torque);
    // 親子の両方を検証した後に反対向きのトルクを蓄積します。
    bool AddTorquePair(Scene& scene, Entity parent, Entity child, const math::Vec3& childTorque);

    // worldPoint はワールド座標です。重心から外れた位置に Impulse を与えると、
    // r × J による角 Impulse も同時に発生します。
    void AddImpulseAtPoint(Scene& scene, Entity entity, const math::Vec3& impulse,
        const math::Vec3& worldPoint);
    // 並進速度を変えず、重心まわりの角Impulse [N·m·s] だけを加えます。適用できる剛体の条件はAddImpulseAtPointと同じです。
    void AddAngularImpulse(Scene& scene, Entity entity, const math::Vec3& angularImpulse);

    void SetLinearVelocity(Scene& scene, Entity entity, const math::Vec3& velocity);
    math::Vec3 GetLinearVelocity(const Scene& scene, Entity entity) const;
    Entity CreateCenterOfMassBody(Scene& scene, const TransformComponent& transform,
        const RigidBodyComponent& body, const ColliderComponent& collider);
    CenterOfMassChangeResult SetCenterOfMassMode(Scene& scene, Entity entity, CenterOfMassMode mode);
    bool IsCenterOfMassBodyAvailable(const Scene& scene, Entity entity, const RigidBodyComponent* pBody) const;

    void Teleport(Scene& scene, Entity entity, const math::Vec3& position);
    void MovePosition(Scene& scene, Entity entity, const math::Vec3& position);
    void WakeUp(Scene& scene, Entity entity);

    // デフォルトRayCastはDynamic Bodyのみ・Plane除外です。
    // Mouse Pickingでは床などに探索を遮られず、奥のDynamic Colliderを選択できます。
    bool RayCast(Scene& scene, const math::Vec3& origin, const math::Vec3& direction,
        float maxFraction, PhysicsRayCastHit& outHit);

    // 用途ごとにBody種別 / Plane有無を明示したい場合はこちらを使用します。
    // フィルタは候補選択前に適用されるため、除外Shapeが手前にあっても探索を継続します。
    bool RayCast(Scene& scene, const math::Vec3& origin, const math::Vec3& direction,
        float maxFraction, const PhysicsRayCastFilter& filter, PhysicsRayCastHit& outHit);

    // Character / Ragdoll復帰共通の床検索です。
    // Query OriginからWorld -YへRayCastし、MaxSlopeRadians以内の上向き面だけをWalkable Groundとして返します。
    // 現段階はFoot PointからのGround Probeを目的としたRayベース実装で、今後Capsule Sweepへ
    // 内部実装を置換しても呼び出し側APIを変えない境界として用意しています。
    bool GroundQuery(
        Scene& scene,
        const math::Vec3& origin,
        const PhysicsGroundQuerySettings& settings,
        PhysicsGroundQueryHit& outHit);

    // Characterの壁衝突・Slide用Shape Castです。
    // startFootPositionからdisplacementだけ直立CapsuleをSweepし、進行方向を実際に塞ぐ最初の面を返します。
    // 床へ接しているだけの面など、displacementと法線が離れる/平行な接触はBlocking Hitにしません。
    bool CapsuleCast(
        Scene& scene,
        const math::Vec3& startFootPosition,
        const math::Vec3& displacement,
        const PhysicsCapsuleCastSettings& settings,
        PhysicsCapsuleCastHit& outHit);

    // QueryAABBはBroadPhase候補を使いつつ、実AABB重なりで最終フィルタします。
    void QueryAABB(Scene& scene, const AABB& queryBounds, std::vector<Entity>& outEntities);

    const std::vector<ContactManifold>& GetContactManifolds() const { return m_Manifolds; }
    const BroadPhase& GetBroadPhase() const { return m_BroadPhase; }
    const std::vector<BroadPhasePair>& GetBroadPhasePairs() const { return m_BroadPhase.GetLastPairs(); }

private:
    // SceneSnapshotが使う状態の写しです。Step間で保持する値を追加した場合は、写しの対象にするか確認してください。
    friend class PhysicsWorldState;

    // Step内部フェーズ。順序を変えると挙動が変わるため責務を分離しています。
    struct CenterOfMassEnrollment
    {
        EntityHandle m_Entity;
        bool m_IsActive = false;
        ColliderComponent m_Collider;
        float m_Mass = 0.0f;
        float m_InverseMass = 0.0f;
    };
    std::vector<CenterOfMassEnrollment> m_CenterOfMassBodies;
    bool m_IsStepping = false;

    void InvalidateCenterOfMassContacts(Scene& scene, Entity entity);
    void ValidateCenterOfMassBodies(Scene& scene);
    void ApplyForces(Scene& scene, float dt);
    void IntegrateVelocities(Scene& scene, float dt);
    void IntegratePositions(Scene& scene, float dt);
    void DetectCollisions(Scene& scene);
    void RestorePersistentContacts(Scene& scene);
    void SolveCollisions(Scene& scene, float dt);
    void SolveJoints(Scene& scene, float dt);
    void UpdateSolverDebugStatisticsAfterSolve();
    void WakeTouchedBodies(Scene& scene);
    void UpdateSleeping(float dt);
    void ClearForces(Scene& scene);

private:
    // BroadPhase PairなどPhysics Step内だけ生存する一時データ用Arenaです。
    // 初期値は256 KiBとし、GetFrameAllocatorStatistics()のPeakを見て後から調整します。
    static constexpr std::size_t PhysicsFrameAllocatorCapacity = 256u * 1024u;

    // 重力加速度の所有者をFieldへ一本化し、RigidBody側はEvaluate()の結果だけを積分します。
    // Uniformという具体実装を適用側へ漏らさないことで、位置依存Fieldへの拡張余地を維持します。
    UniformGravityField m_GravityField{};
    BroadPhase m_BroadPhase;
    ContactSolverSettings m_SolverSettings{};
    PhysicsSolverDebugStatistics m_SolverDebugStatistics{};
    FrameAllocator m_FrameAllocator;
    PhysicsFrameAllocatorStatistics m_FrameAllocatorStatistics{};
    std::vector<ContactManifold> m_Manifolds;
    std::vector<ContactManifold> m_PreviousManifolds;
    std::vector<JointVelocityConstraint> m_JointVelocityConstraints;
    // Step内だけで使うSleepの組です。毎Stepの確保を避けるために保持します。
    RigidBodySleepIslands m_SleepIslands;
    // 重力を変えた後、次のStepの最初にSleep中の剛体を起こします。
    bool m_ShouldWakeAllBodies = false;
};

} // namespace ph
} // namespace Raven
