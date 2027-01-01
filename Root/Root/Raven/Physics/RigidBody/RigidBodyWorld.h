#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <unordered_set>
#include <vector>

#include "Raven/Math/MathQuatanion.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Collision/Geometry/ShapeGeometry.h"
#include "Raven/Physics/Collision/ProxyBroadPhase.h"
#include "Raven/Physics/Field/GravityField.h"
#include "Raven/Physics/RigidBody/ContactConstraint.h"
#include "Raven/Physics/RigidBody/ContactConstraintSolver.h"
#include "Raven/Physics/RigidBody/JointConstraintSolver.h"
#include "Raven/Physics/RigidBody/RigidBodyHandle.h"
#include "Raven/Physics/RigidBody/RigidBodyKernel.h"
#include "Raven/Physics/RigidBody/RigidBodyMesh.h"
#include "Raven/Physics/RigidBody/RigidBodySleep.h"

namespace Raven::ph
{

// 既定値はSceneのColliderComponentと同じです。組の反発係数は小さい方、摩擦係数は幾何平均を使います。
struct RigidBodyMaterial
{
    float Restitution = 0.2f;
    float StaticFriction = 0.6f;
    float DynamicFriction = 0.4f;
};

// ============================================================================
// RigidBodyDescription
// ============================================================================
// 剛体の作成内容です。単位はSI、角度はRadian、速度はワールド座標です。
struct RigidBodyDescription
{
    // PositionとEuler角（Rx * Ry * Rz）は姿勢の原点です。ScaleはStaticMeshだけが使います。
    ShapePose Pose{};
    RigidBodyShape Shape{};

    // Plane専用です。Normalは長さを問わず、作成時に正規化します。Poseの回転は平面へ働きません。
    math::Vec3 PlaneNormal{ 0.0f, 1.0f, 0.0f };
    float PlaneOffset = 0.0f;

    // StaticMesh専用です。
    std::shared_ptr<const RigidBodyMesh> pMesh;

    RigidBodyMaterial Material{};
    // trueなら接触を報告し、力は働きません。
    bool IsTrigger = false;
    ProxyFilter Filter{};

    // PlaneとStaticMeshはStaticだけを指定できます。MassはDynamicだけが使います。
    BodyType Type = BodyType::Dynamic;
    float Mass = 1.0f;
    CenterOfMassMode CenterMode = CenterOfMassMode::LegacyOrigin;

    // LinearVelocityは質量中心の速度です。Staticの速度は0でなければなりません。
    math::Vec3 LinearVelocity{};
    math::Vec3 AngularVelocity{};
    float LinearDamping = 0.01f;
    float AngularDamping = 0.01f;
    bool UseGravity = true;

    // 接触や関節でつながる剛体は、全員が静止した場合だけ一緒にSleepし、誰かが起きれば一緒に起きます。
    bool AllowSleep = true;
    float SleepThreshold = 0.01f;
    float AngularSleepThreshold = 0.01f;
    float SleepTimeThreshold = 0.5f;

