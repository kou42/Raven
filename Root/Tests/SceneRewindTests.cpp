// Muninn（Scene状態の巻き戻し）MN00: 保存・復元後の再計算が元の計算と一致するかを確認する土台です。
// 保存と復元は製品側のSceneSnapshotとSceneRewindHistoryだけで行い、試験から非公開の状態へは触れません。
// GPUやWindowを使わず、PhysicsSimulationWorldの固定ステップだけを進めます。
#include "Raven/Experiment/Environments/SceneEnvironmentAdapter.h"
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Physics/SoftBody/SoftBodyJelly.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneRewindHistory.h"
#include "Raven/Scene/SceneSnapshot.h"
#include "Raven/Scene/Tests/SceneRewindHistorySelfTests.h"
#include "Raven/Editor/Tests/RewindRavenPanelSelfTests.h"
#include "Raven/Scene/Tests/SceneRewindParticipantSelfTests.h"
#include "Raven/Scene/Tests/SceneRewindPhysicsSelfTests.h"
#include "Raven/Scene/Tests/SceneSnapshotSelfTests.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <memory>
#include <new>
#include <string_view>
#include <utility>
#include <vector>

// ============================================================================
// 確保量の計測
// ============================================================================
// 要素数からの計算ではvectorの予備容量やmapのノードが漏れるため、実際に要求されたbyte数を数えます。
// 計測は単一Threadの区間だけで行います。
namespace
{
constexpr std::size_t AllocationHeaderSize = 16u;
std::size_t g_LiveAllocationBytes = 0u;
std::size_t g_AllocationCount = 0u;
}

void* operator new(std::size_t size)
{
    void* pBlock = std::malloc(size + AllocationHeaderSize);
    if (pBlock == nullptr)
    {
        throw std::bad_alloc();
    }
    std::memcpy(pBlock, &size, sizeof(size));
    g_LiveAllocationBytes += size;
    ++g_AllocationCount;
    return static_cast<std::byte*>(pBlock) + AllocationHeaderSize;
}

void operator delete(void* pMemory) noexcept
{
    if (pMemory == nullptr)
    {
        return;
    }
    void* pBlock = static_cast<std::byte*>(pMemory) - AllocationHeaderSize;
    std::size_t size = 0u;
    std::memcpy(&size, pBlock, sizeof(size));
    g_LiveAllocationBytes -= size;
    std::free(pBlock);
}

void operator delete(void* pMemory, std::size_t) noexcept
{
    operator delete(pMemory);
}

namespace
{
namespace Ph = Raven::ph;
using MathVec3 = Raven::math::Vec3;
using Clock = std::chrono::steady_clock;

constexpr float FixedDeltaTime = 1.0f / 60.0f;
constexpr int ReplayStepCount = 60;
constexpr int WarmUpStepCount = 60;

int g_CheckCount = 0;
int g_FailureCount = 0;

// assertはReleaseで消えるため、判定と件数を明示的に記録します。
void Check(bool condition, const char* pMessage)
{
    ++g_CheckCount;
    if (condition == false)
    {
        ++g_FailureCount;
        std::fprintf(stderr, "FAILED: %s\n", pMessage);
    }
}

namespace Experiment = Raven::experiment;
using ExperimentStatus = Experiment::ExperimentStatus;

class ExperimentScene final : public Raven::Scene
{
public:
    bool m_ShouldPause = false;
    int m_GameUpdates = 0;
    int m_BeforeSteps = 0;
    int m_AfterSteps = 0;

protected:
    void OnUpdateGame(float) override
    {
        ++m_GameUpdates;
        m_IsPaused = m_ShouldPause;
    }
    bool ShouldUpdateSimulation() const override { return m_IsPaused == false; }
    void OnBeforePhysicsStep() override { ++m_BeforeSteps; }
    void OnAfterPhysicsStep() override { ++m_AfterSteps; }

private:
    bool m_IsPaused = false;
};

class ExperimentLayer final : public Raven::Layer
{
public:
    explicit ExperimentLayer(int& updates) : m_Updates(updates) {}
    void OnUpdate(float) override { ++m_Updates; }

private:
    int& m_Updates;
};

class ExperimentTask final : public Experiment::SceneExperimentTask
{
public:
    explicit ExperimentTask(Raven::Scene& scene)
        : m_Entity(scene.CreateEntity("Experiment body"))
    {
        Raven::RigidBodyComponent body;
        body.SetMass(1);
        body.UseGravity = false;
        body.AllowSleep = false;
        scene.AddComponent<Raven::RigidBodyComponent>(m_Entity.GetIndex()) = body;

        Raven::ColliderComponent collider;
        collider.Type = Raven::ColliderType::Sphere;
        collider.Radius = 0.2f;
        scene.AddComponent<Raven::ColliderComponent>(m_Entity.GetIndex()) = collider;
    }

    const Experiment::ExperimentSchema& GetSchema() const noexcept override
    {
        return m_Schema;
    }

