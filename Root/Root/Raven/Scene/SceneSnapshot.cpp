#include "Raven/Scene/SceneSnapshot.h"

#include <cassert>
#include <memory>
#include <type_traits>
#include <utility>

namespace Raven
{

SceneSnapshotStatus SceneSnapshot::Capture(const Scene& scene)
{
    // 以前の保存内容を壊さずに拒否できるよう、コピーを始める前にすべての型を確認します。
    // 空のStorageには失われる値がないため、コピーできない型でも保存できます。
    for (const auto& [type, storage] : scene.m_ComponentStorages)
    {
        if (storage->Empty() == false && storage->CanCopyComponents() == false)
        {
            return { SceneSnapshotResult::NonCopyableComponent, type.name() };
        }
    }

    // 途中で例外が発生した場合に、混在した状態を復元させないようにします。
    m_IsCaptured = false;
    if (m_SceneLifetimeId != scene.m_SnapshotLifetimeId)
    {
        // 別のSceneで使っていたStorageと共有参照を残しません。
        m_ComponentStorages.clear();
    }

    for (const auto& [type, storage] : scene.m_ComponentStorages)
    {
        std::unique_ptr<IComponentStorage>& destination = m_ComponentStorages[type];
        if (destination == nullptr)
        {
            destination = storage->CreateEmpty();
        }
        if (storage->CanCopyComponents() == true)
        {
            destination->CopyContentsFrom(*storage);
        }
    }

    m_EntitySlots = scene.m_EntitySlots;
    m_FreeEntityIndices = scene.m_FreeEntityIndices;
    m_DestroyQueue = scene.m_DestroyQueue;
    m_TransformSystem = scene.m_TransformSystem;
    m_SceneLifetimeId = scene.m_SnapshotLifetimeId;
    m_IsCaptured = true;
    return {};
}

SceneSnapshotStatus SceneSnapshot::Restore(Scene& scene) const
{
    if (m_IsCaptured == false)
    {
        return { SceneSnapshotResult::NotCaptured };
    }
    if (m_SceneLifetimeId != scene.m_SnapshotLifetimeId)
    {
        return { SceneSnapshotResult::DifferentScene };
    }

    // 先にすべてのコピーを作り、最後に例外の出ない交換だけを行います。
    // Sceneへ直接コピーすると、途中のメモリ不足で新旧の状態が混ざるためです。
    struct StagedStorage
    {
        IComponentStorage* pDestination = nullptr;
        std::unique_ptr<IComponentStorage> Contents;
    };
    std::vector<StagedStorage> stagedStorages;
    stagedStorages.reserve(scene.m_ComponentStorages.size());
    for (const auto& [type, storage] : scene.m_ComponentStorages)
    {
        // 保存後に初めて使われた型は保存内容にないため、空のStorageと交換します。
        StagedStorage staged{ storage.get(), storage->CreateEmpty() };
        const auto saved = m_ComponentStorages.find(type);
        if (saved != m_ComponentStorages.end() && saved->second->Empty() == false)
        {
            staged.Contents->CopyContentsFrom(*saved->second);
        }
        stagedStorages.push_back(std::move(staged));
    }
    // StorageはOnDestroy()だけが破棄し、その時点で番号も変わるため、保存した型は必ずSceneにあります。
    assert(m_ComponentStorages.size() <= scene.m_ComponentStorages.size());
    std::vector<Scene::EntitySlot> entitySlots = m_EntitySlots;
    std::vector<EntityIndex> freeEntityIndices = m_FreeEntityIndices;
    std::vector<Entity> destroyQueue = m_DestroyQueue;
    SceneTransformSystem transformSystem = m_TransformSystem;

    // ここから先は失敗しません。Storage自体は置き換えず、中身だけを交換します。
    // 戻す前のComponentは関数の終了時に破棄されるため、デストラクターが途中の状態を見ることはありません。
    static_assert(std::is_nothrow_move_assignable_v<SceneTransformSystem>);
    for (StagedStorage& staged : stagedStorages)
    {
        staged.pDestination->SwapContents(*staged.Contents);
    }
    scene.m_EntitySlots.swap(entitySlots);
    scene.m_FreeEntityIndices.swap(freeEntityIndices);
    scene.m_DestroyQueue.swap(destroyQueue);
    scene.m_TransformSystem = std::move(transformSystem);
    ++scene.m_SnapshotRestoreCount;
    return {};
}

bool SceneSnapshot::IsCaptured() const
{
    return m_IsCaptured;
}

void SceneSnapshot::Clear()
{
    m_IsCaptured = false;
    m_SceneLifetimeId = 0;
    m_EntitySlots.clear();
    m_FreeEntityIndices.clear();
    m_DestroyQueue.clear();
    m_TransformSystem.Clear();
    m_ComponentStorages.clear();
}

}