    // 利用側の番号です。解釈せずに返します。
    std::uint64_t UserValue = 0;
};

// 関節の作成内容です。Frame.TwistAxisLocalは長さを問わず、作成時に正規化します。
struct RigidBodyJointDescription
{
    RigidBodyId Parent{};
    RigidBodyId Child{};
    JointConstraintFrame Frame{};
    // falseなら、この2つの剛体を互いに衝突させません。
    bool CollideConnected = false;
};

// 検出した接触です。法線はAからBへ向きます。
struct RigidBodyContact : ContactConstraintData
{
    RigidBodyId A{};
    RigidBodyId B{};
};

// 作成時に決まる形状と材質です。PlaneとStaticMeshの向きや頂点は含みません。
struct RigidBodyColliderState
{
    RigidBodyShape Shape{};
    RigidBodyMaterial Material{};
    bool IsTrigger = false;
    CenterOfMassMode CenterMode = CenterOfMassMode::LegacyOrigin;
};

struct RigidBodyWorldSettings
{
    ContactSolverSettings ContactSolver{};
    // 積分後に関節のアンカーのずれを戻す反復回数です。0なら戻しません。
    std::uint32_t JointPositionIterations = 4;
};

enum class RigidBodyStepResult
{
    Completed,
    // dtが正の有限値ではありません。
    InvalidTimeStep,
    // 重力場などからStep中に再び呼ばれました。
    Reentrant,
    // 計算結果が有限値になりませんでした。
    NonFiniteState
};

struct RigidBodyQueryFilter
{
    std::uint32_t LayerMask = std::numeric_limits<std::uint32_t>::max();
    bool IncludeStatic = true;
    bool IncludeKinematic = true;
    bool IncludeDynamic = true;
    bool IncludeTriggers = true;
    // RayCastだけが使います。
    bool IncludePlanes = true;
};

struct RigidBodyRayHit
{
    RigidBodyId Body{};
    math::Vec3 Point{};
    math::Vec3 Normal{};
    // Point = origin + direction * Fraction です。
    float Fraction = 0.0f;
};

// ============================================================================
// RigidBodyWorld
// ============================================================================
// SceneやEntityを使わずに、剛体・形状・衝突候補・接触・関節を所有して時間を進めます。
// 計算はSceneのPhysicsWorldと同じ関数を使います。SceneのPhysicsWorldはComponentを正本とするため、
// このWorldの値とは同期しません。
//
// 共通の約束:
//   - 変更する関数は、無効なID、非有限値、対象外の種別、Step中の呼び出しに対してfalseか無効なIDを返し、
//     何も変更しません。
//   - 1つのWorldを複数のThreadから同時に使えません。別々のWorldは別々のThreadで使えます。
//   - 同じ呼び出しの順序と同じ入力からは、同じビルドでは同じ結果になります。
//
// 未対応: SDFとの衝突、Capsuleの掃引、接地Query、Dynamic / KinematicのMesh、StaticMeshとCapsule以外の接触、
// 保存と復元。
class RigidBodyWorld
{
public:
    RigidBodyWorld();
    ~RigidBodyWorld();

    // IDがWorldを指すため、複製と移動は許可しません。
    RigidBodyWorld(const RigidBodyWorld&) = delete;
    RigidBodyWorld& operator=(const RigidBodyWorld&) = delete;

    // ------------------------------------------------------------------------
    // 剛体の作成と破棄
    // ------------------------------------------------------------------------

    static bool IsValidDescription(const RigidBodyDescription& description);

    // 内容が無効なら、無効なIDを返します。
    RigidBodyId CreateBody(const RigidBodyDescription& description);

    // つながる関節、衝突の除外設定、接触も取り除きます。触れていた剛体と関節の相手は起こします。
    bool DestroyBody(RigidBodyId id);

    // すべての剛体と関節を破棄し、時刻を0へ戻します。重力と設定は残します。以前のIDは無効のままです。
    bool Clear();

    bool IsAlive(RigidBodyId id) const;
    std::size_t GetBodyCount() const { return m_BodyCount; }

    // ------------------------------------------------------------------------
    // 時間の更新
    // ------------------------------------------------------------------------
    // Completed以外では、剛体、接触、蓄積した力、時刻はいずれも呼ぶ前のままです。
    // 重力場やメモリ確保が例外を投げた場合も同じ状態へ戻してから、その例外を伝えます。
    RigidBodyStepResult Step(float dt);

    std::uint64_t GetStepCount() const { return m_StepCount; }
    double GetSimulatedTime() const { return m_SimulatedTime; }

    // 一様な重力です。SetGravityField()の設定を置き換えます。
    bool SetGravity(const math::Vec3& acceleration);
    // 位置で変わる重力です。Step中に剛体の数だけ呼びます。nullptrは設定できません。
    bool SetGravityField(std::shared_ptr<const GravityField> pField);

    bool SetSettings(const RigidBodyWorldSettings& settings);
    const RigidBodyWorldSettings& GetSettings() const { return m_Settings; }

    // ------------------------------------------------------------------------
    // 力と状態の変更
    // ------------------------------------------------------------------------
    // 力とトルクは次のStepで1回だけ働きます。力積はすぐに速度へ反映します。
    // いずれもDynamicだけが対象で、Sleep中の剛体を起こします。

    bool AddForce(RigidBodyId id, const math::Vec3& force);
    bool AddTorque(RigidBodyId id, const math::Vec3& torque);
    bool AddImpulse(RigidBodyId id, const math::Vec3& impulse);
    bool AddImpulseAtPoint(RigidBodyId id, const math::Vec3& impulse, const math::Vec3& worldPoint);
    bool AddAngularImpulse(RigidBodyId id, const math::Vec3& angularImpulse);