    ExperimentStatus ApplyAction(Raven::Scene& scene, const Experiment::Action& action) override
    {
        const float xForce = static_cast<float>(action.m_Values.front());
        m_AppliedForces.push_back(xForce);
        scene.GetPhysicsWorld().AddForce(scene, m_Entity, { xForce, 0, 0 });
        return ExperimentStatus::Success;
    }

    Experiment::StepResult Observe(const Raven::Scene& scene) override
    {
        const auto index = m_Entity.GetIndex();
        const float position = scene.GetComponent<Raven::TransformComponent>(index).Position.x;
        const float velocity = scene.GetComponent<Raven::RigidBodyComponent>(index).LinearVelocity.x;
        Experiment::StepResult result;
        result.m_Observation.m_Values = { position, velocity };
        result.m_Terminal = m_IsTerminal;
        result.m_Status = m_ObservationStatus;
        return result;
    }

    std::vector<float> m_AppliedForces;
    bool m_IsTerminal = false;
    ExperimentStatus m_ObservationStatus = ExperimentStatus::Success;

private:
    Raven::Entity m_Entity;
    Experiment::ExperimentSchema m_Schema{
        Experiment::ExperimentSchema::s_Version,
        { { "x", "m", "world", 1, Experiment::DType::Float64, -100, 100 },
          { "vx", "m/s", "world", 1, Experiment::DType::Float64, -100, 100 } },
        { Experiment::ActionSpec{ { "force", "N", "world", 1, Experiment::DType::Float64, -10, 10 } } }
    };
};

void TestSceneExperimentAdapter()
{
    const std::array<Experiment::Action, 4> actions{ {
        { { 1 } }, { { 2 } }, { { -1 } }, { { 4 } }
    } };
    int layerUpdates = 0;
    ExperimentScene scene;
    scene.PushLayer(std::make_unique<ExperimentLayer>(layerUpdates));
    ExperimentTask task(scene);
    Experiment::SceneEnvironmentAdapter adapter(scene, task);
    Experiment::Observation initial;
    Check(adapter.BeginEpisode(initial) == ExperimentStatus::Success, "Scene adapter starts from initial observation");
    const float dt = adapter.GetFixedDeltaSeconds();

    scene.m_ShouldPause = true;
    const auto paused = adapter.AdvanceFrame(dt * 5, actions);
    Check(paused.m_ConsumedActions == 0 && paused.m_Steps.empty(), "paused frames do not consume actions");
    Check(scene.m_GameUpdates == 1 && layerUpdates == 0, "GameLogic still runs and Scene Layers pause");

    scene.m_ShouldPause = false;
    const auto noTick = adapter.AdvanceFrame(dt / 2, actions);
    Check(noTick.m_ConsumedActions == 0 && scene.m_BeforeSteps == 0, "sub-dt frames do not sample an action");
    const auto catchUp = adapter.AdvanceFrame(dt * 4, actions);
    Check(catchUp.m_Status == ExperimentStatus::Success && catchUp.m_ConsumedActions == 4
        && catchUp.m_Steps.size() == 4 && scene.m_BeforeSteps == 4 && scene.m_AfterSteps == 4,
        "a catch-up frame consumes four actions through normal fixed-step hooks");
    Check(scene.m_GameUpdates == 3 && layerUpdates == 2, "Layers run once per updating frame");
    Check(task.m_AppliedForces == std::vector<float>({1, 2, -1, 4}), "the task receives each supplied action exactly once");
    if (catchUp.m_Steps.size() != actions.size())
    {
        return;
    }

    ExperimentScene separateScene;
    ExperimentTask separateTask(separateScene);
    Experiment::SceneEnvironmentAdapter separate(separateScene, separateTask);
    Check(separate.BeginEpisode(initial) == ExperimentStatus::Success, "a second Scene starts independently");
    for (std::size_t index = 0; index < actions.size(); ++index)
    {
        const auto frame = separate.AdvanceFrame(dt, std::span<const Experiment::Action>(actions).subspan(index, 1));
        const auto& step = catchUp.m_Steps[index];
        Check(step.m_AppliedAction == actions[index] && step.m_Result.m_PhysicsTick == index + 1
            && step.m_Result.m_DecisionTick == index + 1, "each action is applied at its own tick");
        Check(frame.m_Steps.size() == 1 && frame.m_Steps.front().m_Result == step.m_Result,
            "the same action sequence yields the same rigid-body state at a different frame cadence");
    }
    Check(catchUp.m_Steps.back().m_Result.m_Observation.m_Values.back() > 0,
        "the post-step observation contains integrated velocity");

    for (std::size_t count : { 2u, 3u })
    {
        ExperimentScene groupedScene;
        ExperimentTask groupedTask(groupedScene);
        Experiment::SceneEnvironmentAdapter grouped(groupedScene, groupedTask);
        Check(grouped.BeginEpisode(initial) == ExperimentStatus::Success, "the grouped Scene starts independently");
        const auto frame = grouped.AdvanceFrame(dt * (static_cast<float>(count) + 0.5f), actions);
        Check(frame.m_Steps.size() == count && frame.m_ConsumedActions == count
            && frame.m_Steps.back().m_Result == catchUp.m_Steps[count - 1].m_Result,
            "two- and three-step catch-up frames consume the corresponding prefix");
    }

    const auto empty = adapter.AdvanceFrame(dt, {});
    Check(empty.m_Steps.empty() && adapter.GetClock().m_PhysicsTick == 4, "physics waits for an action");
    const std::array<Experiment::Action, 1> bad{ { { { std::numeric_limits<double>::quiet_NaN() } } } };
    const auto rejected = adapter.AdvanceFrame(dt, bad);
    Check(rejected.m_Status == ExperimentStatus::NumericalFailure && rejected.m_ConsumedActions == 0
        && adapter.GetClock().m_PhysicsTick == 4, "invalid action leaves the tick unchanged");

    task.m_IsTerminal = true;
    const auto end = adapter.AdvanceFrame(dt * 4.5f, actions);
    Check(end.m_Steps.size() == 1 && end.m_ConsumedActions == 1 && end.m_Steps.front().m_Result.m_Terminal,
        "terminal action prevents further catch-up decisions");

    Check(separate.BeginEpisode(initial) == ExperimentStatus::Success, "a prepared Scene starts a new episode");
    separateTask.m_ObservationStatus = ExperimentStatus::NumericalFailure;
    const auto observationFailure = separate.AdvanceFrame(dt * 4.5f, actions);
    Check(observationFailure.m_Status == ExperimentStatus::NumericalFailure && observationFailure.m_ConsumedActions == 1
        && observationFailure.m_Steps.empty() && separate.GetClock().m_DecisionTick == 0,
        "failed post-step observation reports the consumed action without committing a decision");
    separateTask.m_ObservationStatus = ExperimentStatus::Success;
    Check(separate.BeginEpisode(initial) == ExperimentStatus::Success, "the Scene can be explicitly rebased");
    separateScene.OnUpdate(dt);
    const auto stale = separate.AdvanceFrame(dt, actions);
    Check(stale.m_Status == ExperimentStatus::StaleResult && stale.m_ConsumedActions == 0,
        "an untracked physics step invalidates the episode");

    Check(separate.BeginEpisode(initial) == ExperimentStatus::Success, "the episode is rebased after external update");
    Raven::SceneSnapshot snapshot;
    Check(snapshot.Capture(separateScene).IsSucceeded() && snapshot.Restore(separateScene).IsSucceeded(),
        "a Scene snapshot is restored at the same world tick");
    const auto rewound = separate.AdvanceFrame(dt, actions);
    Check(rewound.m_Status == ExperimentStatus::StaleResult && rewound.m_ConsumedActions == 0,
        "a restore invalidates the episode even when the world tick matches");
}

double GetElapsedMilliseconds(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// ============================================================================
// 比較
// ============================================================================
// 許容誤差を設けず、floatのビット列で比較します。構造体のpaddingは比較へ含めません。
using StateBits = std::vector<std::uint32_t>;

void AppendBits(StateBits& bits, float value)
{
    std::uint32_t word = 0u;
    std::memcpy(&word, &value, sizeof(word));
    bits.push_back(word);
}

void AppendBits(StateBits& bits, const MathVec3& value)
{
    AppendBits(bits, value.x);
    AppendBits(bits, value.y);
    AppendBits(bits, value.z);
}

StateBits ReadState(Raven::Scene& scene)
{
    StateBits bits;
    for (auto [entity, transform, body] : scene.View<Raven::TransformComponent, Raven::RigidBodyComponent>())
    {
        bits.push_back(entity.GetIndex());
        bits.push_back(entity.GetGeneration());
        AppendBits(bits, transform.Position);
        AppendBits(bits, transform.Rotation);
        AppendBits(bits, transform.Scale);
        AppendBits(bits, body.LinearVelocity);
        AppendBits(bits, body.AngularVelocity);
        AppendBits(bits, body.Orientation.x);
        AppendBits(bits, body.Orientation.y);
        AppendBits(bits, body.Orientation.z);
        AppendBits(bits, body.Orientation.w);
        AppendBits(bits, body.SleepTimer);
        bits.push_back(body.IsSleeping ? 1u : 0u);
        bits.push_back(body.IsCenterOfMassBlocked() ? 1u : 0u);
    }
    // 位置が同じでも蓄積Impulseが違えば次のステップで差が出るため、接触も比較します。
    for (const Ph::ContactManifold& manifold : scene.GetPhysicsWorld().GetContactManifolds())
    {
        bits.push_back(manifold.A.GetIndex());
        bits.push_back(manifold.B.GetIndex());
        AppendBits(bits, manifold.Normal);
        for (std::size_t pointIndex = 0u; pointIndex < manifold.PointCount; ++pointIndex)
        {
            AppendBits(bits, manifold.Points[pointIndex].Position);
            AppendBits(bits, manifold.Points[pointIndex].AccumulatedNormalImpulse);
            AppendBits(bits, manifold.Points[pointIndex].AccumulatedTangentImpulse);
        }
    }
    return bits;
}

// ============================================================================
// 試験用Scene
// ============================================================================
struct SceneLayout
{
    const char* pName = "";
    int BodyCount = 0;
    int LayerCount = 1;
    float Spacing = 0.0f;
    bool UsesCenterOfMass = false;
    bool UsesJoints = false;
    // 計測だけで使います。1体につき65本の骨を持つAnimatorです。
    int AnimatorCount = 0;
};

class TestScene
{
public:
    explicit TestScene(const SceneLayout& layout);

    // 再計算の途中でEntityの破棄と生成、重力・衝突除外・重心モードの変更を行い、それらの復元も確認します。
    void ReplayStep(int step);
    void Step();
    bool DisableCenterOfMassOfDestroyedBody();
    // 復元の作業領域に残った重心モードが、別のモードのBodyへ混ざらないことを確認します。
    void TestCenterOfMassModeRestore();
    Raven::Scene& GetScene() { return m_Scene; }

private:
    Raven::Entity CreateBody(const MathVec3& position, int bodyIndex);
    // 隣り合う2体を関節でつなぎ、互いの衝突を除外します。
    void CreateJoints();

    static constexpr int DestroyStep = 20;
    static constexpr int CreateStep = 25;
    static constexpr int GravityStep = 30;
    static constexpr int ModeStep = 35;
    static constexpr int IgnorePairStep = 40;
    Raven::Scene m_Scene;
    SceneLayout m_Layout;
    Raven::Entity m_DestroyedEntity;
    std::vector<Raven::Entity> m_Bodies;
};

TestScene::TestScene(const SceneLayout& layout)
    : m_Layout(layout)
{
    Raven::Entity floor = m_Scene.CreateEntity("Floor");
    Raven::RigidBodyComponent floorBody;
    floorBody.SetBodyType(Raven::BodyType::Static);
    floor.AddComponent<Raven::RigidBodyComponent>(floorBody);
    Raven::ColliderComponent floorCollider;
    floorCollider.Type = Raven::ColliderType::Plane;
    floor.AddComponent<Raven::ColliderComponent>(floorCollider);

    const double bodiesPerLayer = static_cast<double>(layout.BodyCount) / layout.LayerCount;
    const int side = static_cast<int>(std::ceil(std::sqrt(bodiesPerLayer)));
    for (int bodyIndex = 0; bodyIndex < layout.BodyCount; ++bodyIndex)
    {
        const MathVec3 position{
            static_cast<float>(bodyIndex % side) * layout.Spacing,
            1.0f + static_cast<float>(bodyIndex / (side * side)) * 1.1f,
            static_cast<float>((bodyIndex / side) % side) * layout.Spacing
        };
        const Raven::Entity entity = CreateBody(position, bodyIndex);
        m_Bodies.push_back(entity);
        if (bodyIndex == 1)
        {
            m_DestroyedEntity = entity;
        }
    }
    if (layout.UsesJoints == true)
    {
        CreateJoints();
    }
}

void TestScene::CreateJoints()
{
    Ph::PhysicsWorld& world = m_Scene.GetPhysicsWorld();
    for (std::size_t index = 0u; index + 1u < m_Bodies.size(); index += 2u)
    {
        Ph::JointVelocityConstraint joint;
        joint.Parent = m_Bodies[index];
        joint.Child = m_Bodies[index + 1u];
        joint.ParentLocalAnchor = MathVec3{ 0.5f * m_Layout.Spacing, 0.0f, 0.0f };
        joint.ChildLocalAnchor = MathVec3{ -0.5f * m_Layout.Spacing, 0.0f, 0.0f };
        joint.SwingLimitRadians = 0.5f;
        joint.TwistMinRadians = -0.5f;
        joint.TwistMaxRadians = 0.5f;
        world.SetJointVelocityConstraint(joint);
        world.AddIgnoreCollisionPair(joint.Parent, joint.Child);
    }
}

Raven::Entity TestScene::CreateBody(const MathVec3& position, int bodyIndex)
{
    Raven::TransformComponent transform;
    transform.Position = position;
    transform.Rotation = MathVec3{
        0.1f * static_cast<float>(bodyIndex % 7), 0.2f * static_cast<float>(bodyIndex % 5), 0.0f };
    Raven::RigidBodyComponent body;
    body.SetMass(1.0f);
    Raven::ColliderComponent collider;
    if (m_Layout.UsesCenterOfMass == true)
    {
        collider.Offset = MathVec3{ 0.1f, 0.0f, 0.0f };
        Ph::PhysicsWorld& world = m_Scene.GetPhysicsWorld();
        Raven::Entity entity = world.CreateCenterOfMassBody(m_Scene, transform, body, collider);
        const auto result = world.SetCenterOfMassMode(m_Scene, entity, Ph::CenterOfMassMode::ShapeCenter);
        Check(result == Ph::CenterOfMassChangeResult::Applied, "center of mass mode is enabled");
        return entity;
    }
    if (bodyIndex % 2 != 0)
    {
        collider.Type = Raven::ColliderType::Sphere;
    }
    Raven::Entity entity = m_Scene.CreateEntity("Body");
    entity.GetComponent<Raven::TransformComponent>() = transform;
    entity.AddComponent<Raven::RigidBodyComponent>(body);
    entity.AddComponent<Raven::ColliderComponent>(collider);
    return entity;
}

void TestScene::Step()
{
    m_Scene.GetPhysicsSimulationWorld().StepSimulation(m_Scene, FixedDeltaTime);
}

bool TestScene::DisableCenterOfMassOfDestroyedBody()
{
    return m_Scene.GetPhysicsWorld().SetCenterOfMassMode(m_Scene, m_DestroyedEntity, Ph::CenterOfMassMode::LegacyOrigin)
        == Ph::CenterOfMassChangeResult::Applied;
}

void TestScene::TestCenterOfMassModeRestore()
{
    Ph::PhysicsWorld& world = m_Scene.GetPhysicsWorld();
    const Raven::Entity body = m_Bodies[4];
    Check(world.SetCenterOfMassMode(m_Scene, body, Ph::CenterOfMassMode::LegacyOrigin)
        == Ph::CenterOfMassChangeResult::Applied, "center of mass mode is disabled before the capture");
    Raven::SceneSnapshot saved;
    Raven::SceneSnapshot workspace;
    Check(saved.Capture(m_Scene).IsSucceeded() == true, "the mixed center of mass modes are captured");
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        Check(world.SetCenterOfMassMode(m_Scene, body, Ph::CenterOfMassMode::ShapeCenter)
            == Ph::CenterOfMassChangeResult::Applied, "center of mass mode is enabled after the capture");
        Check(saved.Restore(m_Scene, workspace).IsSucceeded() == true, "the mixed modes are restored");
        const auto& restored = m_Scene.GetComponent<Raven::RigidBodyComponent>(body.GetIndex());
        Check(restored.GetCenterOfMassMode() == Ph::CenterOfMassMode::LegacyOrigin, "the saved mode is restored");
        Check(restored.IsCenterOfMassBlocked() == false, "the restored body is not blocked");
    }
}

void TestScene::ReplayStep(int step)
{
    if (step == DestroyStep)
    {
        m_Scene.DestroyEntity(m_DestroyedEntity);
    }
    if (step == CreateStep)
    {
        CreateBody(MathVec3{ 1.0f, 12.0f, 1.0f }, 3);
    }
    Ph::PhysicsWorld& world = m_Scene.GetPhysicsWorld();
    if (step == GravityStep)
    {
        world.SetGravity(MathVec3{ 1.0f, -5.0f, 0.0f });
    }
    if (step == ModeStep && m_Layout.UsesCenterOfMass == true)
    {
        const auto result = world.SetCenterOfMassMode(m_Scene, m_Bodies[2], Ph::CenterOfMassMode::LegacyOrigin);
        Check(result == Ph::CenterOfMassChangeResult::Applied, "center of mass mode is disabled");
    }
    if (step == IgnorePairStep && m_Layout.UsesJoints == true)
    {
        world.RemoveIgnoreCollisionPair(m_Bodies[2], m_Bodies[3]);
    }
    Step();
}

// 最初に不一致となったステップを返します。全ステップが一致した場合は-1です。
int FindFirstMismatch(TestScene& test, const std::vector<StateBits>& reference)
{
    int firstMismatch = -1;
    for (int step = 0; step < ReplayStepCount; ++step)
    {
        test.ReplayStep(step);
        if (firstMismatch < 0 && ReadState(test.GetScene()) != reference[static_cast<std::size_t>(step)])
        {
            firstMismatch = step;
        }
    }
    return firstMismatch;
}

void TestReplay(const SceneLayout& layout)
{
    TestScene test(layout);
    for (int step = 0; step < WarmUpStepCount; ++step)
    {
        test.Step();
    }

    Raven::SceneSnapshot saved;
    Check(saved.Capture(test.GetScene()).IsSucceeded() == true, "the scene is captured");
    const StateBits savedBits = ReadState(test.GetScene());
    Check(test.GetScene().GetPhysicsWorld().GetContactManifolds().empty() == false, "the scene has contacts");
    const std::size_t jointCount = test.GetScene().GetPhysicsWorld().GetJointVelocityConstraints().size();
    Check((jointCount > 0u) == layout.UsesJoints, "the scene has the expected joints");
    std::vector<StateBits> reference;
    for (int step = 0; step < ReplayStepCount; ++step)
    {
        test.ReplayStep(step);
        reference.push_back(ReadState(test.GetScene()));
    }
    Check(reference.back() != savedBits, "the scene moves during the replay range");

    if (layout.UsesCenterOfMass == true)
    {
        // 再計算の途中で破棄したBodyの登録も戻っていなければ、モードの変更は拒否されます。
        Check(saved.Restore(test.GetScene()).IsSucceeded() == true, "the scene is restored");
        Check(test.DisableCenterOfMassOfDestroyedBody() == true, "the center of mass registration is restored");
    }

    // 作業領域の再利用も含めて2回続けて復元し、保存した状態自体が再計算で変化していないことも確認します。
    int fullMismatch = -1;
    Raven::SceneSnapshot workspace;
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        Check(saved.Restore(test.GetScene(), workspace).IsSucceeded() == true, "the scene is restored");
        Check(ReadState(test.GetScene()) == savedBits, "the restored state equals the saved state");
        fullMismatch = FindFirstMismatch(test, reference);
        Check(fullMismatch < 0, "restoring all state replays exactly");
    }
    std::printf("replay,%s,bodies=%d,joints=%zu,first_mismatch=%d\n",
        layout.pName, layout.BodyCount, jointCount, fullMismatch);
    if (layout.UsesCenterOfMass == true)
    {
        test.TestCenterOfMassModeRestore();
    }
}

