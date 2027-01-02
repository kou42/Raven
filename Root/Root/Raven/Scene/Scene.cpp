#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneGraph.h"
#include "Raven/Scene/SceneRewindHistory.h"
#include "Raven/Scene/SceneRewindParticipant.h"
#include "Raven/Core/CPUProfiler.h"
#include "Raven/Core/Event.h"
#include "Raven/Diagnostics/DiagnosticMeasurement.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Mesh/Deformation/MeshDeformationSystem.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Physics/Debug/PhysicsDebugRenderer.h"
#include "Raven/Scene/SceneAnimationSystem.h"
#include "Raven/Animation/Debug/AnimationDebugOverlayRenderer.h"

#include <atomic>
#include <cmath>
#include <iostream>
#include <unordered_set>

namespace Raven
{

Scene::Scene()
{
    m_EntitySlots.push_back(EntitySlot{});
    m_RewindParticipants = std::make_shared<SceneRewindParticipantList>();
}

Scene::~Scene() = default;

uint64_t Scene::CreateSnapshotLifetimeId()
{
    // Sceneは読み込み用Threadで生成される場合もあるため、番号の発行だけをatomicにします。
    static std::atomic<uint64_t> s_NextId{1u};
    return s_NextId.fetch_add(1u, std::memory_order_relaxed);
}

uint64_t Scene::GetSnapshotRestoreCount() const
{
    return m_SnapshotRestoreCount;
}

bool Scene::IsEntityAlive(EntityIndex index, EntityGeneration generation) const
{
    if (index == InvalidEntityIndex) {
        return false;
    }

    if (static_cast<std::size_t>(index) >= m_EntitySlots.size())
    {
        return false;
    }

    const EntitySlot& slot = m_EntitySlots[index];

    return (slot.Alive && slot.Generation == generation);

}

bool Scene::IsEntityAlive(EntityHandle handle) const
{
	return IsEntityAlive(handle.m_Index, handle.m_Generation);
}

bool Scene::IsEntityAlive(Entity entity) const
{
    // HandleのIndex/GenerationはScene間で重複するため、所有Sceneも照合します。
    return entity.GetScene() == this && IsEntityAlive(entity.GetHandle());
}

Entity Scene::CreateEntity(const std::string& name)
{
    // 新しいEntityを作るときは、まずFree Listを確認します。
    EntityIndex index = InvalidEntityIndex;

    if (m_FreeEntityIndices.empty() == false)
    {
        index = m_FreeEntityIndices.back();
        m_FreeEntityIndices.pop_back();
    }
    else
    {
        index = static_cast<EntityIndex>(m_EntitySlots.size());

        m_EntitySlots.push_back(EntitySlot{});
    }

    EntitySlot& slot = m_EntitySlots[index];

    slot.Alive = true;

    const EntityHandle handle{index, slot.Generation};

    Entity entity(handle, this);

    AddComponent<TagComponent>(index, TagComponent{ name });

    AddComponent<TransformComponent>(index);

    return entity;

}

EntityHandle Scene::GetEntityParent(EntityHandle child) const
{
    return SceneGraph::GetParent(*this, child);
}

bool Scene::CanSetEntityParent(EntityHandle child, EntityHandle parent) const
{
    return CanSetEntityParent(child, parent, ReparentTransformMode::KeepWorld);
}

bool Scene::SetEntityParent(EntityHandle child, EntityHandle parent)
{
    return SetEntityParent(child, parent, ReparentTransformMode::KeepWorld);
}

bool Scene::CanSetEntityParent(EntityHandle child, EntityHandle parent, ReparentTransformMode mode) const
{
    return SceneGraph::CanReparent(*this, child, parent, mode);
}
bool Scene::SetEntityParent(EntityHandle child, EntityHandle parent, ReparentTransformMode mode)
{
    return SceneGraph::Reparent(*this, child, parent, mode);
}
bool Scene::CanSetEntityParentAndLocal(EntityHandle child, EntityHandle parent, const TransformComponent& local) const
{
    return SceneGraph::CanReparentWithLocal(*this, child, parent, local);
}
bool Scene::SetEntityParentAndLocal(EntityHandle child, EntityHandle parent, const TransformComponent& local)
{
    return SceneGraph::ReparentWithLocal(*this, child, parent, local);
}
bool Scene::CanUseLocalTransform(EntityIndex index) const
{
    // SG3ではSimulationもWorld互換窓口を使い、Transform SystemがLocalへ同期します。
    return HasComponent<TransformComponent>(index) == true;
}
bool Scene::CanRemoveTransform(EntityIndex index) const
{
    if (HasComponent<LocalTransformComponent>(index) == true)
    {
        return false;
    }
    const auto* locals = FindStorage<LocalTransformComponent>();
    const auto* relations = FindStorage<RelationshipComponent>();
    if (locals == nullptr || locals->Empty() == true || relations == nullptr)
    {
        return true;
    }
    const EntityHandle parent{index, m_EntitySlots[index].Generation};
    for (std::size_t i = 0; i < relations->Size(); ++i)
    {
        if (relations->GetByIndex(i).Parent == parent
            && HasComponent<LocalTransformComponent>(relations->GetEntityByIndex(i)) == true)
        {
            return false;
        }
    }
    return true;
}
bool Scene::EnableLocalTransform(EntityHandle handle, ReparentTransformMode mode)
{
    return m_TransformSystem.EnableLocal(*this, handle, mode);
}
bool Scene::DisableLocalTransform(EntityHandle handle)
{
    return m_TransformSystem.DisableLocal(*this, handle);
}
bool Scene::SetLocalTransform(EntityHandle handle, const TransformComponent& local)
{
    return m_TransformSystem.SetLocal(*this, handle, local);
}
bool Scene::SetWorldTransform(EntityHandle handle, const TransformComponent& world)
{
    return m_TransformSystem.SetWorld(*this, handle, world);
}
bool Scene::EvaluateWorldTransforms()
{
    Diagnostics::ProfiledTraceScope trace("Scene.Transforms", Diagnostics::DiagnosticCategory::Runtime);
    return m_TransformSystem.Evaluate(*this);
}
bool Scene::TryGetEntityWorldMatrix(EntityHandle handle, math::Mat4& world)
{
    return m_TransformSystem.TryGetWorld(*this, handle, world);
}
bool Scene::TryGetEvaluatedWorldMatrix(EntityHandle handle, math::Mat4& world) const
{
    return m_TransformSystem.TryGetEvaluated(*this, handle, world);
}
uint64_t Scene::GetWorldTransformRecomputationCount() const
{
    return m_TransformSystem.GetRecomputationCount();
}

bool Scene::DetachEntity(EntityHandle child)
{
    return SceneGraph::Detach(*this, child);
}

std::vector<EntityHandle> Scene::GetEntityChildren(EntityHandle parent) const
{
    return SceneGraph::GetChildren(*this, parent);
}

std::vector<EntityHandle> Scene::GetEntityAncestors(EntityHandle child) const
{
    return SceneGraph::GetAncestors(*this, child);
}

std::vector<EntityHandle> Scene::GetEntityDescendants(EntityHandle root) const
{
    return SceneGraph::GetDescendants(*this, root);
}

void Scene::DestroyEntity(Entity entity)
{
    if (IsEntityAlive(entity) == false)
    {
        return;
    }

    const EntityIndex index = entity.GetIndex();

    // 親の削除時は子をRootへ戻し、古いGenerationへの参照を残しません。
    SceneGraph::DetachChildren(*this, entity.GetHandle());

    for (auto& entry : m_ComponentStorages)
    {
        entry.second->Remove(index);
    }

    m_TransformSystem.Forget(entity.GetHandle());
    EntitySlot& slot = m_EntitySlots[index];

    slot.Alive = false;

    // 重要なのはこの部分です。
    // 破棄時にGenerationを増やします。
	// Generationを増やすことで、古いEntityと新しいEntityを区別できるようにします。

    /*古いEntityは、
    Index = 5,Generation = 0
    のままです。

    次に同じIndexが再利用されると、
    Index = 5, Generation = 1
    になります。

    そのため、古いEntityは無効です。
    */
    ++slot.Generation;

    m_FreeEntityIndices.push_back(index);

}

const ph::PhysicsWorld& Scene::GetPhysicsWorld() const
{
    return m_PhysicsWorld.GetRigidBodyWorld();
}

ph::PhysicsWorld& Scene::GetPhysicsWorld()
{
    return m_PhysicsWorld.GetRigidBodyWorld();
}

void Scene::OnCreate()
{
}

void Scene::OnDestroy()
{
    // ========================================================================
    // Scene Layer shutdown
    // ========================================================================
    // Scene::PushLayer()は登録時にOnAttach()を呼ぶため、終了時には必ず対応するOnDetach()を呼びます。
    // 後から積まれたLayerほど先に終了するLIFO順にすることで、Overlay等が先に積まれたLayerを
    // 参照している場合でも依存先より先に破棄できます。
    //
    // LayerがScene Entityを生成している場合があるため、Entity最終Sweepより前にDetachすることが重要です。
    // これにより通常の所有者責務でEntityを解放した後、本当に取りこぼされたEntityだけを下のSweepが回収します。
    for (auto it = m_layers.rbegin(); it != m_layers.rend(); ++it)
    {
        if (*it != nullptr)
        {
            (*it)->OnDetach();
        }
    }
    m_layers.clear();

    // ========================================================================
    // Scene final entity sweep
    // ========================================================================
    // 通常はEntityを生成したSceneGame / Layer / Spawner自身が明示的にDestroyEntity()を呼びます。
    // ここはその所有責務を置き換えるものではなく、Scene終了時に取りこぼされたEntityを残さないための
    // 最終安全網です。
    //
    // EntitySlotを正規データとして走査するため、特定Componentや描画対象Listには依存しません。
    // MeshRendererを持たないCamera / Physics Entityや、将来追加されるGameplay Entityも同じ規則で
    // 確実に破棄できます。
    //
    // Destroy Queueに同じEntityが残っていても、先にQueueを捨てて現在AliveなGenerationだけを
    // 直接破棄するため、終了処理後に古いHandleを再処理することはありません。
    m_DestroyQueue.clear();

    for (EntityIndex index = 1u;
         index < static_cast<EntityIndex>(m_EntitySlots.size());
         ++index)
    {
        const EntitySlot& slot = m_EntitySlots[index];
        if (slot.Alive == false)
        {
            continue;
        }

        const EntityHandle handle{ index, slot.Generation };
        DestroyEntity(Entity(handle, this));
    }

    // DestroyEntity()ですべてのComponentはRemove済みですが、Storage自体が保持するAllocatorや
    // shared_ptr等の内部容量もScene終了時に解放するためContainerも破棄します。
#ifndef NDEBUG
    ++m_ViewLifetimeVersion;
#endif
    m_ComponentStorages.clear();
    // 履歴が共有参照でGPU Resourceを保持し続けないよう、Sceneの終了と同時に解放します。
    DisableRewind();
    m_SnapshotLifetimeId = CreateSnapshotLifetimeId();
    m_TransformSystem.Clear();

    // ThermalWorldはECS Componentを所有しないため、Scene終了時には参照を明示的に解除します。
    m_PhysicsWorld.GetThermalWorld().Clear();
    m_PhysicsAccumulator = 0.0f;
}

bool Scene::UpdateWithFixedStepControl(float dt, FixedStepControl& control)
{
    if (m_pFixedStepControl != nullptr)
    {
        return false;
    }

    struct ControlScope
    {
        FixedStepControl*& m_pSlot;
        ~ControlScope() { m_pSlot = nullptr; }
    };
    const ControlScope scope{m_pFixedStepControl};
    m_pFixedStepControl = &control;
    OnUpdate(dt);
    return true;
}

void Scene::OnUpdate(float dt)
{
    Diagnostics::ProfiledTraceScope trace("Scene.Update", Diagnostics::DiagnosticCategory::Runtime);

    // 入力やGame Logicが過去と未来の状態を混ぜて読まないよう、更新の前に戻します。
    ApplyRewindRequest();
    if (IsRewindPreviewing() == true)
    {
        // 表示中のフレームを変えないよう更新を止めます。Editorの編集だけは停止中と同じように反映します。
        Diagnostics::ProfiledTraceScope trace("Scene.DestroyQueue", Diagnostics::DiagnosticCategory::Runtime);
        FlushDestroyedEntities();
        EvaluateWorldTransforms();
        return;
    }

    // Scene全体だけでなく主要System単位でもScopeを分けます。
    // 後でJob System化する際に「どのSystemを先に並列化すべきか」をFrame単位で判断できます。
    {
        Diagnostics::ProfiledTraceScope trace("Scene.GameLogic", Diagnostics::DiagnosticCategory::Runtime);
        OnUpdateGame(dt);
    }

    // Game Logic内でPause状態が変化した場合は、このFrameからSimulationを停止します。
    // Destroy Queueは停止中もflushし、Game Logicから予約済みの破棄を滞留させません。
    if (ShouldUpdateSimulation() == false)
    {
        Diagnostics::ProfiledTraceScope trace("Scene.DestroyQueue", Diagnostics::DiagnosticCategory::Runtime);
        FlushDestroyedEntities();
        EvaluateWorldTransforms();
        return;
    }

    // Game LogicがPlay/Pause/Clip切り替えなどを行った後にAnimationを評価します。
    // SceneAnimationSystemがTransformへPoseを反映してからPhysicsへ進むことで、
    // Kinematic Bodyなどは更新済みTransformをPhysics側から参照できます。
    {
        Diagnostics::ProfiledTraceScope trace("Scene.Animation", Diagnostics::DiagnosticCategory::Runtime);
        if (m_pAnimationBatchExecutor != nullptr)
        {
            SceneAnimationSystem::Update(*this, dt, *m_pAnimationBatchExecutor);
        }
        else
        {
            SceneAnimationSystem::Update(*this, dt);
        }
    }

    // 0 Fixed Stepのframeでも親変更とAnimation入力を解決します。
    // 不正な直接編集をPhysicsへ渡さず、入力を修復するまでSimulationを停止します。
    if (EvaluateWorldTransforms() == false)
    {
        CPUProfiler::Get().AddCounter("Scene.Transform.SynchronizationFailures", 1.0);
        FlushDestroyedEntities();
        return;
    }

    {
        Diagnostics::ProfiledTraceScope trace("Scene.Physics", Diagnostics::DiagnosticCategory::Runtime);
        OnUpdatePhysics(dt);
    }

    {
        Diagnostics::ProfiledTraceScope trace("Scene.Layers", Diagnostics::DiagnosticCategory::Runtime);
        OnUpdateLayer(dt);
    }

    {
        Diagnostics::ProfiledTraceScope trace("Scene.DestroyQueue", Diagnostics::DiagnosticCategory::Runtime);
        FlushDestroyedEntities();
    }
    EvaluateWorldTransforms();
    // 途中でreturnした更新は、停止中か不正なTransformのため保存しません。
    CaptureRewindFrame();
}

bool Scene::EnableRewind(const SceneRewindSettings& settings)
{
    if (settings.MaxFrameCount == 0u || settings.MaxByteCount == 0u)
    {
        return false;
    }
    m_RewindHistory = std::make_unique<SceneRewindHistory>(settings);
    return true;
}

void Scene::DisableRewind()
{
    m_RewindHistory.reset();
}

bool Scene::RequestRewind(std::size_t framesAgo)
{
    return m_RewindHistory != nullptr && m_RewindHistory->Request(framesAgo) == true;
}

bool Scene::RequestRewindPreview(std::size_t framesAgo)
{
    return m_RewindHistory != nullptr && m_RewindHistory->RequestPreview(framesAgo) == true;
}

bool Scene::ResumeFromRewindPreview()
{
    return m_RewindHistory != nullptr && m_RewindHistory->RequestResume() == true;
}

bool Scene::CancelRewindPreview()
{
    return m_RewindHistory != nullptr && m_RewindHistory->RequestCancel() == true;
}

bool Scene::IsRewindPreviewing() const
{
    return m_RewindHistory != nullptr && m_RewindHistory->GetPreviewedFramesAgo().has_value() == true;
}

const SceneRewindHistory* Scene::GetRewindHistory() const
{
    return m_RewindHistory.get();
}

SceneRewindRegistration Scene::RegisterRewindParticipant(SceneRewindParticipant& participant)
{
    // 別のSceneの登録とも重ならない番号にし、保存した値を別の型のParticipantへ渡さないようにします。
    static std::atomic<uint64_t> s_NextId{ 1u };
    const uint64_t id = s_NextId.fetch_add(1u, std::memory_order_relaxed);
    m_RewindParticipants->Entries.push_back({ id, &participant });
    return SceneRewindRegistration(m_RewindParticipants, id);
}

void Scene::ApplyRewindRequest()
{
    if (m_RewindHistory == nullptr || m_RewindHistory->HasRequest() == false)
    {
        return;
    }
    Diagnostics::ProfiledTraceScope trace("Scene.Rewind.Restore", Diagnostics::DiagnosticCategory::Runtime);
    if (m_RewindHistory->ApplyRequest(*this) == false)
    {
        return;
    }
    // 停止中はDeformerが更新されないため、戻した状態をここでMeshへ反映します。
    MeshDeformationSystem::RefreshMeshes(*this);
    for (auto& layer : m_layers)
    {
        layer->OnSceneRewound(*this);
    }
}

void Scene::CaptureRewindFrame()
{
    if (m_RewindHistory == nullptr)
    {
        return;
    }
    Diagnostics::ProfiledTraceScope trace("Scene.Rewind.Capture", Diagnostics::DiagnosticCategory::Runtime);
    m_RewindHistory->Capture(*this);
}

void Scene::OnUpdatePhysics(float dt)
{
    m_PhysicsAccumulator += dt;
    uint32_t fixedStepCount = 0u;

    while (m_PhysicsAccumulator >= m_FixedDeltaTime
        && fixedStepCount < m_MaxPhysicsStepsPerFrame)
    {
        if (m_pFixedStepControl != nullptr && m_pFixedStepControl->BeforeStep() == false)
        {
            break;
        }

        // Fixed timestepが1 Application frame中に複数回走った場合、Physics Stateだけを連続して進めます。
        // SoftBody Mesh/GPU同期はloop終了後へ集約し、catch-up途中Stateの不要なuploadを避けます。
        {
            Diagnostics::ProfiledTraceScope trace("Physics.FixedStep", Diagnostics::DiagnosticCategory::Physics);
            OnBeforePhysicsStep();
            const auto tickBefore = m_pFixedStepControl != nullptr ? m_PhysicsWorld.GetSimulationTick() : 0;
            m_PhysicsWorld.StepSimulation(*this, m_FixedDeltaTime);
            OnAfterPhysicsStep();
            if (m_pFixedStepControl != nullptr)
            {
                m_pFixedStepControl->AfterStep(m_PhysicsWorld.GetSimulationTick() == tickBefore + 1);
            }
        }
        m_PhysicsAccumulator -= m_FixedDeltaTime;
        ++fixedStepCount;
    }

    if (fixedStepCount > 0u)
    {
        Diagnostics::ProfiledTraceScope trace("Physics.OutputSynchronization", Diagnostics::DiagnosticCategory::Physics);
        m_PhysicsWorld.SynchronizeOutputs();
    }

    // 遅いframeの遅れを全て次frameへ持ち越すと、catch-up自身が次の遅れを作り続けます。
    // 上限到達後は整数step分だけ破棄し、1step未満の端数は保持して通常時の時間積分を維持します。
    // 実験側からactionが届かなかった場合も同じ扱いとし、次frameで未実行分をまとめて消化しません。
    // Solverのdtを大きくして追いつかせないため、衝突・XPBD・Rigid/Soft反作用の順序と精度は変わりません。
    // 過負荷時はPhysicsの進行時間が実時間より短くなるため、破棄量も必ず診断へ公開します。
    float droppedTime = 0.0f;
    if (m_PhysicsAccumulator >= m_FixedDeltaTime)
    {
        const float remainder = std::fmod(m_PhysicsAccumulator, m_FixedDeltaTime);
        droppedTime = m_PhysicsAccumulator - remainder;
        m_PhysicsAccumulator = remainder;
    }

    // 0 Stepのframeも記録し、1回あたりの重さとcatch-up回数を区別できるようにします。
    CPUProfiler::Get().AddCounter("Physics.FixedStep.Count", static_cast<double>(fixedStepCount));
    Diagnostics::RecordCounter("Physics.FixedStep.Count", static_cast<double>(fixedStepCount),
        Diagnostics::DiagnosticCategory::Physics);
    CPUProfiler::Get().AddCounter("Physics.FixedStep.SimulatedMilliseconds",
        static_cast<double>(fixedStepCount) * static_cast<double>(m_FixedDeltaTime) * 1000.0);
    CPUProfiler::Get().AddCounter("Physics.FixedStep.DroppedMilliseconds", droppedTime * 1000.0);
    Diagnostics::RecordCounter("Physics.FixedStep.DroppedMilliseconds", droppedTime * 1000.0,
        Diagnostics::DiagnosticCategory::Physics);
    CPUProfiler::Get().AddCounter("Physics.FixedStep.AccumulatorMilliseconds", m_PhysicsAccumulator * 1000.0);

    // PhysicsDebugRendererには別Worldを再構築させず、このSceneが実際にStepした
    // Rigid Body PhysicsWorldを読み取り専用で関連付けます。
    ph::PhysicsDebugRenderer::BindPhysicsWorld(*this, m_PhysicsWorld.GetRigidBodyWorld());
}

void Scene::OnUpdateLayer(float dt)
{
	for (auto& layer : m_layers)
	{
		layer->OnUpdate(dt);
	}
}

void Scene::OnRender()
{
    RAVEN_PROFILE_SCOPE("Scene.Render");

    for (auto& layer : m_layers) {
        layer->OnRender();
    }
}

bool Scene::PrepareRHIMeshes(RHIDevice& device)
{
    // 同一Meshを複数Entityが共有しても、GPU Bufferの生成は1回だけにします。
    // MeshRendererComponentのMeshはshared_ptrなので、同じ実体のポインタで識別できます。
    // GPU Resourceの生成・更新はFrame記録中に行わず、呼び出し側が事前に実行してください。
    std::unordered_set<const Mesh*> preparedMeshes;
    for (auto [entity, transform, meshRenderer] : View<TransformComponent, MeshRendererComponent>())
    {
        (void)entity;
        (void)transform;
        if (meshRenderer.IsValid() == false)
        {
            continue;
        }

        const Ref<Mesh>& mesh = meshRenderer.Mesh;
        if (preparedMeshes.insert(mesh.get()).second == false)
        {
            continue;
        }

        // 同じDevice世代への再準備はMesh側で差分だけを処理します。
        if (mesh->PrepareResources(device) == false)
        {
            const Ref<MeshGeometry>& geometry = mesh->GetGeometry();
            std::cerr << "[Scene] Explicit Mesh resource creation failed. Entity="
                << entity.GetIndex()
                << ", Vertices="
                << (geometry != nullptr ? geometry->GetVertices().size() : 0u)
                << ", Indices="
                << (geometry != nullptr ? geometry->GetIndices().size() : 0u)
                << '\n';
            return false;
        }
    }
    return true;
}

void Scene::EndRenderScene(const Scene* renderedScene)
{
    // OpenGLではSurface描画後に重ね、DX12/VulkanではPrepareFrameまでのLine Queueへ登録します。
    Renderer::EndScene([renderedScene]()
    {
        ph::PhysicsDebugRenderer::RenderRegistered(renderedScene);
        AnimationDebugOverlayRenderer::RenderRegistered();
    });
}

void Scene::RenderEntities()
{
    EvaluateWorldTransforms();
#if USE_STORAGE_VERSION_2

	// TransformComponentとMeshRendererComponentを持つエンティティを取得して描画する
    for (auto [entity, transform, meshRenderer] : View<TransformComponent, MeshRendererComponent>())
    {
        //static_cast<void>(entity);

        if (meshRenderer.IsValid() == false) {
            continue;
        }

        math::Mat4 world;
        if (TryGetEvaluatedWorldMatrix(entity.GetHandle(), world) == false)
        {
            continue;
        }
        Renderer::Draw(meshRenderer.Mesh, meshRenderer.Material, world, entity.GetIndex());
    }


#else
    for (const auto& [id, meshRenderer] : m_MeshRenderers)
    {
        if (meshRenderer.IsValid() == false) {
            continue;
        }

        if (HasComponent<TransformComponent>(id) == false) {
            continue;
        }

        const auto& transform = GetComponent<TransformComponent>(id);

        Renderer::Draw(meshRenderer.Mesh, meshRenderer.Material, transform.GetTransform());

    }
#endif
}

void Scene::OnEvent(Event& e)
{
    for (auto it = m_layers.rbegin(); it != m_layers.rend(); ++it)
    {
        (*it)->OnEvent(e);
        if (e.Handled) {
            break;
        }
    }
}

void Scene::PushLayer(Scope<Layer> layer)
{
    layer->OnAttach();
    m_layers.push_back(std::move(layer));
}

void Scene::QueueDestroyEntity(Entity entity)
{
    if (IsEntityAlive(entity) == false) {
        return;
    }

    m_DestroyQueue.push_back(entity);

}

void Scene::FlushDestroyedEntities()
{
    /*for (EntityIndex entityID : m_DestroyQueue)
    {
        for (auto& entry : m_ComponentStorages)
        {
            entry.second->Remove(entityID);
        }
    }

    m_DestroyQueue.clear();*/
    for (Entity entity : m_DestroyQueue)
    {
        DestroyEntity(entity);
    }

    m_DestroyQueue.clear();
}

EntityGeneration Scene::GetEntityGeneration(EntityIndex index) const
{
    if (index == InvalidEntityIndex
        || static_cast<std::size_t>(index) >= m_EntitySlots.size()
    ) {
        throw std::out_of_range("Invalid entity index.");
    }

    return m_EntitySlots[index].Generation;
}


}