    // DynamicとKinematicの速度を変えます。Kinematicは、この速度で位置と姿勢を進めます。
    bool SetVelocity(RigidBodyId id, const math::Vec3& linear, const math::Vec3& angular);

    // 位置と姿勢（Euler角）を置き換えます。速度は変えません。移動前に触れていた剛体を起こします。
    bool SetPose(RigidBodyId id, const math::Vec3& position, const math::Vec3& rotation);

    // Dynamicだけが対象です。
    bool WakeUp(RigidBodyId id);

    // ------------------------------------------------------------------------
    // 衝突の除外と関節
    // ------------------------------------------------------------------------

    bool AddIgnorePair(RigidBodyId a, RigidBodyId b);
    bool RemoveIgnorePair(RigidBodyId a, RigidBodyId b);
    // 関節による除外は含みません。
    bool IsPairIgnored(RigidBodyId a, RigidBodyId b) const;

    // 2つの異なる剛体の少なくとも一方がDynamicで、アンカーと可動域が有限である必要があります。
    // 可動域は SwingLimit >= 0、TwistMin <= TwistMax です。無効なら無効なIDを返します。
    RigidBodyJointId CreateJoint(const RigidBodyJointDescription& description);
    bool DestroyJoint(RigidBodyJointId id);
    bool IsAlive(RigidBodyJointId id) const;
    std::size_t GetJointCount() const { return m_JointCount; }

    // ------------------------------------------------------------------------
    // 状態の取得
    // ------------------------------------------------------------------------
    // 無効なIDではfalseを返し、引数を変更しません。Step中に重力場から呼ぶと、計算途中の値を返します。

    bool TryGetState(RigidBodyId id, RigidBodyState& outState) const;
    bool TryGetPose(RigidBodyId id, ShapePose& outPose) const;
    bool TryGetCenterOfMass(RigidBodyId id, math::Vec3& outCenter) const;
    bool TryGetUserValue(RigidBodyId id, std::uint64_t& outValue) const;
    bool TryGetCollider(RigidBodyId id, RigidBodyColliderState& outCollider) const;

    // 登録中の剛体のIDを、番号の小さい順にoutBodiesへ入れ直します。
    void GetBodies(std::vector<RigidBodyId>& outBodies) const;

    // 指定した位置の重力加速度です。位置で変わる重力場では、その場所の値を返します。
    math::Vec3 EvaluateGravity(const math::Vec3& worldPosition) const;

    // 最後に完了したStepの接触です。Triggerの重なりも含みます。Static同士の重なりは検出しません。
    // 参照は、次に変更する関数を呼ぶまで有効です。
    const std::vector<RigidBodyContact>& GetContacts() const { return m_Contacts; }

    // ------------------------------------------------------------------------
    // Query
    // ------------------------------------------------------------------------

    // 最も手前の形状を返します。当たらない場合と入力が無効な場合はfalseで、outHitを変更しません。
    // directionの正規化は不要です。maxFractionは0以上の有限値です。
    bool RayCast(
        const math::Vec3& origin,
        const math::Vec3& direction,
        float maxFraction,
        const RigidBodyQueryFilter& filter,
        RigidBodyRayHit& outHit) const;

    // 形状を包むAABBがboundsと重なる剛体を返します。Planeは含みません。
    void QueryAABB(
        const AABB& bounds,
        const RigidBodyQueryFilter& filter,
        std::vector<RigidBodyId>& outBodies) const;

    // 保持している領域のおよその大きさです。Meshと重力場は含みません。
    std::size_t GetAllocatedBytes() const;

private:
    struct Body
    {
        std::uint32_t Generation = 1;
        bool IsAlive = false;
        bool IsTrigger = false;
        CenterOfMassMode CenterMode = CenterOfMassMode::LegacyOrigin;
        // Planeは無限に広がるため、衝突候補の木へ登録せずInvalidのままにします。
        ProxyId Proxy{};
        ProxyFilter Filter{};
        ShapePose Pose{};
        RigidBodyState State{};
        RigidBodyShape Shape{};
        math::Vec3 PlaneNormal{};
        float PlaneOffset = 0.0f;
        std::shared_ptr<const RigidBodyMesh> pMesh;
        RigidBodyMaterial Material{};
        math::Vec3 BoundsCenter{};
        std::uint64_t UserValue = 0;
    };

    struct Joint
    {
        std::uint32_t Generation = 1;
        bool IsAlive = false;
        bool CollideConnected = false;
        std::uint32_t Parent = 0;
        std::uint32_t Child = 0;
        JointConstraintFrame Frame{};
    };