// Scene::OnUpdate()を通して保存し、任意のフレーム数だけ前へ戻した後の計算が一致することを確認します。
void TestHistory(const SceneLayout& layout, bool isExhaustive)
{
    constexpr std::size_t FrameCount = 100u;
    const Raven::SceneRewindSettings settings;
    TestScene test(layout);
    Raven::Scene& scene = test.GetScene();
    Check(scene.EnableRewind(settings) == true, "the rewind is enabled");
    std::vector<StateBits> frames;
    for (std::size_t frame = 0u; frame < FrameCount; ++frame)
    {
        scene.OnUpdate(FixedDeltaTime);
        frames.push_back(ReadState(scene));
    }
    Check(scene.GetRewindHistory()->GetStatistics().FrameCount == settings.MaxFrameCount, "the history is full");
    Check(scene.RequestRewind(settings.MaxFrameCount) == false, "a frame outside the history is rejected");

    std::vector<std::size_t> distances{ 1u, 10u, settings.MaxFrameCount - 1u };
    if (isExhaustive == true)
    {
        distances.clear();
        for (std::size_t framesAgo = 1u; framesAgo < settings.MaxFrameCount; ++framesAgo)
        {
            distances.push_back(framesAgo);
        }
    }
    for (const std::size_t framesAgo : distances)
    {
        Check(scene.RequestRewind(framesAgo) == true, "a past frame is requested");
        // 戻した更新の中で次のフレームまで進みます。元の最新フレームまで進めると、履歴も元の長さに戻ります。
        bool isReproduced = true;
        for (std::size_t frame = FrameCount - framesAgo; frame < FrameCount; ++frame)
        {
            scene.OnUpdate(FixedDeltaTime);
            isReproduced = isReproduced == true && ReadState(scene) == frames[frame];
        }
        Check(isReproduced == true, "the frames after the rewind are reproduced");
        Check(scene.GetRewindHistory()->GetStatistics().FrameCount >= settings.MaxFrameCount - 1u,
            "the history is refilled");
    }
    std::printf("history,%s,bodies=%d,distances=%zu\n", layout.pName, layout.BodyCount, distances.size());
}

