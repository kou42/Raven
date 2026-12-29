#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "Raven/Animation/Animator.h"
#include "Raven/Animation/AnimatorStateMachine.h"
#include "Raven/Physics/PhysicsWorldState.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneRewindParticipant.h"

namespace Raven
{

enum class SceneSnapshotResult
{
    Succeeded,
    // コピーできないComponentをSceneが保持しているため、保存できません。
    NonCopyableComponent,
    // GPU流体（熱の計算が参照する場合を含む）、外部の重力Solver、または保存量の観測を使うSceneには対応していません。
    // CPU流体と柔体も、値の持ち主をSceneからたどれない場合は対応していません。
    UnsupportedPhysics,
    // 保存に成功していないSnapshotからは復元できません。
    NotCaptured,
    // 保存元とは別のScene、または保存後にOnDestroy()で終了したSceneです。
    DifferentScene,
    // 保存後にParticipantが登録または解除されたため、値の一部しか戻せません。
    ParticipantsChanged,
    // Participantが、保存した値は現在の構成に合わないと判断しました。
    ParticipantRejected,
    // 保存後にAnimatorのSkeleton、またはStateMachineのState・Parameter・Transitionの構成が変わりました。
    AnimationChanged,
    // 保存後に、布やゼリーの粒子または拘束の構成が変わりました。
    DeformationChanged,
    // 保存後に、電場・磁場・温度場・格子の熱・連続体の登録、または連続体の構成が変わりました。
    PhysicsRegistrationChanged
};

struct SceneSnapshotStatus
{
    SceneSnapshotResult Result = SceneSnapshotResult::Succeeded;
    // NonCopyableComponentの原因になった型の名前です。type_infoが所有するため解放しません。
    const char* pComponentName = nullptr;
    // UnsupportedPhysics、PhysicsRegistrationChangedの原因になった機能の名前です。文字列リテラルを指します。
    const char* pPhysicsFeatureName = nullptr;
    // ParticipantsChanged、ParticipantRejected、DeformationChangedの原因になったParticipantの名前です。文字列リテラルを指します。
    const char* pParticipantName = nullptr;

    bool IsSucceeded() const { return Result == SceneSnapshotResult::Succeeded; }
};

// ある時点のEntity表、全Component、World Transformのキャッシュ、物理の状態を保存し、同じSceneへ戻します。
// AnimatorComponentが参照するAnimatorとStateMachineの実行時の値、登録したSceneRewindParticipantの値も含みます。
// MeshDeformationComponentが参照する布・ゼリー・波の実行時の値も含みます。
// 復元後に同じ入力と同じ固定ステップを与えると、剛体の計算は元の結果と一致します。
//
// 対象外: 登録していないLayerと派生Sceneのメンバー、Solverの設定、Scene外のSystem（Ragdollなど）。
// AnimatorとMeshDeformationInstance以外のshared_ptrは参照だけを保存し、参照先の値は戻りません。
// 柔体の登録は復元で空になり、次のMeshDeformationSystem::Update()が作り直します。
// Meshの頂点は変えません。必要な場合は復元後にMeshDeformationSystem::RefreshMeshes()を呼んでください。
// 保存中は参照先（MeshやMaterialなど）も解放されません。
//
// 呼び出しはSceneを更新するThreadで、Scene更新・Viewの走査・Componentの参照を使っていない時点に限ります。
// 復元後は、それまでに取得したComponentの参照とViewはすべて無効です。
class SceneSnapshot final
{
public:
    // 同じSnapshotへ繰り返し保存すると、確保済みの容量を再利用します。
    // 拒否した場合は以前の保存内容を維持します。例外が発生した場合は未保存の状態になります。
    SceneSnapshotStatus Capture(const Scene& scene);

    // 拒否した場合と例外が発生した場合は、Sceneを一切変更しません。
    // 成功するとScene::GetSnapshotRestoreCount()が1増えます。
    // 復元先のSceneが対応外の物理機能を使い始めていた場合も拒否します。
    SceneSnapshotStatus Restore(Scene& scene) const;

    // 復元用のコピーをworkspaceに作ります。同じworkspaceを使い続けると、確保済みの領域を再利用できます。
    // workspaceは呼び出しの直後に未保存の状態になり、以前の保存内容は失われます。
    // 復元後もEntity表や物理の領域を保持しますが、Componentは破棄するため共有参照は残りません。
    SceneSnapshotStatus Restore(Scene& scene, SceneSnapshot& workspace) const;

    bool IsCaptured() const;

    // 確保済みの領域の概算byte数です。文字列など、要素がさらに確保した領域は含みません。
    std::size_t GetAllocatedBytes() const;

    // 保存内容と、それが保持する共有参照を解放します。
    void Clear();

private:
    // RigidBodyComponentのコピーが意図的に引き継がない、重心モードの実行時状態です。
    struct CenterOfMassRecord
    {
        std::size_t BodyIndex = 0;
        ph::CenterOfMassMode Mode = ph::CenterOfMassMode::LegacyOrigin;
        const Scene* pScene = nullptr;
        EntityHandle Entity;
        bool IsBlocked = false;
        bool WasOverwritten = false;
    };

    struct AnimatorRecord
    {
        Animator AnimatorState;
        // StateMachineがない場合は使いません。
        AnimatorStateMachine::RuntimeState StateMachineState;
    };

    struct ParticipantRecord
    {
        uint64_t Id = 0;
        const char* pName = nullptr;
        std::unique_ptr<SceneRewindState> State;
    };

    struct DeformationRecord
    {
        // 参照を保持して、破棄後に同じアドレスへ作られた別のDeformerへStateを使い回すことを防ぎます。
        std::shared_ptr<MeshDeformationInstance> pInstance;
        std::unique_ptr<SceneRewindState> State;
    };

    static SceneRewindParticipant* FindDeformationParticipant(const MeshDeformationComponent& component);
    static bool IsFluidSupported(const Scene& scene);
    void CaptureDeformations(const Scene& scene);
    SceneSnapshotStatus CheckDeformations() const;
    void CaptureAnimators(const Scene& scene);
    void CaptureParticipants(const Scene& scene);
    // 保存したAnimatorComponentのうち、Animatorを持つものをm_AnimatorRecordsと同じ順に渡します。
    template<class TFunction>
    void ForEachSavedAnimator(TFunction&& function) const;
    SceneSnapshotStatus CheckAnimators() const;
    SceneSnapshotStatus CheckParticipants(const Scene& scene) const;

    // 容量を残したまま、保存したComponentだけを破棄します。
    void ClearComponents();
    static const char* FindUnsupportedPhysics(const Scene& scene);
    void CaptureCenterOfMass(const Scene& scene);
    void RestoreCenterOfMass(ComponentStorage<RigidBodyComponent>& storage) const;

    bool m_IsCaptured = false;
    uint64_t m_SceneLifetimeId = 0;
    std::vector<Scene::EntitySlot> m_EntitySlots;
    std::vector<EntityIndex> m_FreeEntityIndices;
    std::vector<Entity> m_DestroyQueue;
    SceneTransformSystem m_TransformSystem;
    Scene::ComponentStorageMap m_ComponentStorages;
    // 既定値と異なるBodyだけを、Storage内の位置の順に記録します。
    std::vector<CenterOfMassRecord> m_CenterOfMassRecords;
    std::vector<AnimatorRecord> m_AnimatorRecords;
    std::vector<ParticipantRecord> m_ParticipantRecords;
    std::vector<DeformationRecord> m_DeformationRecords;
    ph::PhysicsWorldState m_PhysicsState;
    float m_PhysicsAccumulator = 0.0f;
};

}
