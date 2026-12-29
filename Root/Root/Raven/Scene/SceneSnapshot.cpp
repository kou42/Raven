#include "Raven/Scene/SceneSnapshot.h"
#include "Raven/Physics/Astro/CelestialBody.h"
#include "Raven/Physics/Electromagnetism/ElectricCharge.h"
#include "Raven/Physics/RigidSoftCouplingComponent.h"
#include "Raven/Physics/Thermal/ThermalComponents.h"

#include <cassert>
#include <memory>
#include <type_traits>
#include <utility>

namespace Raven
{

const char* SceneSnapshot::FindUnsupportedPhysics(const Scene& scene)
{
    // 登録を持たずComponentだけで動く領域は、Storageの中身で判定します。
    const auto isUsed = [&scene]<class... TComponents>()
    {
        const auto hasComponent = [](const IComponentStorage* pStorage)
        {
            return pStorage != nullptr && pStorage->Empty() == false;
        };
        return (hasComponent(scene.FindStorage<TComponents>()) || ...);
    };
    if (isUsed.template operator()<ph::CelestialBodyComponent>() == true)
    {
        return "Astro";
    }
    if (isUsed.template operator()<ph::ElectricChargeComponent>() == true)
    {
        return "Electromagnetism";
    }
    if (isUsed.template operator()<ph::RigidSoftCouplingComponent>() == true)
    {
        return "SoftBody";
    }
    if (isUsed.template operator()<ph::ThermalBodyComponent, ph::ThermalContactComponent,
        ph::ThermalRigidContactComponent, ph::ThermalConvectionComponent, ph::ThermalRadiationComponent>() == true)
    {
        return "Thermal";
    }
    return ph::PhysicsWorldState::FindUnsupportedFeature(scene.m_PhysicsWorld);
}

void SceneSnapshot::CaptureCenterOfMass(const Scene& scene)
{
    m_CenterOfMassRecords.clear();
    const ComponentStorage<RigidBodyComponent>* pBodies = scene.FindStorage<RigidBodyComponent>();
    if (pBodies == nullptr)
    {
        return;
    }
    std::size_t bodyIndex = 0;
    for (const RigidBodyComponent& body : *pBodies)
    {
        const auto& state = body.m_CenterOfMass;
        if (state.m_Mode != ph::CenterOfMassMode::LegacyOrigin || state.m_IsBlocked == true
            || state.m_WasOverwritten == true)
        {
            m_CenterOfMassRecords.push_back({ bodyIndex, state.m_Mode, state.m_pScene, state.m_Entity,
                state.m_IsBlocked, state.m_WasOverwritten });
        }
        ++bodyIndex;
    }
}

void SceneSnapshot::RestoreCenterOfMass(ComponentStorage<RigidBodyComponent>& storage) const
{
    for (const CenterOfMassRecord& record : m_CenterOfMassRecords)
    {
        auto& state = storage.GetByIndex(record.BodyIndex).m_CenterOfMass;
        state.m_Mode = record.Mode;
        state.m_pScene = record.pScene;
        state.m_Entity = record.Entity;
        state.m_IsBlocked = record.IsBlocked;
        state.m_WasOverwritten = record.WasOverwritten;
    }
}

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