// 無効な場合に、更新ごとのメモリ確保が増えないことを確認します。
void TestDisabledCost(const SceneLayout& layout)
{
    const auto countAllocations = [&layout](bool wasEnabled)
    {
        TestScene test(layout);
        Raven::Scene& scene = test.GetScene();
        if (wasEnabled == true)
        {
            scene.EnableRewind(Raven::SceneRewindSettings{});
            scene.DisableRewind();
        }
        const std::size_t before = g_AllocationCount;
        for (int frame = 0; frame < WarmUpStepCount; ++frame)
        {
            scene.OnUpdate(FixedDeltaTime);
        }
        Check(scene.GetRewindHistory() == nullptr, "the rewind stays disabled");
        return g_AllocationCount - before;
    };
    // 比較対象は、履歴を一度も作っていないSceneです。
    const std::size_t reference = countAllocations(false);
    Check(countAllocations(true) == reference, "a disabled history does not allocate");
}

void TestFluidReplay()
{
    constexpr int ParticleSide = 10;
    constexpr float ParticleSpacing = 0.05f;
    constexpr int StepCount = 20;
    Ph::SPHSolver solver;
    std::vector<Ph::FluidParticle> particles;
    for (int index = 0; index < ParticleSide * ParticleSide * ParticleSide; ++index)
    {
        Ph::FluidParticle particle;
        particle.Position = MathVec3{
            static_cast<float>(index % ParticleSide) * ParticleSpacing,
            0.3f + static_cast<float>(index / (ParticleSide * ParticleSide)) * ParticleSpacing,
            static_cast<float>((index / ParticleSide) % ParticleSide) * ParticleSpacing
        };
        particle.Mass = 0.125f;
        particles.push_back(particle);
    }
    const auto advance = [&solver, &particles]()
    {
        for (int step = 0; step < StepCount; ++step)
        {
            solver.Step(particles, FixedDeltaTime);
        }
        StateBits bits;
        for (const Ph::FluidParticle& particle : particles)
        {
            AppendBits(bits, particle.Position);
            AppendBits(bits, particle.Velocity);
            AppendBits(bits, particle.Density);
        }
        return bits;
    };
    advance();
    const std::vector<Ph::FluidParticle> saved = particles;
    const StateBits reference = advance();
    Check(std::isfinite(particles.front().Position.x), "the fluid state is finite");
    particles = saved;
    Check(advance() == reference, "CPU SPH replays exactly from its particles");
}

