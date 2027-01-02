#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <typeindex>
#include <utility>
#include <algorithm>
#include <array>
#include <vector>

//#include "Raven/Core/Event.h"
#include "Raven/Core/Base.h"
#include "Raven/Renderer/Layer/Layer.h"

#include "Raven/Scene/Entity.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/ComponentStorage.h"
#include "Raven/Scene/ComponentView.h"
#include "Raven/Scene/SceneTransformSystem.h"

#include "Raven/Physics/PhysicsSimulationWorld.h"

// コンポーネント汎用化
#define USE_STORAGE_VERSION_2 1
#define USE_STORAGE_VERSION_1 1

namespace Raven
{
class AnimationBatchExecutor;
class RHIDevice;
class SceneGraph;
class SceneRewindHistory;
class SceneRewindParticipant;
class SceneRewindRegistration;
struct SceneRewindParticipantList;
class SceneSnapshot;
struct SceneRewindSettings;
namespace experiment { class SceneEnvironmentAdapter; }

class Scene
{

public:

    using ComponentStorageMap = std::unordered_map< std::type_index, std::unique_ptr<IComponentStorage>>;

public:
    //Scene() = default;
    Scene();

    // ApplicationはScope<Scene>としてSceneGame等の派生Sceneを所有します。
    // 基底Sceneポインタ経由で破棄した際にも派生デストラクタを確実に呼ぶためvirtualにします。
    // SceneRewindHistoryが前方宣言のため、定義はScene.cppに置きます。
    virtual ~Scene();

    //+---------------------------------------------------------------------
    // 仮想関数
    //+---------------------------------------------------------------------
    // GLリソース、Entity生成、Texture/Shader読み込み
    virtual void OnCreate();
	// GLリソース解放、Entity破棄、Texture/Shader解放
    virtual void OnDestroy();
    // 入力、物理演算、ゲームロジックなど
    virtual void OnUpdate(float dt);
    // 描画処理
    virtual void OnRender();
    virtual void OnEvent(Event& e);

    //+---------------------------------------------------------------------
    // メンバ関数
    //+---------------------------------------------------------------------
    void PushLayer(Scope<Layer> layer);

    // Scene-owned Layerを型で検索します。返却pointerはScene lifetime中だけ有効です。
    // Application Overlayは毎Frame Active Sceneから再取得し、Scene交換を跨いで保持しないでください。
    template <class T>
    T* FindLayer();

    template <class T>
    const T* FindLayer() const;

    void RenderEntities();
    static void EndRenderScene(const Scene* renderedScene = nullptr);

    // Explicit RHI描画のFrame開始前に、Entityが共有するMeshのGPU Bufferを準備します。
    // SceneはBackendを知らず、呼び出し側がScene Contextと同じDeviceを渡します。
    // Backend/Context切替時は新しいDeviceで再実行してください。
    // falseは一部Meshの準備失敗を示し、描画Frameを開始してはいけません。
    bool PrepareRHIMeshes(RHIDevice& device);

    Entity CreateEntity(const std::string& name = "Entity");
    void DestroyEntity(Entity entity);

    // HandleはこのScene内の識別子です。Scene所属は呼び出し側で確認します。
    // 循環と破棄済みHandleを拒否して親子関係を更新します。
    bool CanSetEntityParent(EntityHandle child, EntityHandle parent) const;
    bool CanSetEntityParent(EntityHandle child, EntityHandle parent, ReparentTransformMode mode) const;
    bool SetEntityParent(EntityHandle child, EntityHandle parent);
    bool SetEntityParent(EntityHandle child, EntityHandle parent, ReparentTransformMode mode);
    // Editorが保存済みLocalと親を同時に復元する、検証付きの原子的な操作です。
    bool CanSetEntityParentAndLocal(EntityHandle child, EntityHandle parent, const TransformComponent& local) const;
    bool SetEntityParentAndLocal(EntityHandle child, EntityHandle parent, const TransformComponent& local);
    bool EnableLocalTransform(EntityHandle handle, ReparentTransformMode mode = ReparentTransformMode::KeepWorld);
    bool DisableLocalTransform(EntityHandle handle);
    bool SetLocalTransform(EntityHandle handle, const TransformComponent& local);
    bool SetWorldTransform(EntityHandle handle, const TransformComponent& world);
    bool EvaluateWorldTransforms();
    bool TryGetEntityWorldMatrix(EntityHandle handle, math::Mat4& world);
    // EvaluateWorldTransforms後、構造/Transform変更のない描画バッチ専用。
    bool TryGetEvaluatedWorldMatrix(EntityHandle handle, math::Mat4& world) const;
    uint64_t GetWorldTransformRecomputationCount() const;
    EntityHandle GetEntityParent(EntityHandle child) const;
    bool DetachEntity(EntityHandle child);
    std::vector<EntityHandle> GetEntityChildren(EntityHandle parent) const;
    std::vector<EntityHandle> GetEntityAncestors(EntityHandle child) const;
    std::vector<EntityHandle> GetEntityDescendants(EntityHandle root) const;

