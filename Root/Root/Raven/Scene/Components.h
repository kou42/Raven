// Raven/Scene/Components.h
#pragma once

#include <memory>
#include <string>

#include "Raven/Math/Math.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/MathQuatanion.h"
#include "Raven/Physics/CenterOfMassIntegration.h"
#include "Raven/Physics/RigidBody/RigidBodyShape.h"
#include "Raven/Physics/RigidBody/RigidBodyState.h"
#include "Raven/Scene/SceneCamera.h"
#include "Raven/Scene/Entity.h"

namespace Raven
{

class Mesh;
class MeshGeometry;
class Material;
class MeshDeformationInstance;
class Animator;
class AnimatorStateMachine;
class SceneSnapshot;

struct TagComponent
{
    std::string Tag = "Entity";
};

// 親HandleはIndexだけでなくGenerationも保持し、Index再利用時の誤接続を防ぎます。
// LocalTransformComponentが無いEntityは従来のWorld-spaceを維持し、親子伝播を明示的に有効化します。
struct RelationshipComponent
{
    EntityHandle Parent = InvalidEntityHandle;
};

struct TransformComponent
{
    math::Vec3 Position{ 0.0f, 0.0f, 0.0f };
    math::Vec3 Rotation{ 0.0f, 0.0f, 0.0f };
    math::Vec3 Scale{ 1.0f, 1.0f, 1.0f };

    math::Mat4 GetTransform() const;
};

// 明示的なLocal authoring。TransformComponentは従来どおりWorld-spaceの互換窓口です。
// Local有効EntityのWorld値はSceneTransformSystemが評価し、直接World編集も次回評価でLocalへ変換します。
// Dynamic BodyではWorldが正規入力です。親移動ではWorldを維持しLocalを逆算します。
// DynamicのLocal変更はSetLocalTransformで明示し、直接編集は競合として拒否します。
struct LocalTransformComponent
{
    TransformComponent Value;
};

enum class ReparentTransformMode
{
    KeepWorld,
    KeepLocal
};

// ============================================================================
// CameraComponent
// ============================================================================
// Scene内のEntityをRuntime Cameraとして扱うためのComponentです。
//
// CameraのProjection設定はSceneCameraが保持し、位置・回転は同じEntityの
// TransformComponentを正規データとして利用します。CameraComponent側にPosition/Rotationを
// 重複保持しないことで、Entity TransformとCamera Transformの同期漏れを防ぎます。
//
// Primaryは「Game ViewでどのCameraを利用するか」をSceneが選択するための候補フラグです。
// 現段階ではフラグだけを保持し、実際のPrimary Camera探索・選択は次工程でScene側へ実装します。
struct CameraComponent
{
    SceneCamera Camera;
    bool Primary = true;
};

struct MeshRendererComponent
{
    std::shared_ptr<Mesh> Mesh = nullptr;
    std::shared_ptr<Material> Material = nullptr;

    bool IsValid() const
    {
        return Mesh && Material;
    }
};

// ============================================================================
// MeshDeformationComponent
// ============================================================================
// Entityが「変形可能なMesh」を持つことだけをScene/ECSへ公開するComponentです。
// Scene側はWave / Skeletal / Morph / SoftBodyなどの具体型を知りません。
// 具体的な変形アルゴリズムとMeshの組はMeshDeformationInstanceへ隠し、
// MeshDeformationSystemがInstance::Update()を呼ぶ構成にします。
//
// shared_ptrを使う理由:
// Instance内部ではDeformerをunique ownershipします。一方ComponentはStorage内で移動・再配置
// され得るため、Component自体は軽量な共有Handleとして所有権の境界を分離します。
struct MeshDeformationComponent
{
    std::shared_ptr<MeshDeformationInstance> Instance = nullptr;
    bool Enabled = true;

    bool IsValid() const
    {
        return Instance != nullptr;
    }
};

// ============================================================================
// AnimatorComponent
// ============================================================================
// EntityがAnimation再生状態を持つことだけをScene/ECSへ公開するComponentです。
// 実際のCurrentTime / Loop / Speed / Pose評価はAnimatorが担当し、
// AnimationSystemが再生を評価し、SceneAnimationSystemが結果をTransformComponentへ反映します。
//
// MeshDeformationComponentと同じくComponent自体は軽量なHandleに留めます。
// 同じAnimationClipを複数Animatorが共有しても、再生時刻はAnimatorごとに独立します。
struct AnimatorComponent
{
    std::shared_ptr<Animator> Instance = nullptr;