void TestJellyReplay()
{
    Ph::SoftBodySolver solver;
    solver.AddPlaneCollider(MathVec3{ 0.0f, 1.0f, 0.0f }, -1.0f);
    Ph::SoftBodyJellySettings settings;
    settings.CellsX = 6u;
    settings.CellsY = 6u;
    settings.CellsZ = 6u;
    Ph::SoftBodyJelly jelly = Ph::SoftBodyJellyBuilder::Build(solver, settings);
    const auto advance = [&solver, &jelly]()
    {
        for (int step = 0; step < ReplayStepCount; ++step)
        {
            Ph::StepSoftBodyJelly(solver, jelly, FixedDeltaTime);
        }
        StateBits bits;
        for (const Ph::SoftBodyParticle& particle : solver.GetParticles())
        {
            AppendBits(bits, particle.Position);
            AppendBits(bits, particle.Velocity);
        }
        return bits;
    };
    advance();
    const std::vector<Ph::SoftBodyParticle> saved = solver.GetParticles();
    const StateBits reference = advance();
    solver.GetParticles() = saved;
    Check(advance() == reference, "jelly replays exactly from its particles");
}

// ============================================================================
// 計測
// ============================================================================
double GetPercentile(std::vector<double> samples, double fraction)
{
    std::sort(samples.begin(), samples.end());
    const auto index = static_cast<std::size_t>(fraction * static_cast<double>(samples.size() - 1u));
    return samples[index];
}