    if (const char* pFeatureName = FindUnsupportedPhysics(scene); pFeatureName != nullptr)
    {
        return { SceneSnapshotResult::UnsupportedPhysics, nullptr, pFeatureName };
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
    CaptureCenterOfMass(scene);
    m_PhysicsState.CopyFrom(scene.m_PhysicsWorld);
    m_PhysicsAccumulator = scene.m_PhysicsAccumulator;
    m_SceneLifetimeId = scene.m_SnapshotLifetimeId;
    m_IsCaptured = true;
    return {};
}

SceneSnapshotStatus SceneSnapshot::Restore(Scene& scene) const
{
    SceneSnapshot workspace;
    return Restore(scene, workspace);
}

SceneSnapshotStatus SceneSnapshot::Restore(Scene& scene, SceneSnapshot& workspace) const
{
    if (&workspace == this)
    {
        // 自分自身を作業領域にすると保存内容が失われるため、一時的な領域を使います。
        return Restore(scene);
    }
    if (m_IsCaptured == false)
    {
        return { SceneSnapshotResult::NotCaptured };
    }
    if (m_SceneLifetimeId != scene.m_SnapshotLifetimeId)
    {
        return { SceneSnapshotResult::DifferentScene };
    }
    if (const char* pFeatureName = FindUnsupportedPhysics(scene); pFeatureName != nullptr)
    {
        return { SceneSnapshotResult::UnsupportedPhysics, nullptr, pFeatureName };
    }

    // 先にすべてのコピーを作り、最後に例外の出ない交換だけを行います。
    // Sceneへ直接コピーすると、途中のメモリ不足で新旧の状態が混ざるためです。
    // 作業領域に古いRigidBodyComponentが残っていると、代入では重心モードの状態が初期化されません。
    // コピーの前に必ず破棄し、保存した状態だけを設定します。
    workspace.m_IsCaptured = false;
    workspace.m_SceneLifetimeId = 0;
    workspace.ClearComponents();
    for (const auto& [type, storage] : scene.m_ComponentStorages)
    {
        std::unique_ptr<IComponentStorage>& staged = workspace.m_ComponentStorages[type];
        if (staged == nullptr)
        {
            staged = storage->CreateEmpty();
        }
        // 保存後に初めて使われた型は保存内容にないため、空のStorageと交換します。
        const auto saved = m_ComponentStorages.find(type);
        if (saved != m_ComponentStorages.end() && saved->second->Empty() == false)
        {
            staged->CopyContentsFrom(*saved->second);
            if (type == std::type_index(typeid(RigidBodyComponent)))
            {
                RestoreCenterOfMass(static_cast<ComponentStorage<RigidBodyComponent>&>(*staged));
            }
        }
    }
    // StorageはOnDestroy()だけが破棄し、その時点で番号も変わるため、保存した型は必ずSceneにあります。
    assert(m_ComponentStorages.size() <= scene.m_ComponentStorages.size());
    workspace.m_EntitySlots = m_EntitySlots;
    workspace.m_FreeEntityIndices = m_FreeEntityIndices;
    workspace.m_DestroyQueue = m_DestroyQueue;
    workspace.m_TransformSystem = m_TransformSystem;
    workspace.m_PhysicsState = m_PhysicsState;
    SceneTransformSystem previousTransforms;

    // ここから先は失敗しません。Storage自体は置き換えず、中身だけを交換します。
    static_assert(std::is_nothrow_move_assignable_v<SceneTransformSystem>);
    for (const auto& [type, storage] : scene.m_ComponentStorages)
    {
        storage->SwapContents(*workspace.m_ComponentStorages.find(type)->second);
    }
    scene.m_EntitySlots.swap(workspace.m_EntitySlots);
    scene.m_FreeEntityIndices.swap(workspace.m_FreeEntityIndices);
    scene.m_DestroyQueue.swap(workspace.m_DestroyQueue);
    // 移動構築は実装によって確保を行うため、先に作った空の領域を介して移動代入だけで交換します。
    previousTransforms = std::move(scene.m_TransformSystem);
    scene.m_TransformSystem = std::move(workspace.m_TransformSystem);
    workspace.m_TransformSystem = std::move(previousTransforms);
    workspace.m_PhysicsState.SwapWith(scene.m_PhysicsWorld);
    scene.m_PhysicsAccumulator = m_PhysicsAccumulator;
    ++scene.m_SnapshotRestoreCount;

    // 戻す前のComponentは交換が終わってから破棄し、デストラクターへ途中の状態を見せません。
    workspace.ClearComponents();
    return {};
}

void SceneSnapshot::ClearComponents()
{
    for (const auto& entry : m_ComponentStorages)
    {
        entry.second->Clear();
    }
}

bool SceneSnapshot::IsCaptured() const
{
    return m_IsCaptured;
}

std::size_t SceneSnapshot::GetAllocatedBytes() const
{
    std::size_t byteCount = sizeof(SceneSnapshot) + m_EntitySlots.capacity() * sizeof(Scene::EntitySlot)
        + m_FreeEntityIndices.capacity() * sizeof(EntityIndex) + m_DestroyQueue.capacity() * sizeof(Entity)
        + m_CenterOfMassRecords.capacity() * sizeof(CenterOfMassRecord)
        + m_TransformSystem.GetAllocatedBytes() + m_PhysicsState.GetAllocatedBytes();
    for (const auto& entry : m_ComponentStorages)
    {
        byteCount += entry.second->GetAllocatedBytes();
    }
    return byteCount;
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
    m_CenterOfMassRecords.clear();
    m_PhysicsState = {};
    m_PhysicsAccumulator = 0.0f;
}

}