    // Stepが失敗したときに戻す、1つの剛体の値です。
    struct BodyBackup
    {
        math::Vec3 Position{};
        math::Vec3 Rotation{};
        RigidBodyState State{};
    };

    // Stepの間だけ使う領域です。毎回の確保を避けるために保持します。
    struct StepScratch
    {
        std::vector<BodyBackup> Backup;
        std::vector<RigidBodyContact> Contacts;
        std::vector<ContactConstraint> Constraints;
        std::vector<ContactConstraint> JointContacts;
        std::unordered_set<ProxyPairKey, ProxyPairKeyHasher> EmittedPairs;
        std::vector<std::uint32_t> TriangleCandidates;
        std::vector<JointBody> JointBodies;
        std::vector<std::uint32_t> JointBodySlots;
        std::vector<std::uint32_t> SlotToJointBody;
        std::vector<JointConstraint> JointConstraints;
        std::vector<StaticSupport> Supports;
        std::vector<std::uint32_t> SupportSlots;
        std::vector<AABB> Bounds;
        RigidBodySleepIslands SleepIslands;
    };

    // IDがこのWorldの登録中の剛体を指す場合だけ参照を返します。
    const Body* FindBody(RigidBodyId id) const;
    // さらに、Step中でない場合だけ参照を返します。
    Body* FindEditableBody(RigidBodyId id);
    Body* FindEditableDynamic(RigidBodyId id);
    RigidBodyId MakeBodyId(std::uint32_t slot) const;
    std::uint64_t GetBodyValue(std::uint32_t slot) const;

    static RigidBodyView MakeView(Body& body);
    static bool TryComputeBounds(const Body& body, AABB& outBounds);
    static bool TryBuildBodyPlane(const Body& body, PlaneGeometry& outPlane);

    // 速度と姿勢が有限なら値を確定し、起こします。
    static bool CommitState(Body& body, const RigidBodyState& state);
    void WakeConnectedBodies(std::uint32_t slot);
    void WakeAllBodies();
    void EraseContacts(std::uint32_t slot);
    void ReleaseBody(std::uint32_t slot);
    void ReleaseJoint(std::uint32_t index);
    bool IsPairExcluded(std::uint32_t slotA, std::uint32_t slotB) const;

    void DetectContacts();
    // 接触を調べ、あれば材質を合成してm_Scratch.Contactsへ加えます。
    void AddContact(std::uint32_t slotA, std::uint32_t slotB, const ContactGeometry& geometry);
    bool GenerateFiniteContact(const Body& bodyA, const Body& bodyB, ContactGeometry& outContact);
    void WakeTouchedBodies();
    void SolveContacts(float dt);
    void SolveJoints(float dt);
    std::uint32_t AddJointBody(std::uint32_t slot);
    bool ComputeFinalBounds();
    void UpdateProxies();
    void RestoreBackup();

    static bool PassesFilter(const Body& body, const RigidBodyQueryFilter& filter);
    bool RayCastBody(
        const Body& body,
        const math::Vec3& origin,
        const math::Vec3& direction,
        float maxFraction,
        std::vector<std::uint32_t>& candidates,
        float& outFraction,
        math::Vec3& outNormal) const;

private:
    std::uint64_t m_WorldId = 0;
    bool m_IsStepping = false;
    std::uint64_t m_StepCount = 0;
    double m_SimulatedTime = 0.0;
    std::shared_ptr<const GravityField> m_pGravity;
    RigidBodyWorldSettings m_Settings{};

    std::vector<Body> m_Bodies;
    std::vector<std::uint32_t> m_FreeBodies;
    std::size_t m_BodyCount = 0;
    // Planeの番号です。接触の順序を作成順によらず番号順にするため、小さい順に保ちます。
    std::vector<std::uint32_t> m_Planes;

    std::vector<Joint> m_Joints;
    std::vector<std::uint32_t> m_FreeJoints;
    std::size_t m_JointCount = 0;

    ProxyBroadPhase m_BroadPhase;
    std::unordered_set<ProxyPairKey, ProxyPairKeyHasher> m_IgnorePairs;
    std::unordered_set<ProxyPairKey, ProxyPairKeyHasher> m_JointIgnorePairs;
    std::vector<RigidBodyContact> m_Contacts;
    StepScratch m_Scratch;
};

} // namespace Raven::ph