Raven::Skeleton CreateMeasuredSkeleton()
{
    // Demoで使うUAL1_Standard.glbと同じ本数です。
    constexpr Raven::BoneIndex BoneCount = 65u;
    Raven::Skeleton skeleton;
    for (Raven::BoneIndex index = 0u; index < BoneCount; ++index)
    {
        Raven::Bone bone;
        bone.Name = "Bone" + std::to_string(index);
        bone.Parent = index == 0u ? Raven::InvalidBoneIndex : index - 1u;
        skeleton.AddBone(std::move(bone));
    }
    return skeleton;
}

void Measure(const SceneLayout& layout)
{
    constexpr int CaptureRounds = 10;
    TestScene test(layout);
    const Raven::Skeleton skeleton = CreateMeasuredSkeleton();
    for (int index = 0; index < layout.AnimatorCount; ++index)
    {
        Raven::Scene& animatedScene = test.GetScene();
        const Raven::Entity entity = animatedScene.CreateEntity("Animated");
        auto animator = std::make_shared<Raven::Animator>();
        animator->SetSkeleton(&skeleton);
        animatedScene.AddComponent<Raven::AnimatorComponent>(entity.GetIndex()).Instance = std::move(animator);
    }
    std::vector<double> stepSamples;
    for (int step = 0; step < WarmUpStepCount * 2; ++step)
    {
        const Clock::time_point start = Clock::now();
        test.Step();
        if (step >= WarmUpStepCount)
        {
            stepSamples.push_back(GetElapsedMilliseconds(start));
        }
    }

    Raven::Scene& scene = test.GetScene();
    const Raven::SceneRewindSettings settings;
    Raven::SceneRewindHistory history(settings);
    const std::size_t bytesBefore = g_LiveAllocationBytes;
    for (std::size_t frame = 0u; frame < settings.MaxFrameCount; ++frame)
    {
        history.Capture(scene);
    }
    const std::size_t historyBytes = g_LiveAllocationBytes - bytesBefore;
    const Raven::SceneRewindStatistics statistics = history.GetStatistics();
    Check(statistics.FrameCount == settings.MaxFrameCount, "the measured history is full");
    // 概算値が実際の要求量から大きく外れると、容量の上限が意味を持たなくなります。
    const double estimateRatio = static_cast<double>(statistics.ByteCount) / static_cast<double>(historyBytes);
    Check(estimateRatio > 0.8 && estimateRatio < 1.25, "the estimated size is close to the requested size");

    // 2周目以降は確保済みの領域を再利用します。履歴が一巡した後の定常状態に相当します。
    std::vector<double> captureSamples;
    captureSamples.reserve(settings.MaxFrameCount * CaptureRounds);
    const std::size_t allocationsBefore = g_AllocationCount;
    for (std::size_t sample = 0u; sample < captureSamples.capacity(); ++sample)
    {
        const Clock::time_point start = Clock::now();
        history.Capture(scene);
        captureSamples.push_back(GetElapsedMilliseconds(start));
    }
    const double allocationsPerCapture = static_cast<double>(g_AllocationCount - allocationsBefore)
        / static_cast<double>(captureSamples.size());

    // 最初の復元で作業領域の確保を済ませ、2回目以降の定常状態を計測します。
    history.Request(0u);
    history.ApplyRequest(scene);
    std::vector<double> restoreSamples;
    restoreSamples.reserve(settings.MaxFrameCount);
    std::size_t restoreAllocations = 0u;
    for (std::size_t framesAgo = 0u; framesAgo < settings.MaxFrameCount; ++framesAgo)
    {
        history.Request(framesAgo);
        const std::size_t before = g_AllocationCount;
        const Clock::time_point start = Clock::now();
        const bool isRestored = history.ApplyRequest(scene);
        restoreSamples.push_back(GetElapsedMilliseconds(start));
        restoreAllocations += g_AllocationCount - before;
        Check(isRestored == true, "a measured frame is restored");
        // 捨てたフレームを埋め戻し、次の計測でも同じ長さの履歴から戻します。
        while (history.GetStatistics().FrameCount < settings.MaxFrameCount)
        {
            history.Capture(scene);
        }
    }
    const double allocationsPerRestore = static_cast<double>(restoreAllocations)
        / static_cast<double>(restoreSamples.size());
    std::printf("measure,%s,bodies=%d,animators=%d,manifolds=%zu,step_p50_ms=%.4f,step_p95_ms=%.4f,capture_p50_ms=%.4f,"
        "capture_p95_ms=%.4f,restore_p50_ms=%.4f,restore_p95_ms=%.4f,bytes_per_frame=%zu,estimate_ratio=%.3f,allocations_per_capture=%.1f,"
        "allocations_per_restore=%.1f\n",
        layout.pName, layout.BodyCount, layout.AnimatorCount, scene.GetPhysicsWorld().GetContactManifolds().size(),
        GetPercentile(stepSamples, 0.5), GetPercentile(stepSamples, 0.95),
        GetPercentile(captureSamples, 0.5), GetPercentile(captureSamples, 0.95),
        GetPercentile(restoreSamples, 0.5), GetPercentile(restoreSamples, 0.95),
        historyBytes / settings.MaxFrameCount, estimateRatio, allocationsPerCapture, allocationsPerRestore);
}
}