    // Editorが復元できない未知のComponentを持つEntityの削除を防ぎます。
    bool CanSnapshotEntityComponents(EntityHandle handle) const;

    // SceneSnapshotから復元した回数です。復元するとEntityの世代番号も過去へ戻るため、
    // 復元前のHandleが、復元後に作られた別のEntityと同じ値になる場合があります。
    // Frameを跨いでHandleを保持する側は、この値も一緒に保持し、変わっていればHandleを捨ててください。
    uint64_t GetSnapshotRestoreCount() const;

    //+---------------------------------------------------------------------
    // 巻き戻し（Muninn）
    //+---------------------------------------------------------------------
    // 有効にすると、停止中を除くOnUpdate()の最後に毎回状態を保存します。既定は無効です。
    // 有効中に呼ぶと、以前の履歴を捨てて新しい設定で始めます。上限が0の場合はfalseを返して何もしません。
    // OnDestroy()で無効に戻ります。
    bool EnableRewind(const SceneRewindSettings& settings);
    void DisableRewind();
    // 次のOnUpdate()の先頭で、framesAgoフレーム前の状態へ戻します。0は最後に保存した状態です。
    // 無効の場合と、履歴に残っていない場合はfalseを返します。
    bool RequestRewind(std::size_t framesAgo);
    // 次のOnUpdate()から確認モードに入り、framesAgoフレーム前を表示します。別のフレームへ何度でも移れます。
    // 確認中はゲーム処理、アニメーション、物理、Sceneが所有するLayerの更新と、状態の保存を止めます。描画は続きます。
    // 無効の場合と、履歴に残っていない場合はfalseを返します。
    bool RequestRewindPreview(std::size_t framesAgo);
    // 確認中のフレームから更新を再開します。それより後の履歴は捨てます。確認モードでない場合はfalseを返します。
    bool ResumeFromRewindPreview();
    // 最後に保存した状態へ戻して更新を再開します。履歴は捨てません。確認モードでない場合はfalseを返します。
    bool CancelRewindPreview();
    // 確認モードの間はtrueです。キー入力でSceneの状態を変えるLayerは、この間は処理しないでください。
    bool IsRewindPreviewing() const;
    // 無効の場合はnullptrです。保存量や拒否された理由の確認に使います。
    const SceneRewindHistory* GetRewindHistory() const;
    // Layerなどが独自に持つ値も、このSceneと一緒に保存・復元します。参照先は戻り値より長く生存させてください。
    // 登録した一覧が保存時と異なる場合は、値の一部だけが戻ることを避けるため、復元全体を拒否します。
    [[nodiscard]] SceneRewindRegistration RegisterRewindParticipant(SceneRewindParticipant& participant);

    void QueueDestroyEntity(Entity entity);
    void FlushDestroyedEntities();

    // ========================================================================
    // Physics World Access
    // ========================================================================
    // Sceneは上位PhysicsSimulationWorldを所有しますが、既存ゲームコードからの
    // RayCast / AddImpulse / QueryAABBなどは従来どおりRigid Body PhysicsWorld経由で
    // 利用できるよう、GetPhysicsWorld()を互換APIとして維持します。
    const ph::PhysicsWorld& GetPhysicsWorld() const;
    ph::PhysicsWorld& GetPhysicsWorld();

    // General Physics側のDomain Registryや将来のCoupling制御へアクセスする明示APIです。
    // 既存Rigid Body利用側はGetPhysicsWorld()を使い続け、上位Worldが必要なSystemだけが
    // このAccessorを使用することで依存範囲を限定します。
    const ph::PhysicsSimulationWorld& GetPhysicsSimulationWorld() const { return m_PhysicsWorld; }
    ph::PhysicsSimulationWorld& GetPhysicsSimulationWorld() { return m_PhysicsWorld; }

    // 1描画frameが物理catch-upだけで占有されないようにする実行予算です。
    // fixed dtやSolver反復数とは独立し、上限超過時は整数step分の遅れだけを破棄します。
    void SetMaxPhysicsStepsPerFrame(uint32_t count) { m_MaxPhysicsStepsPerFrame = std::max(1u, count); }
    uint32_t GetMaxPhysicsStepsPerFrame() const { return m_MaxPhysicsStepsPerFrame; }
    float GetFixedPhysicsDeltaTime() const { return m_FixedDeltaTime; }

    // Animationの評価をJobSystemへ割り当てます。既定のnullptrでは逐次評価します。
    // 借用なので、解除するかSceneの更新を終えるまで生存させてください。
    void SetAnimationBatchExecutor(AnimationBatchExecutor* pExecutor) { m_pAnimationBatchExecutor = pExecutor; }

    //+---------------------------------------------------------------------
    // テンプレート
    //+---------------------------------------------------------------------
    // Index APIは現在のSlotの生存だけを検証します。Index単独では世代とScene所属を
    // 復元できないため、保存した参照やScene外の呼び出しにはEntity経由のAPIを使います。
    // StorageはSceneが所有し、Entity/ComponentViewはSceneの寿命を延ばしません。
    template <class T, class... Args>
    T& AddComponent(EntityIndex index, Args&&... args);

