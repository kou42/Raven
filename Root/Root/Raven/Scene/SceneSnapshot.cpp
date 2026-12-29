#include "Raven/Scene/SceneSnapshot.h"
#include "Raven/Physics/Astro/CelestialBody.h"
#include "Raven/Physics/Electromagnetism/ElectricCharge.h"
#include "Raven/Physics/Thermal/ThermalComponents.h"
#include "Raven/Renderer/Mesh/Deformation/MeshDeformationInstance.h"

#include <algorithm>
#include <cassert>
#include <memory>
#include <type_traits>
#include <utility>

namespace Raven
{

SceneRewindParticipant* SceneSnapshot::FindDeformationParticipant(const MeshDeformationComponent& component)
{
    if (component.Instance == nullptr || component.Instance->GetDeformer() == nullptr)
    {
        return nullptr;
    }
    return component.Instance->GetDeformer()->GetRewindParticipant();
}

bool SceneSnapshot::IsFluidSupported(const Scene& scene)
{
    const ph::FluidWorld& fluidWorld = scene.m_PhysicsWorld.GetFluidWorld();
    const std::vector<SceneRewindParticipantList::Entry>& entries = scene.m_RewindParticipants->Entries;
    std::size_t bindingCount = 0;
    for (ph::FluidSimulationParticipant* pFluid : fluidWorld.GetRegisteredSimulationParticipants())
    {
        const SceneRewindParticipant* pParticipant = pFluid->GetRewindParticipant();
        const bool isRegistered = std::any_of(entries.begin(), entries.end(),
            [pParticipant](const SceneRewindParticipantList::Entry& entry)
            {
                return entry.pParticipant == pParticipant;
            });
        if (pParticipant == nullptr || isRegistered == false)
        {
            return false;
        }
        if (const ph::FluidCouplingBinding* pBinding = pFluid->GetFluidCouplingBinding();
            pBinding != nullptr && fluidWorld.ContainsCouplingBinding(*pBinding->Particles) == true)
        {
            ++bindingCount;
        }
    }
    // 連成だけを直接登録した粒子は、持ち主がわからないため戻せません。
    return bindingCount == fluidWorld.GetCouplingBindingCount();
}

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
    if (const ComponentStorage<MeshDeformationComponent>* pDeformations = scene.FindStorage<MeshDeformationComponent>();
        pDeformations != nullptr)
    {
        for (const MeshDeformationComponent& component : *pDeformations)
        {
            MeshDeformer* pDeformer = component.Instance != nullptr ? component.Instance->GetDeformer() : nullptr;
            if (pDeformer != nullptr && pDeformer->GetRewindParticipant() == nullptr
                && (pDeformer->GetSoftBodySolver() != nullptr || pDeformer->HasSeparatedSoftBodyUpdate() == true))
            {
                return "SoftBody";
            }
        }
    }
    if (IsFluidSupported(scene) == false)
    {
        return "Fluid";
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

template<class TFunction>
void SceneSnapshot::ForEachSavedAnimator(TFunction&& function) const
{
    const auto entry = m_ComponentStorages.find(std::type_index(typeid(AnimatorComponent)));
    if (entry == m_ComponentStorages.end())
    {
        return;
    }
    std::size_t recordIndex = 0;
    for (const AnimatorComponent& component : static_cast<const ComponentStorage<AnimatorComponent>&>(*entry->second))
    {
        if (component.Instance != nullptr)
        {
            function(component, recordIndex);
            ++recordIndex;
        }
    }
}

void SceneSnapshot::CaptureAnimators(const Scene& scene)
{
    // 要素を作り直すと姿勢の配列を毎回確保するため、既存の要素へ上書きし、余った分だけを最後に捨てます。
    std::size_t recordCount = 0;
    if (const ComponentStorage<AnimatorComponent>* pAnimators = scene.FindStorage<AnimatorComponent>();
        pAnimators != nullptr)
    {
        for (const AnimatorComponent& component : *pAnimators)
        {
            if (component.Instance == nullptr)
            {
                continue;
            }
            if (recordCount == m_AnimatorRecords.size())
            {
                m_AnimatorRecords.emplace_back();
            }
            AnimatorRecord& record = m_AnimatorRecords[recordCount];
            record.AnimatorState = *component.Instance;
            if (component.StateMachine != nullptr)
            {
                component.StateMachine->CaptureRuntimeState(record.StateMachineState);
            }
            ++recordCount;
        }
    }
    m_AnimatorRecords.resize(recordCount);
}

void SceneSnapshot::CaptureParticipants(const Scene& scene)
{
    const std::vector<SceneRewindParticipantList::Entry>& entries = scene.m_RewindParticipants->Entries;
    m_ParticipantRecords.resize(entries.size());
    for (std::size_t index = 0; index < entries.size(); ++index)
    {
        const SceneRewindParticipantList::Entry& entry = entries[index];
        ParticipantRecord& record = m_ParticipantRecords[index];
        if (record.Id != entry.Id || record.State == nullptr)
        {
            record.State = entry.pParticipant->CreateRewindState();
            record.Id = entry.Id;
            record.pName = entry.pParticipant->GetRewindName();
        }
        entry.pParticipant->CaptureRewindState(*record.State);
    }
}

void SceneSnapshot::CaptureDeformations(const Scene& scene)
{
    std::size_t recordCount = 0;
    if (const ComponentStorage<MeshDeformationComponent>* pDeformations = scene.FindStorage<MeshDeformationComponent>();
        pDeformations != nullptr)
    {
        for (const MeshDeformationComponent& component : *pDeformations)
        {
            const SceneRewindParticipant* pParticipant = FindDeformationParticipant(component);
            if (pParticipant == nullptr)
            {
                continue;
            }
            if (recordCount == m_DeformationRecords.size())
            {
                m_DeformationRecords.emplace_back();
            }
            DeformationRecord& record = m_DeformationRecords[recordCount];
            if (record.pInstance != component.Instance || record.State == nullptr)
            {
                record.State = pParticipant->CreateRewindState();
                record.pInstance = component.Instance;
            }
            pParticipant->CaptureRewindState(*record.State);
            ++recordCount;
        }
    }
    m_DeformationRecords.resize(recordCount);
}

SceneSnapshotStatus SceneSnapshot::CheckDeformations() const
{
    for (const DeformationRecord& record : m_DeformationRecords)
    {
        const SceneRewindParticipant* pParticipant = record.pInstance->GetDeformer()->GetRewindParticipant();
        if (pParticipant->CanRestoreRewindState(*record.State) == false)
        {
            return { SceneSnapshotResult::DeformationChanged, nullptr, nullptr, pParticipant->GetRewindName() };
        }
    }
    return {};
}

SceneSnapshotStatus SceneSnapshot::CheckAnimators() const
{
    bool isCompatible = true;
    ForEachSavedAnimator([this, &isCompatible](const AnimatorComponent& component, std::size_t recordIndex)
    {
        const AnimatorRecord& record = m_AnimatorRecords[recordIndex];
        if (component.Instance->GetSkeleton() != record.AnimatorState.GetSkeleton()
            || (component.StateMachine != nullptr
                && component.StateMachine->CanRestoreRuntimeState(record.StateMachineState) == false))
        {
            isCompatible = false;
        }
    });
    if (isCompatible == false)
    {
        return { SceneSnapshotResult::AnimationChanged };
    }
    return {};
}

SceneSnapshotStatus SceneSnapshot::CheckParticipants(const Scene& scene) const
{
    const std::vector<SceneRewindParticipantList::Entry>& entries = scene.m_RewindParticipants->Entries;
    const std::size_t commonCount = std::min(entries.size(), m_ParticipantRecords.size());
    for (std::size_t index = 0; index < commonCount; ++index)
    {
        const ParticipantRecord& record = m_ParticipantRecords[index];
        if (record.Id != entries[index].Id)
        {
            return { SceneSnapshotResult::ParticipantsChanged, nullptr, nullptr, record.pName };
        }
        if (entries[index].pParticipant->CanRestoreRewindState(*record.State) == false)
        {
            return { SceneSnapshotResult::ParticipantRejected, nullptr, nullptr, record.pName };
        }
    }
    if (m_ParticipantRecords.size() > commonCount)
    {
        return { SceneSnapshotResult::ParticipantsChanged, nullptr, nullptr, m_ParticipantRecords[commonCount].pName };
    }
    if (entries.size() > commonCount)
    {
        return { SceneSnapshotResult::ParticipantsChanged, nullptr, nullptr,
            entries[commonCount].pParticipant->GetRewindName() };
    }
    return {};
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
    CaptureAnimators(scene);
    CaptureDeformations(scene);
    CaptureParticipants(scene);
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
    if (const SceneSnapshotStatus status = CheckAnimators(); status.IsSucceeded() == false)
    {
        return status;
    }
    if (const SceneSnapshotStatus status = CheckDeformations(); status.IsSucceeded() == false)
    {
        return status;
    }
    if (const SceneSnapshotStatus status = CheckParticipants(scene); status.IsSucceeded() == false)
    {
        return status;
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
    workspace.m_AnimatorRecords = m_AnimatorRecords;
    workspace.m_ParticipantRecords.reserve(m_ParticipantRecords.size());
    for (const ParticipantRecord& record : m_ParticipantRecords)
    {
        workspace.m_ParticipantRecords.push_back({ record.Id, record.pName, record.State->Clone() });
    }
    workspace.m_DeformationRecords.reserve(m_DeformationRecords.size());
    for (const DeformationRecord& record : m_DeformationRecords)
    {
        workspace.m_DeformationRecords.push_back({ record.pInstance, record.State->Clone() });
    }

    // ここから先は失敗しません。Storage自体は置き換えず、中身だけを交換します。
    static_assert(std::is_nothrow_move_assignable_v<SceneTransformSystem>);
    static_assert(std::is_nothrow_swappable_v<Animator>);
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
    // Componentが参照するAnimatorは差し替えず、中の値だけを戻します。StateMachineなどが同じAnimatorを参照するためです。
    ForEachSavedAnimator([&workspace](const AnimatorComponent& component, std::size_t recordIndex)
    {
        AnimatorRecord& record = workspace.m_AnimatorRecords[recordIndex];
        std::swap(*component.Instance, record.AnimatorState);
        if (component.StateMachine != nullptr)
        {
            component.StateMachine->RestoreRuntimeState(record.StateMachineState);
        }
    });
    for (DeformationRecord& record : workspace.m_DeformationRecords)
    {
        record.pInstance->GetDeformer()->GetRewindParticipant()->RestoreRewindState(*record.State);
    }
    for (std::size_t index = 0; index < workspace.m_ParticipantRecords.size(); ++index)
    {
        scene.m_RewindParticipants->Entries[index].pParticipant->RestoreRewindState(
            *workspace.m_ParticipantRecords[index].State);
    }
    ++scene.m_SnapshotRestoreCount;

    // 戻す前のComponentは交換が終わってから破棄し、デストラクターへ途中の状態を見せません。
    workspace.ClearComponents();
    return {};
}

void SceneSnapshot::ClearComponents()
{
    // AnimatorとParticipantの値も、AnimationClipなどの共有参照を持ちます。
    m_AnimatorRecords.clear();
    m_ParticipantRecords.clear();
    m_DeformationRecords.clear();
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
    byteCount += m_AnimatorRecords.capacity() * sizeof(AnimatorRecord)
        + m_ParticipantRecords.capacity() * sizeof(ParticipantRecord);
    for (const AnimatorRecord& record : m_AnimatorRecords)
    {
        byteCount += record.AnimatorState.GetAllocatedBytes() + record.StateMachineState.GetAllocatedBytes();
    }
    for (const ParticipantRecord& record : m_ParticipantRecords)
    {
        byteCount += record.State->GetAllocatedBytes();
    }
    byteCount += m_DeformationRecords.capacity() * sizeof(DeformationRecord);
    for (const DeformationRecord& record : m_DeformationRecords)
    {
        byteCount += record.State->GetAllocatedBytes();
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
    m_AnimatorRecords.clear();
    m_ParticipantRecords.clear();
    m_DeformationRecords.clear();
    m_PhysicsState = {};
    m_PhysicsAccumulator = 0.0f;
}

}