int main(int argc, char** argv)
{
    const SceneLayout stacked{ "stacked", 100, 3, 1.3f, false };
    const SceneLayout centerOfMass{ "center-of-mass", 100, 3, 1.3f, true };
    const SceneLayout jointed{ "jointed", 100, 3, 1.3f, false, true };
    const SceneLayout flat500{ "flat", 500, 1, 2.5f, false };
    const SceneLayout flat1000{ "flat", 1000, 1, 2.5f, false };
    const SceneLayout animated{ "animated", 100, 3, 1.3f, false, false, 100 };
    try
    {
        TestSceneExperimentAdapter();
        if (argc > 1 && std::string_view(argv[1]) == "--experiment-only")
        {
            std::printf("Scene experiment adapter checks=%d failures=%d\n", g_CheckCount, g_FailureCount);
            return g_FailureCount == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        Raven::tests::RunSceneSnapshotSelfTests();
        Raven::tests::RunSceneRewindHistorySelfTests();
        Raven::tests::RunSceneRewindParticipantSelfTests();
        Raven::tests::RunSceneRewindPhysicsSelfTests();
        Raven::tests::RunRewindRavenPanelSelfTests();
        TestReplay(stacked);
        TestReplay(centerOfMass);
        TestReplay(jointed);
        TestReplay(flat500);
        TestHistory(stacked, true);
        TestHistory(centerOfMass, false);
        TestHistory(jointed, false);
        TestDisabledCost(stacked);
        TestFluidReplay();
        TestJellyReplay();
        if (argc > 1 && std::string_view(argv[1]) == "--measure")
        {
            Measure(stacked);
            Measure(flat500);
            Measure(flat1000);
            Measure(animated);
        }
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAILED: unexpected exception: %s\n", error.what());
        return EXIT_FAILURE;
    }
    if (g_FailureCount > 0)
    {
        std::fprintf(stderr, "Scene rewind tests failed: %d of %d checks.\n", g_FailureCount, g_CheckCount);
        return EXIT_FAILURE;
    }
    std::printf("Scene rewind tests passed. checks=%d\n", g_CheckCount);
    return EXIT_SUCCESS;
}