    template <class T>
    T& GetComponent(EntityIndex index);

    template <class T>
    const T& GetComponent(EntityIndex index) const;

    template <class T>
    bool HasComponent(EntityIndex index) const;

    template <class T>
    bool RemoveComponent(EntityIndex index);

    template<class T>
    T* TryGetComponent(EntityIndex index);

    template<class T>
    const T* TryGetComponent(EntityIndex index) const;

    template<class... Components>
    ComponentView<Components...> View(ComponentViewStatistics* statistics = nullptr);

protected:
    std::vector<Scope<Layer>> m_layers;

protected:

    virtual void OnUpdateGame(float dt) {}

    // 固定ステップが実行される場合だけ呼び、同一フレーム内の複数ステップにも対応します。
    virtual void OnBeforePhysicsStep() {}
    virtual void OnAfterPhysicsStep() {}
    // Game Logic後にSimulation更新を継続するかを派生Sceneが決定します。
    // Pause Menu等はUI入力を処理した後、Animation/Physics/Layerだけを停止できます。
    virtual bool ShouldUpdateSimulation() const { return true; }

private:

    friend class SceneGraph;
    friend class SceneTransformSystem;
    friend class SceneSnapshot;
    template<class...> friend class ComponentView;
#ifndef NDEBUG
    // Storageの破棄前に更新し、古いViewが解放済みStorageのVersionを読まないようにします。
    uint64_t m_ViewLifetimeVersion = 0;
#endif
    // SceneSnapshotが保存元を識別する番号です。Sceneのアドレスは破棄後に再利用され得るため使いません。
    // OnDestroy()でも更新し、終了したSceneへ過去の状態が戻ることを防ぎます。
    static uint64_t CreateSnapshotLifetimeId();
    uint64_t m_SnapshotLifetimeId = CreateSnapshotLifetimeId();
    uint64_t m_SnapshotRestoreCount = 0;
    bool CanUseLocalTransform(EntityIndex index) const;
    bool CanRemoveTransform(EntityIndex index) const;
    SceneTransformSystem m_TransformSystem;

    struct EntitySlot
    {
        EntityGeneration Generation = 0;
        bool Alive = false;
    };

    // 各Entity IndexのGenerationと生存状態
    std::vector<EntitySlot> m_EntitySlots;

    // 破棄され、再利用可能なIndex
    std::vector<EntityIndex> m_FreeEntityIndices;

    //std::vector<EntityIndex> m_DestroyQueue;
    //Destroy QueueにIndexだけを保存すると、同じIndexが再利用された後に誤って新しいEntityを破棄する危険があります。
    //そのため、キューにはEntityハンドル全体を保存します。
    std::vector<Entity> m_DestroyQueue;

    // Sceneは個別Physics Domainを直接所有せず、上位Worldを所有します。
    // Phase 0では内部にRigid Body PhysicsWorldだけを保持し、既存挙動をそのまま委譲します。
    ph::PhysicsSimulationWorld m_PhysicsWorld;

    float m_PhysicsAccumulator = 0.0f;
    float m_FixedDeltaTime = 1.0f / 60.0f;
    uint32_t m_MaxPhysicsStepsPerFrame = 4u;

private:

    template<class>
    inline static constexpr bool AlwaysFalse = false;

    template<class T>
    ComponentStorage<T>& GetStorage();

    template<class T>
    const ComponentStorage<T>& GetStorage() const;

    // Storageがなければ生成する
    template<class T>
    ComponentStorage<T>& GetOrCreateStorage();

    //  Storageがなければnullptrを返す
    template<class T>
    ComponentStorage<T>* FindStorage();

    template<class T>
    const ComponentStorage<T>* FindStorage() const;

private:

    friend class experiment::SceneEnvironmentAdapter;
    class FixedStepControl
    {
    public:
        virtual ~FixedStepControl() = default;
        virtual bool BeforeStep() = 0;
        virtual void AfterStep(bool didAdvance) = 0;
    };

    // 制御の借用はOnUpdate呼び出し中だけ有効。通常のScene更新と同じ仮想入口を経由する。
    bool UpdateWithFixedStepControl(float dt, FixedStepControl& control);
    FixedStepControl* m_pFixedStepControl = nullptr;

    void ApplyRewindRequest();
    void CaptureRewindFrame();
	void OnUpdatePhysics(float dt);
    void OnUpdateLayer(float dt);
    
public:

    bool IsEntityAlive(EntityIndex index, EntityGeneration generation) const;
    bool IsEntityAlive(EntityHandle handle) const;
    bool IsEntityAlive(Entity entity) const;

    EntityGeneration GetEntityGeneration(EntityIndex index) const;

private:
    EntityIndex m_NextEntityIndex = 1;
    ComponentStorageMap m_ComponentStorages;
    std::unique_ptr<SceneRewindHistory> m_RewindHistory;
    std::shared_ptr<SceneRewindParticipantList> m_RewindParticipants;
    AnimationBatchExecutor* m_pAnimationBatchExecutor = nullptr;
};

}

#include "Raven/Scene/Scene.inl"