    // StateMachineは任意です。単一ClipをAnimator::Play()する既存Entityではnullptrのまま使えます。
    // Characterなど複数Stateを持つEntityだけ設定し、SceneAnimationSystemがAnimationSystem経由でStateMachine::Update()を
    // Animator::Update()の代わりに呼びます。StateMachineはAnimator参照を保持するため、
    // Component側で両方を所有してAnimatorのLifetimeを保証します。
    std::shared_ptr<AnimatorStateMachine> StateMachine = nullptr;

    bool Enabled = true;

    bool IsValid() const
    {
        return Instance != nullptr;
    }
};

// ============================================================================
// RigidBodyComponent
// ============================================================================
// 剛体の「状態データ」だけを保持するComponentです。
// 実際の計算はPhysicsWorldが担当します。
//
// BodyTypeの役割
// ---------------------------------------------------------------------------
// Dynamic
//   重力・外力・衝突によって動く通常の物理Bodyです。
//   PhysicsWorldの計算結果をTransformへ書き込みます。
//
// Static
//   床や壁など、物理演算中に動かないBodyです。
//   質量・慣性は無限大として扱います。
//
// Kinematic
//   ゲームロジック側が位置または速度を指定するBodyです。
//   外力・衝突Impulseでは動かしません。
//
// Local opt-inのRigidBodyは親Worldと自身Worldが正の一様Scaleで表せる場合だけ対応します。
// 非一様/反射Scaleを暗黙にColliderや慣性へ適用せず、Scene Transform APIで拒否します。
// Sceneの親子関係はJoint拘束ではなく、DynamicのWorld速度/姿勢を親座標へ変換しません。
namespace ph
{
class PhysicsWorld;
}

// 状態の値と質量・種別の設定はph::RigidBodyStateが持ち、Sceneを使わない計算へそのまま渡せます。
// ここでは、Entityへの登録を前提とする重心モードの実行時状態だけを加えます。
struct RigidBodyComponent : ph::RigidBodyState
{
    ph::CenterOfMassMode GetCenterOfMassMode() const { return m_CenterOfMass.m_Mode; }
    bool IsCenterOfMassBlocked() const { return m_CenterOfMass.m_IsBlocked; }

private:
    friend class ph::PhysicsWorld;
    // 通常のコピーでは引き継がない重心モードの状態を、同じSceneの同じEntityへだけ戻します。
    friend class SceneSnapshot;

    // ECS内の移動では登録状態を維持し、コピー/Undoでは実行時opt-inを転写しない。
    struct CenterOfMassRuntimeState
    {
        CenterOfMassRuntimeState() = default;
        CenterOfMassRuntimeState(const CenterOfMassRuntimeState&) {}
        CenterOfMassRuntimeState(CenterOfMassRuntimeState&&) noexcept = default;
        CenterOfMassRuntimeState& operator=(CenterOfMassRuntimeState&&) noexcept = default;
        CenterOfMassRuntimeState& operator=(const CenterOfMassRuntimeState&)
        {
            if (m_Mode == ph::CenterOfMassMode::ShapeCenter)
            {
                // 既存登録へ直接Componentを代入すると速度の基準を判定できない。
                m_WasOverwritten = true;
                m_IsBlocked = true;
            }
            return *this;
        }

        ph::CenterOfMassMode m_Mode = ph::CenterOfMassMode::LegacyOrigin;
        const Scene* m_pScene = nullptr; // 所有しない。登録のScene同一性だけを確認する。
        EntityHandle m_Entity;
        bool m_IsBlocked = false;
        bool m_WasOverwritten = false;
    };
    CenterOfMassRuntimeState m_CenterOfMass;
};

// ============================================================================
// ColliderComponent
// ============================================================================
// RigidBodyとは分離して保持します。
// これにより、見えるだけのEntity、衝突だけを持つ壁、Trigger領域などを
// 同じScene/ECS上で表現できます。
//
// 種類・Offset・寸法はph::RigidBodyShapeが持ち、慣性や重心の計算へそのまま渡せます。
struct ColliderComponent : ph::RigidBodyShape
{
    math::Vec3 PlaneNormal{ 0.0f, 1.0f, 0.0f };
    float PlaneOffset = 0.0f;

    // StaticMesh ColliderはRendererのGPU Meshではなく、CPU側の論理頂点・Indexを共有します。
    // glTF Terrainで描画と衝突が同じGeometryを参照でき、頂点データの二重所有を避けます。
    // 現段階では静的Terrain用途に限定し、Dynamic Mesh変形との同期は扱いません。
    std::shared_ptr<const MeshGeometry> StaticMeshGeometry = nullptr;

    float Restitution = 0.2f;
    float StaticFriction = 0.6f;
    float DynamicFriction = 0.4f;

    bool IsTrigger = false;
};

} // namespace Raven
