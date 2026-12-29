#include "Raven/Scene/Tests/SceneSnapshotSelfTests.h"
#include "Raven/Physics/Astro/Gravity/DirectGravitySolver.h"
#include "Raven/Physics/Collision/BroadPhase.inl"
#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Physics/SoftBody/SoftBodySolver.h"
#include "Raven/Scene/SceneSnapshot.h"

#include <cstring>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Raven::tests
{
namespace
{
using ProxyMap = std::unordered_map<uint64_t, uint32_t>;
ProxyMap& GetProxyMap(ph::BroadPhase& broadPhase);

// 標準ライブラリによって変わるハッシュ表の列挙順を、どの環境でも意図的に変えられるようにします。
template <ProxyMap ph::BroadPhase::* Member>
struct ProxyMapAccess
{
    friend ProxyMap& GetProxyMap(ph::BroadPhase& broadPhase) { return broadPhase.*Member; }
};
template struct ProxyMapAccess<&ph::BroadPhase::m_Proxies>;

struct SnapshotLateComponent
{
    int Value = 0;
};

struct SnapshotOwnedComponent
{
    std::unique_ptr<int> Value;
};

struct SnapshotSharedComponent
{
    std::shared_ptr<int> Value;
};

// 復元の途中でメモリ不足などが起きた場合を再現します。
struct SnapshotThrowingComponent
{
    SnapshotThrowingComponent() = default;
    SnapshotThrowingComponent(const SnapshotThrowingComponent& other) : Value(other.Value)
    {
        ThrowIfRequested();
    }
    SnapshotThrowingComponent& operator=(const SnapshotThrowingComponent& other)
    {
        ThrowIfRequested();
        Value = other.Value;
        return *this;
    }
    static void ThrowIfRequested()
    {
        if (s_ShouldThrow == true)
        {
            throw std::runtime_error("copy failure");
        }
    }

    static bool s_ShouldThrow;
    int Value = 0;
};
bool SnapshotThrowingComponent::s_ShouldThrow = false;

void Require(bool condition, const char* pMessage)
{
    if (condition == false)
    {
        throw std::runtime_error(std::string("Scene snapshot self-test failed: ") + pMessage);
    }
}

void AppendVector(std::string& text, const math::Vec3& value)
{
    // 許容誤差を設けず、ビット単位で比較します。
    char bytes[sizeof(float) * 3u];
    std::memcpy(bytes, &value.x, sizeof(float));
    std::memcpy(bytes + sizeof(float), &value.y, sizeof(float));
    std::memcpy(bytes + sizeof(float) * 2u, &value.z, sizeof(float));
    text.append(bytes, sizeof(bytes));
}

// 公開APIから見える状態を1つの文字列にまとめます。Viewの順序もStorageの状態として含みます。
std::string ReadScene(Scene& scene)
{
    std::string text;
    for (auto [entity, tag, transform] : scene.View<TagComponent, TransformComponent>())
    {
        text += std::to_string(entity.GetHandle().Value()) + ":" + tag.Tag + ":";
        AppendVector(text, transform.Position);
        AppendVector(text, transform.Scale);
        text += std::to_string(scene.GetEntityParent(entity.GetHandle()).Value());
        const auto* pLocal = scene.TryGetComponent<LocalTransformComponent>(entity.GetIndex());
        if (pLocal != nullptr)
        {
            AppendVector(text, pLocal->Value.Position);
        }
        math::Mat4 world = math::Mat4::Identity();
        const bool isEvaluated = scene.TryGetEvaluatedWorldMatrix(entity.GetHandle(), world);
        text += isEvaluated ? "evaluated;" : "stale;";
    }
    for (auto [entity, late] : scene.View<SnapshotLateComponent>())
    {
        text += std::to_string(entity.GetHandle().Value()) + "=" + std::to_string(late.Value) + ";";
    }
    return text;
}

void TestEntitiesAndComponents()
{
    Scene scene;
    Entity first = scene.CreateEntity("First");
    Entity second = scene.CreateEntity("Second");
    Entity released = scene.CreateEntity("Released");
    scene.DestroyEntity(released);
    scene.GetComponent<TransformComponent>(first.GetIndex()).Position = math::Vec3{ 1.0f, 2.0f, 3.0f };
    Entity queued = scene.CreateEntity("Queued");
    scene.QueueDestroyEntity(queued);
    const std::string expected = ReadScene(scene);

    SceneSnapshot snapshot;
    Require(snapshot.IsCaptured() == false, "a new snapshot is empty");
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the scene is captured");

    scene.DestroyEntity(first);
    Entity reused = scene.CreateEntity("Reused");
    Require(reused.GetIndex() == first.GetIndex(), "the index is reused after destruction");
    scene.FlushDestroyedEntities();
    scene.RemoveComponent<TransformComponent>(second.GetIndex());
    // 保存後に初めて使う型のStorageも、復元で空に戻る必要があります。
    scene.AddComponent<SnapshotLateComponent>(second.GetIndex(), SnapshotLateComponent{ 7 });
    Require(ReadScene(scene) != expected, "the scene changed after the capture");

    Require(snapshot.Restore(scene).IsSucceeded() == true, "the scene is restored");
    Require(ReadScene(scene) == expected, "the captured state is restored");
    Require(scene.IsEntityAlive(first) == true, "the destroyed entity is alive again");
    Require(scene.IsEntityAlive(reused) == false, "the entity created later is gone");
    Require(scene.HasComponent<SnapshotLateComponent>(second.GetIndex()) == false, "a late component type is emptied");
    scene.FlushDestroyedEntities();
    Require(scene.IsEntityAlive(queued) == false, "the destroy queue is restored");

    // 保存した内容は、復元後の変更の影響を受けません。
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the snapshot can be restored again");
    Require(ReadScene(scene) == expected, "the second restore gives the same state");
    Require(scene.GetSnapshotRestoreCount() == 2u, "each restore is counted");
}

void TestHierarchy()
{
    Scene scene;
    Entity root = scene.CreateEntity("Root");
    Entity other = scene.CreateEntity("Other");
    Entity child = scene.CreateEntity("Child");
    scene.GetComponent<TransformComponent>(root.GetIndex()).Position = math::Vec3{ 5.0f, 0.0f, 0.0f };
    Require(scene.SetEntityParent(child.GetHandle(), root.GetHandle()) == true, "the child is attached");
    Require(scene.EnableLocalTransform(child.GetHandle()) == true, "the local transform is enabled");
    Require(scene.EvaluateWorldTransforms() == true, "the transforms are evaluated");
    math::Mat4 savedWorld = math::Mat4::Identity();
    Require(scene.TryGetEntityWorldMatrix(child.GetHandle(), savedWorld) == true, "the world matrix exists");
    const std::string expected = ReadScene(scene);

    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the hierarchy is captured");
    Require(scene.SetEntityParent(child.GetHandle(), other.GetHandle()) == true, "the child is moved");
    scene.DestroyEntity(root);
    Require(scene.EvaluateWorldTransforms() == true, "the changed transforms are evaluated");

    Require(snapshot.Restore(scene).IsSucceeded() == true, "the hierarchy is restored");
    Require(ReadScene(scene) == expected, "the parent and the transform cache are restored");
    Require(scene.GetEntityParent(child.GetHandle()) == root.GetHandle(), "the original parent is restored");
    Require(scene.EvaluateWorldTransforms() == true, "the restored transforms are evaluated");
    math::Mat4 world = math::Mat4::Identity();
    Require(scene.TryGetEntityWorldMatrix(child.GetHandle(), world) == true, "the restored world matrix exists");
    Require(std::memcmp(&world, &savedWorld, sizeof(world)) == 0, "the restored world matrix is identical");
}

void TestRejection()
{
    Scene scene;
    Entity entity = scene.CreateEntity("Before");
    SceneSnapshot snapshot;
    Require(snapshot.Restore(scene).Result == SceneSnapshotResult::NotCaptured, "an empty snapshot is rejected");
    Require(scene.GetSnapshotRestoreCount() == 0u, "a rejected restore is not counted");
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the scene is captured");
    const std::string expected = ReadScene(scene);

    scene.GetComponent<TagComponent>(entity.GetIndex()).Tag = "After";
    scene.AddComponent<SnapshotOwnedComponent>(entity.GetIndex()).Value = std::make_unique<int>(3);
    const std::string changed = ReadScene(scene);
    const SceneSnapshotStatus status = snapshot.Capture(scene);
    Require(status.Result == SceneSnapshotResult::NonCopyableComponent, "a move-only component is rejected");
    Require(status.pComponentName != nullptr
        && std::strcmp(status.pComponentName, typeid(SnapshotOwnedComponent).name()) == 0,
        "the rejected component type is reported");
    Require(ReadScene(scene) == changed, "a rejected capture keeps the scene");
    Require(*scene.GetComponent<SnapshotOwnedComponent>(entity.GetIndex()).Value == 3, "the owned value is kept");

    // 以前の保存内容は残り、保存時になかったコピー不可のComponentは復元で取り除かれます。
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the previous capture is still valid");
    Require(ReadScene(scene) == expected, "the previous capture is restored");
    Require(scene.HasComponent<SnapshotOwnedComponent>(entity.GetIndex()) == false, "the move-only component is removed");
    Require(snapshot.Capture(scene).IsSucceeded() == true, "an empty move-only storage is accepted");

    Scene otherScene;
    otherScene.CreateEntity("Other");
    const std::string otherState = ReadScene(otherScene);
    Require(snapshot.Restore(otherScene).Result == SceneSnapshotResult::DifferentScene, "another scene is rejected");
    Require(ReadScene(otherScene) == otherState, "the other scene is unchanged");

    scene.OnDestroy();
    Require(snapshot.Restore(scene).Result == SceneSnapshotResult::DifferentScene, "a finished scene is rejected");
    Require(scene.IsEntityAlive(entity) == false, "a finished scene is not revived");

    Require(snapshot.Capture(otherScene).IsSucceeded() == true, "the snapshot is reused for another scene");
    otherScene.CreateEntity("Later");
    Require(snapshot.Restore(otherScene).IsSucceeded() == true, "the reused snapshot is restored");
    Require(ReadScene(otherScene) == otherState, "the reused snapshot holds the new scene");
}

void TestWorkspace()
{
    Scene scene;
    Entity entity = scene.CreateEntity("Saved");
    auto resource = std::make_shared<int>(1);
    SceneSnapshot snapshot;
    SceneSnapshot workspace;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the scene is captured");
    Require(workspace.Capture(scene).IsSucceeded() == true, "the workspace holds another capture");
    const std::string expected = ReadScene(scene);
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        scene.GetComponent<TagComponent>(entity.GetIndex()).Tag = "Changed";
        scene.AddComponent<SnapshotSharedComponent>(entity.GetIndex()).Value = resource;
        Require(snapshot.Restore(scene, workspace).IsSucceeded() == true, "the scene is restored with a workspace");
        Require(ReadScene(scene) == expected, "the workspace does not change the result");
        Require(workspace.IsCaptured() == false, "a used workspace cannot be restored");
        Require(resource.use_count() == 1, "the workspace does not keep discarded components");
    }
    Require(snapshot.Restore(scene, snapshot).IsSucceeded() == true, "a snapshot can be passed as its own workspace");
    Require(snapshot.IsCaptured() == true, "the snapshot is kept");
    Require(workspace.Capture(scene).IsSucceeded() == true, "a used workspace can capture again");
    Require(workspace.Restore(scene).IsSucceeded() == true, "the reused workspace is restored");
    Require(ReadScene(scene) == expected, "the reused workspace holds the state");
}

void TestCopyFailure()
{
    Scene scene;
    Entity entity = scene.CreateEntity("Before");
    scene.AddComponent<SnapshotThrowingComponent>(entity.GetIndex()).Value = 1;
    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the throwing component is captured");
    scene.GetComponent<TagComponent>(entity.GetIndex()).Tag = "After";
    scene.GetComponent<SnapshotThrowingComponent>(entity.GetIndex()).Value = 2;
    // 失敗した復元は、物理の状態も変えません。
    const math::Vec3 changedGravity{ 0.0f, -1.0f, 0.0f };
    const math::Vec3 savedGravity = scene.GetPhysicsWorld().GetGravity();
    scene.GetPhysicsWorld().SetGravity(changedGravity);
    const std::string changed = ReadScene(scene);

    const auto throws = [](auto&& action)
    {
        SnapshotThrowingComponent::s_ShouldThrow = true;
        bool isThrown = false;
        try
        {
            action();
        }
        catch (const std::runtime_error&)
        {
            isThrown = true;
        }
        SnapshotThrowingComponent::s_ShouldThrow = false;
        return isThrown;
    };
    Require(throws([&]() { snapshot.Restore(scene); }) == true, "the copy failure is reported by the restore");
    Require(ReadScene(scene) == changed, "a failed restore keeps the scene");
    Require(scene.GetComponent<SnapshotThrowingComponent>(entity.GetIndex()).Value == 2, "a failed restore keeps values");
    Require(scene.GetPhysicsWorld().GetGravity() == changedGravity, "a failed restore keeps the physics state");
    Require(scene.GetSnapshotRestoreCount() == 0u, "a failed restore is not counted");
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the snapshot survives a failed restore");
    Require(scene.GetPhysicsWorld().GetGravity() == savedGravity, "the physics state is restored");
    Require(scene.GetComponent<SnapshotThrowingComponent>(entity.GetIndex()).Value == 1, "the value is restored");

    Require(throws([&]() { snapshot.Capture(scene); }) == true, "the copy failure is reported by the capture");
    Require(snapshot.IsCaptured() == false, "a failed capture cannot be restored");
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the snapshot is usable after a failed capture");
}

// 1フレームの時間が固定ステップの整数倍ではない場合も、端数時間を含めて同じ結果になることを確認します。
void TestSceneUpdateReplay()
{
    constexpr int FrameCount = 40;
    Scene scene;
    const float frameTime = scene.GetFixedPhysicsDeltaTime() * 0.7f;
    Entity body = scene.CreateEntity("Falling");
    scene.AddComponent<RigidBodyComponent>(body.GetIndex()).SetMass(1.0f);
    scene.AddComponent<ColliderComponent>(body.GetIndex());
    scene.OnUpdate(frameTime);
    scene.OnUpdate(frameTime);
    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the updated scene is captured");
    const std::string saved = ReadScene(scene);
    std::vector<std::string> reference;
    for (int frame = 0; frame < FrameCount; ++frame)
    {
        scene.OnUpdate(frameTime);
        reference.push_back(ReadScene(scene));
    }
    Require(reference.back() != saved, "the body falls");
    // 端数だけを変えた状態から復元し、偶然の一致を避けます。
    scene.OnUpdate(frameTime * 0.5f);
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the updated scene is restored");
    // 物理の番号と時刻は、剛体の観測が次のStepで記録する値から読みます。
    const auto readClock = [&scene, body]()
    {
        ph::PhysicsSimulationWorld& world = scene.GetPhysicsSimulationWorld();
        Require(world.EnableRigidBodyObservation(scene, body, 1u) == true, "the observation is enabled");
        world.StepSimulation(scene, scene.GetFixedPhysicsDeltaTime());
        const auto interval = world.GetRigidBodyObservation(scene);
        Require(interval.has_value() == true && interval->m_Before.has_value() == true, "the step is observed");
        const auto context = interval->m_Before->m_Snapshot.GetStamp().m_Context;
        world.DisableRigidBodyObservation();
        return context;
    };
    const auto clock = readClock();
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the updated scene is restored again");
    const auto repeatedClock = readClock();
    Require(repeatedClock.m_Tick == clock.m_Tick, "the physics tick is restored");
    Require(repeatedClock.m_TimeSeconds == clock.m_TimeSeconds, "the physics time is restored");
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the updated scene is restored for the replay");
    for (const std::string& expected : reference)
    {
        scene.OnUpdate(frameTime);
        Require(ReadScene(scene) == expected, "the scene update is reproduced frame by frame");
    }
}

std::shared_ptr<ph::GridThermalCoupling> CreateGridThermal()
{
    const ph::DenseSDFGrid grid{ { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, { 2u, 2u, 2u } };
    const std::vector<double> temperatures(grid.GetVoxelCount(), 300.0);
    auto field = ph::GridTemperatureField::Create(grid, 1000.0, 1.0, temperatures);
    Require(field.has_value() == true, "the temperature grid is created");
    return std::make_shared<ph::GridThermalCoupling>(std::move(*field));
}

void TestUnsupportedPhysics()
{
    const auto requireRejected = [](const SceneSnapshotStatus& status, const char* pName)
    {
        Require(status.Result == SceneSnapshotResult::UnsupportedPhysics, "unsupported physics is rejected");
        Require(status.pPhysicsFeatureName != nullptr && std::strcmp(status.pPhysicsFeatureName, pName) == 0,
            "the unsupported physics feature is reported");
    };
    Scene scene;
    Entity entity = scene.CreateEntity("Body");
    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "a rigid body scene is captured");

    ph::SoftBodySolver solver;
    ph::PhysicsSimulationWorld& world = scene.GetPhysicsSimulationWorld();
    Require(world.GetSoftBodyWorld().RegisterSolver(solver) == true, "the soft body solver is registered");
    requireRejected(snapshot.Capture(scene), "SoftBody");
    scene.GetComponent<TagComponent>(entity.GetIndex()).Tag = "Changed";
    const std::string changed = ReadScene(scene);
    requireRejected(snapshot.Restore(scene), "SoftBody");
    Require(ReadScene(scene) == changed, "a rejected restore keeps the scene");
    world.GetSoftBodyWorld().UnregisterSolver(solver);

    Require(world.EnableRigidBodyObservation(scene, entity, 1u) == true, "the observation is enabled");
    requireRejected(snapshot.Capture(scene), "ConservationObservation");
    world.DisableRigidBodyObservation();

    ph::DirectGravitySolver customGravity;
    ph::AstroWorld& astro = world.GetAstroWorld();
    astro.SetGravitySolver(&customGravity);
    requireRejected(snapshot.Capture(scene), "Astro");
    astro.SetGravitySolver(nullptr);

    // GPUを使わずに判定だけを確認するため、参照しないアドレスを渡します。
    const auto grid = std::make_shared<int>(0);
    auto thermal = CreateGridThermal();
    thermal->SetGPUFluid(std::shared_ptr<ph::GPUGridFluid>(grid, reinterpret_cast<ph::GPUGridFluid*>(grid.get())));
    world.SetGridThermalCoupling(thermal);
    requireRejected(snapshot.Capture(scene), "Thermal");
    world.SetGridThermalCoupling(nullptr);
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the scene is restored after the features are removed");
}

void TestHandlesAndSharedReferences()
{
    Scene scene;
    Entity owner = scene.CreateEntity("Owner");
    auto resource = std::make_shared<int>(5);
    scene.AddComponent<SnapshotSharedComponent>(owner.GetIndex()).Value = resource;
    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the scene is captured");
    Require(resource.use_count() == 3, "the snapshot shares the resource");
    scene.DestroyEntity(owner);
    Require(resource.use_count() == 2, "the snapshot keeps the resource alive");
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the scene is restored");
    Require(scene.GetComponent<SnapshotSharedComponent>(owner.GetIndex()).Value == resource, "the reference is restored");
    // 参照先の値は保存の対象外です。
    *resource = 6;
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the scene is restored again");
    Require(*scene.GetComponent<SnapshotSharedComponent>(owner.GetIndex()).Value == 6, "the shared value is not rewound");
    snapshot.Clear();
    Require(resource.use_count() == 2, "clearing the snapshot releases the resource");

    // 捨てた未来のHandleは、復元後に作ったEntityと同じ値になり得ます。復元回数で区別します。
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the scene is captured again");
    const Entity discarded = scene.CreateEntity("Discarded");
    const uint64_t restoreCount = scene.GetSnapshotRestoreCount();
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the later entity is discarded");
    const Entity created = scene.CreateEntity("Created");
    Require(discarded.GetHandle() == created.GetHandle(), "the discarded handle value is issued again");
    Require(scene.GetSnapshotRestoreCount() != restoreCount, "the restore count tells the handles apart");
}

void TestViewInvalidation()
{
#ifndef NDEBUG
    Scene scene;
    scene.CreateEntity("Viewed");
    SceneSnapshot snapshot;
    Require(snapshot.Capture(scene).IsSucceeded() == true, "the scene is captured");
    auto view = scene.View<TagComponent>();
    Require(snapshot.Restore(scene).IsSucceeded() == true, "the scene is restored");
    bool isRejected = false;
    try
    {
        view.Size();
    }
    catch (const std::logic_error&)
    {
        isRejected = true;
    }
    Require(isRejected == true, "a view acquired before the restore is rejected");
#endif
}

// 複製したBroadPhaseのハッシュ表の列挙順が元と違っても、同じ順序の衝突候補を返すことを確認します。
void TestBroadPhaseOrder()
{
    constexpr int BodyCount = 24;
    constexpr int StepCount = 20;
    constexpr int RespawnInterval = 4;
    constexpr std::size_t LargeBucketCount = 4099u;
    Scene scene;
    std::vector<Entity> bodies;
    const auto spawn = [&](int index)
    {
        Entity body = scene.CreateEntity("Body");
        scene.AddComponent<ColliderComponent>(body.GetIndex());
        const float offset = static_cast<float>(index);
        scene.GetComponent<TransformComponent>(body.GetIndex()).Position = { offset * 0.3f, offset * 0.1f, 0.0f };
        bodies.push_back(body);
    };
    for (int index = 0; index < BodyCount; ++index)
    {
        spawn(index);
    }
    ph::BroadPhase original;
    std::vector<ph::BroadPhasePair> pairs;
    original.ComputePairs(scene, pairs);
    ph::BroadPhase copied = original;
    GetProxyMap(copied).rehash(LargeBucketCount);
    const auto readOrder = [](const ProxyMap& proxies)
    {
        std::vector<uint64_t> order;
        for (const auto& [entityValue, proxyId] : proxies)
        {
            static_cast<void>(proxyId);
            order.push_back(entityValue);
        }
        return order;
    };
    // 列挙順が同じ標準ライブラリでも試験になるよう、逆順に登録し直します。
    if (readOrder(GetProxyMap(original)) == readOrder(GetProxyMap(copied)))
    {
        const ProxyMap source = GetProxyMap(copied);
        const std::vector<uint64_t> order = readOrder(source);
        ProxyMap reversed(LargeBucketCount);
        for (auto iterator = order.rbegin(); iterator != order.rend(); ++iterator)
        {
            reversed.emplace(*iterator, source.at(*iterator));
        }
        GetProxyMap(copied).swap(reversed);
    }
    Require(readOrder(GetProxyMap(original)) != readOrder(GetProxyMap(copied)), "the hash table orders differ");

    std::vector<ph::BroadPhasePair> copiedPairs;
    for (int step = 0; step < StepCount; ++step)
    {
        if (step % RespawnInterval == RespawnInterval - 1)
        {
            // まとめて破棄してから作り直し、Treeの形も順序に依存しないことを確認します。
            // 空きNodeは次の作成で再利用されるため、繰り返します。
            for (const Entity body : bodies)
            {
                if (body.GetIndex() % 3u != 0u)
                {
                    scene.DestroyEntity(body);
                }
            }
            std::erase_if(bodies, [&scene](Entity body) { return scene.IsEntityAlive(body) == false; });
            for (int index = 0; index < BodyCount / 2; ++index)
            {
                spawn(index);
            }
        }
        original.ComputePairs(scene, pairs);
        copied.ComputePairs(scene, copiedPairs);
        Require(pairs.empty() == false, "the bodies overlap");
        Require(pairs.size() == copiedPairs.size(), "the copied broad phase returns the same pair count");
        for (std::size_t index = 0u; index < pairs.size(); ++index)
        {
            Require(pairs[index].A == copiedPairs[index].A && pairs[index].B == copiedPairs[index].B,
                "the copied broad phase returns the pairs in the same order");
        }
    }
}

void ApplyRandomOperation(Scene& scene, std::mt19937& random)
{
    std::vector<Entity> entities;
    for (auto [entity, tag] : scene.View<TagComponent>())
    {
        static_cast<void>(tag);
        entities.push_back(entity);
    }
    // 標準の分布は実装ごとに結果が異なるため、乱数の値を直接使います。
    const auto pick = [&]() { return entities[random() % entities.size()]; };
    const unsigned int operation = random() % 7u;
    if (operation == 0u || entities.size() < 4u)
    {
        scene.CreateEntity("Entity" + std::to_string(random() % 100u));
    }
    else if (operation == 1u)
    {
        scene.DestroyEntity(pick());
    }
    else if (operation == 2u)
    {
        scene.QueueDestroyEntity(pick());
    }
    else if (operation == 3u)
    {
        scene.FlushDestroyedEntities();
    }
    else if (operation == 4u)
    {
        const Entity child = pick();
        const Entity parent = pick();
        scene.SetEntityParent(child.GetHandle(), parent.GetHandle());
    }
    else if (operation == 5u)
    {
        const EntityIndex index = pick().GetIndex();
        if (scene.RemoveComponent<SnapshotLateComponent>(index) == false)
        {
            scene.AddComponent<SnapshotLateComponent>(index, SnapshotLateComponent{ static_cast<int>(random() % 100u) });
        }
    }
    else
    {
        const math::Vec3 position{ static_cast<float>(random() % 100u), 1.0f, 2.0f };
        scene.GetComponent<TransformComponent>(pick().GetIndex()).Position = position;
        scene.EvaluateWorldTransforms();
    }
}

// 復元後に同じ操作列を適用し、公開APIから見えないFree Listなども元に戻ったことを確認します。
void TestRandomReplay()
{
    constexpr int RoundCount = 200;
    constexpr int OperationCount = 30;
    std::mt19937 random(20261230u);
    Scene scene;
    SceneSnapshot snapshot;
    for (int round = 0; round < RoundCount; ++round)
    {
        Require(snapshot.Capture(scene).IsSucceeded() == true, "a random state is captured");
        const std::string saved = ReadScene(scene);
        const std::mt19937 savedRandom = random;
        std::vector<std::string> reference;
        for (int operation = 0; operation < OperationCount; ++operation)
        {
            ApplyRandomOperation(scene, random);
            reference.push_back(ReadScene(scene));
        }
        Require(snapshot.Restore(scene).IsSucceeded() == true, "a random state is restored");
        Require(ReadScene(scene) == saved, "the random state equals the captured one");
        random = savedRandom;
        for (const std::string& expected : reference)
        {
            ApplyRandomOperation(scene, random);
            Require(ReadScene(scene) == expected, "the same operations give the same states after a restore");
        }
    }
}
}

void RunSceneSnapshotSelfTests()
{
    TestBroadPhaseOrder();
    TestEntitiesAndComponents();
    TestHierarchy();
    TestRejection();
    TestWorkspace();
    TestCopyFailure();
    TestSceneUpdateReplay();
    TestUnsupportedPhysics();
    TestHandlesAndSharedReferences();
    TestViewInvalidation();
    TestRandomReplay();
}
}
