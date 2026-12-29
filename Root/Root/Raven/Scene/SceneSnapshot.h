#pragma once

#include <cstdint>
#include <vector>

#include "Raven/Scene/Scene.h"

namespace Raven
{

enum class SceneSnapshotResult
{
    Succeeded,
    // コピーできないComponentをSceneが保持しているため、保存できません。
    NonCopyableComponent,
    // 保存に成功していないSnapshotからは復元できません。
    NotCaptured,
    // 保存元とは別のScene、または保存後にOnDestroy()で終了したSceneです。
    DifferentScene
};

struct SceneSnapshotStatus
{
    SceneSnapshotResult Result = SceneSnapshotResult::Succeeded;
    // NonCopyableComponentの原因になった型の名前です。type_infoが所有するため解放しません。
    const char* pComponentName = nullptr;

    bool IsSucceeded() const { return Result == SceneSnapshotResult::Succeeded; }
};

// ある時点のEntity表、全Component、World Transformのキャッシュを保存し、同じSceneへ戻します。
//
// 対象外: PhysicsWorldの接触・関節・重心モード、固定ステップの端数時間、Layer、派生Sceneのメンバー。
// 物理を使うSceneでは、このクラスだけを復元しても以後の計算は保存時と一致しません。
// shared_ptrを持つComponentは参照だけを保存します。Animatorの再生時刻など、参照先の値は戻りません。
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
    SceneSnapshotStatus Restore(Scene& scene) const;

    bool IsCaptured() const;

    // 保存内容と、それが保持する共有参照を解放します。
    void Clear();

private:
    bool m_IsCaptured = false;
    uint64_t m_SceneLifetimeId = 0;
    std::vector<Scene::EntitySlot> m_EntitySlots;
    std::vector<EntityIndex> m_FreeEntityIndices;
    std::vector<Entity> m_DestroyQueue;
    SceneTransformSystem m_TransformSystem;
    Scene::ComponentStorageMap m_ComponentStorages;
};

}
