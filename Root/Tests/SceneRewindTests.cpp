// Muninn（Scene状態の巻き戻し）MN00: 保存・復元後の再計算が元の計算と一致するかを確認する土台です。
// 製品コードには保存・復元の機能がまだないため、ここで状態を写し取ります。MN01以降は製品側のAPIへ置き換えます。
// GPUやWindowを使わず、PhysicsSimulationWorldの固定ステップだけを進めます。
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Physics/SoftBody/SoftBodyJelly.h"
#include "Raven/Scene/Scene.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <new>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <typeindex>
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

// ============================================================================
// 非公開メンバーの参照
// ============================================================================
// 明示的インスタンス化の引数にはアクセス検査が適用されないことを利用します。
// 製品のヘッダーを変更せず、コンパイラ固有のオプションにも頼らないための、試験専用の手段です。
namespace
{
template <class TTag, auto Member>
struct PrivateMember
{
    friend constexpr auto GetPrivateMember(TTag)
    {
        return Member;
    }
};
}

#define RAVEN_TEST_PRIVATE_MEMBER(Tag, Member) \
    namespace \
    { \
    struct Tag \
    { \
        friend constexpr auto GetPrivateMember(Tag); \
    }; \
    template struct PrivateMember<Tag, Member>; \
    }

RAVEN_TEST_PRIVATE_MEMBER(SceneSlots, &Raven::Scene::m_EntitySlots)
RAVEN_TEST_PRIVATE_MEMBER(SceneFreeIndices, &Raven::Scene::m_FreeEntityIndices)
RAVEN_TEST_PRIVATE_MEMBER(SceneDestroyQueue, &Raven::Scene::m_DestroyQueue)
RAVEN_TEST_PRIVATE_MEMBER(SceneTransforms, &Raven::Scene::m_TransformSystem)
RAVEN_TEST_PRIVATE_MEMBER(SceneAccumulator, &Raven::Scene::m_PhysicsAccumulator)
RAVEN_TEST_PRIVATE_MEMBER(SceneStorages, &Raven::Scene::m_ComponentStorages)
RAVEN_TEST_PRIVATE_MEMBER(WorldBroadPhase, &Raven::ph::PhysicsWorld::m_BroadPhase)
RAVEN_TEST_PRIVATE_MEMBER(WorldManifolds, &Raven::ph::PhysicsWorld::m_Manifolds)
RAVEN_TEST_PRIVATE_MEMBER(WorldPreviousManifolds, &Raven::ph::PhysicsWorld::m_PreviousManifolds)
RAVEN_TEST_PRIVATE_MEMBER(WorldJoints, &Raven::ph::PhysicsWorld::m_JointVelocityConstraints)
RAVEN_TEST_PRIVATE_MEMBER(WorldCenterOfMassBodies, &Raven::ph::PhysicsWorld::m_CenterOfMassBodies)
RAVEN_TEST_PRIVATE_MEMBER(SimulationTick, &Raven::ph::PhysicsSimulationWorld::m_SimulationTick)
RAVEN_TEST_PRIVATE_MEMBER(SimulationTime, &Raven::ph::PhysicsSimulationWorld::m_SimulationTimeSeconds)
RAVEN_TEST_PRIVATE_MEMBER(BodyCenterOfMass, &Raven::RigidBodyComponent::m_CenterOfMass)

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

double GetElapsedMilliseconds(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

template <class TTag, class TObject>
auto& Access(TObject& object)
{
    return object.*GetPrivateMember(TTag{});
}

template <class TTag, class TObject>
using MemberType = std::remove_cvref_t<decltype(std::declval<TObject&>().*GetPrivateMember(TTag{}))>;

template <class TComponent>
Raven::ComponentStorage<TComponent>* FindStorage(Raven::Scene& scene)
{
    auto& storages = Access<SceneStorages>(scene);
    const auto iterator = storages.find(std::type_index(typeid(TComponent)));
    if (iterator == storages.end())
    {
        return nullptr;
    }
    return static_cast<Raven::ComponentStorage<TComponent>*>(iterator->second.get());
}

// 復元する範囲です。不足した状態が結果へ影響することも確認するため、段階を分けます。
enum class RestoreScope
{
    Components,
    PhysicsState,
    All
};

struct CenterOfMassRecord
{
    Ph::CenterOfMassMode Mode = Ph::CenterOfMassMode::LegacyOrigin;
    const Raven::Scene* pScene = nullptr;
    Raven::EntityHandle Entity;
    bool IsBlocked = false;
    bool WasOverwritten = false;
};

class SceneState
{
public:
    void Capture(Raven::Scene& scene);
    void Restore(Raven::Scene& scene, RestoreScope scope) const;

private:
    std::tuple<
        Raven::ComponentStorage<Raven::TagComponent>,
        Raven::ComponentStorage<Raven::TransformComponent>,
        Raven::ComponentStorage<Raven::RigidBodyComponent>,
        Raven::ComponentStorage<Raven::ColliderComponent>> m_Components;
    std::vector<CenterOfMassRecord> m_CenterOfMass;
    MemberType<SceneSlots, Raven::Scene> m_Slots;
    MemberType<SceneFreeIndices, Raven::Scene> m_FreeIndices;
    MemberType<SceneDestroyQueue, Raven::Scene> m_DestroyQueue;
    MemberType<SceneTransforms, Raven::Scene> m_Transforms;
    float m_Accumulator = 0.0f;
    MemberType<WorldBroadPhase, Ph::PhysicsWorld> m_BroadPhase;
    MemberType<WorldManifolds, Ph::PhysicsWorld> m_Manifolds;
    MemberType<WorldPreviousManifolds, Ph::PhysicsWorld> m_PreviousManifolds;
    MemberType<WorldJoints, Ph::PhysicsWorld> m_Joints;
    MemberType<WorldCenterOfMassBodies, Ph::PhysicsWorld> m_CenterOfMassBodies;
    std::uint64_t m_Tick = 0u;
    double m_TimeSeconds = 0.0;
};

void SceneState::Capture(Raven::Scene& scene)
{
    // Storage内のvectorへの代入なので、同じSceneStateを再利用すれば確保済みの容量も再利用されます。
    std::apply([&scene](auto&... storage)
    {
        const auto capture = [&scene]<class TComponent>(Raven::ComponentStorage<TComponent>& destination)
        {
            const auto* pSource = FindStorage<TComponent>(scene);
            if (pSource != nullptr)
            {
                destination = *pSource;
            }
            else
            {
                destination.Clear();
            }
        };
        (capture(storage), ...);
    }, m_Components);

    // 重心モードの登録状態は、通常のコピーでは意図的に引き継がれません。個別に写し取ります。
    m_CenterOfMass.clear();
    if (auto* pBodies = FindStorage<Raven::RigidBodyComponent>(scene); pBodies != nullptr)
    {
        for (auto& body : *pBodies)
        {
            const auto& source = Access<BodyCenterOfMass>(body);
            m_CenterOfMass.push_back({ source.m_Mode, source.m_pScene, source.m_Entity,
                source.m_IsBlocked, source.m_WasOverwritten });
        }
    }

    m_Slots = Access<SceneSlots>(scene);
    m_FreeIndices = Access<SceneFreeIndices>(scene);
    m_DestroyQueue = Access<SceneDestroyQueue>(scene);
    m_Transforms = Access<SceneTransforms>(scene);
    m_Accumulator = Access<SceneAccumulator>(scene);

    Ph::PhysicsWorld& world = scene.GetPhysicsWorld();
    m_BroadPhase = Access<WorldBroadPhase>(world);
    m_Manifolds = Access<WorldManifolds>(world);
    m_PreviousManifolds = Access<WorldPreviousManifolds>(world);
    m_Joints = Access<WorldJoints>(world);
    m_CenterOfMassBodies = Access<WorldCenterOfMassBodies>(world);

    Ph::PhysicsSimulationWorld& simulation = scene.GetPhysicsSimulationWorld();
    m_Tick = Access<SimulationTick>(simulation);
    m_TimeSeconds = Access<SimulationTime>(simulation);
}

void SceneState::Restore(Raven::Scene& scene, RestoreScope scope) const
{
    std::apply([&scene](const auto&... storage)
    {
        const auto restore = [&scene]<class TComponent>(const Raven::ComponentStorage<TComponent>& source)
        {
            auto* pDestination = FindStorage<TComponent>(scene);
            if (pDestination != nullptr)
            {
                *pDestination = source;
            }
        };
        (restore(storage), ...);
    }, m_Components);

    Access<SceneSlots>(scene) = m_Slots;
    Access<SceneFreeIndices>(scene) = m_FreeIndices;
    Access<SceneDestroyQueue>(scene) = m_DestroyQueue;
    Access<SceneTransforms>(scene) = m_Transforms;
    Access<SceneAccumulator>(scene) = m_Accumulator;
    if (scope == RestoreScope::Components)
    {
        return;
    }

    Ph::PhysicsWorld& world = scene.GetPhysicsWorld();
    Access<WorldBroadPhase>(world) = m_BroadPhase;
    Access<WorldManifolds>(world) = m_Manifolds;
    Access<WorldPreviousManifolds>(world) = m_PreviousManifolds;
    Access<WorldJoints>(world) = m_Joints;
    Access<WorldCenterOfMassBodies>(world) = m_CenterOfMassBodies;

    Ph::PhysicsSimulationWorld& simulation = scene.GetPhysicsSimulationWorld();
    Access<SimulationTick>(simulation) = m_Tick;
    Access<SimulationTime>(simulation) = m_TimeSeconds;
    if (scope == RestoreScope::PhysicsState)
    {
        return;
    }

    std::size_t bodyIndex = 0u;
    for (auto& body : *FindStorage<Raven::RigidBodyComponent>(scene))
    {
        const CenterOfMassRecord& record = m_CenterOfMass[bodyIndex];
        auto& destination = Access<BodyCenterOfMass>(body);
        destination.m_Mode = record.Mode;
        destination.m_pScene = record.pScene;
        destination.m_Entity = record.Entity;
        destination.m_IsBlocked = record.IsBlocked;
        destination.m_WasOverwritten = record.WasOverwritten;
        ++bodyIndex;
    }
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
};

class TestScene
{
public:
    explicit TestScene(const SceneLayout& layout);

    // 再計算の途中でEntityの破棄と生成を1回ずつ行い、世代番号とStorage順序の復元も確認します。
    void ReplayStep(int step);
    void Step();
    Raven::Scene& GetScene() { return m_Scene; }

private:
    Raven::Entity CreateBody(const MathVec3& position, int bodyIndex);

    static constexpr int DestroyStep = 20;
    static constexpr int CreateStep = 25;
    Raven::Scene m_Scene;
    SceneLayout m_Layout;
    Raven::Entity m_DestroyedEntity;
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
        if (bodyIndex == 1)
        {
            m_DestroyedEntity = entity;
        }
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

    SceneState saved;
    saved.Capture(test.GetScene());
    const StateBits savedBits = ReadState(test.GetScene());
    Check(test.GetScene().GetPhysicsWorld().GetContactManifolds().empty() == false, "the scene has contacts");
    std::vector<StateBits> reference;
    for (int step = 0; step < ReplayStepCount; ++step)
    {
        test.ReplayStep(step);
        reference.push_back(ReadState(test.GetScene()));
    }
    Check(reference.back() != savedBits, "the scene moves during the replay range");

    // 不足した範囲の復元では必ず差が出ることを確認し、比較自体が差を検出できることも示します。
    saved.Restore(test.GetScene(), RestoreScope::Components);
    const int componentMismatch = FindFirstMismatch(test, reference);
    Check(componentMismatch >= 0, "restoring only components diverges");

    saved.Restore(test.GetScene(), RestoreScope::PhysicsState);
    const int physicsMismatch = FindFirstMismatch(test, reference);
    if (layout.UsesCenterOfMass == true)
    {
        Check(physicsMismatch >= 0, "omitting the center of mass registration diverges");
    }
    else
    {
        Check(physicsMismatch < 0, "restoring physics state replays exactly");
    }

    // 2回続けて復元し、保存した状態自体が再計算で変化していないことも確認します。
    int fullMismatch = -1;
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        saved.Restore(test.GetScene(), RestoreScope::All);
        Check(ReadState(test.GetScene()) == savedBits, "the restored state equals the saved state");
        fullMismatch = FindFirstMismatch(test, reference);
        Check(fullMismatch < 0, "restoring all state replays exactly");
    }
    std::printf("replay,%s,bodies=%d,components_first_mismatch=%d,physics_first_mismatch=%d,all_first_mismatch=%d\n",
        layout.pName, layout.BodyCount, componentMismatch, physicsMismatch, fullMismatch);
}

// 1ステップごとに履歴へ保存し、Nフレーム前へ直接戻せることを確認します。
void TestHistory(const SceneLayout& layout)
{
    constexpr std::size_t HistoryLength = 60u;
    constexpr std::size_t FrameCount = 100u;
    TestScene test(layout);
    std::vector<SceneState> history(HistoryLength);
    std::vector<StateBits> frames;
    for (std::size_t frame = 0u; frame < FrameCount; ++frame)
    {
        test.Step();
        history[frame % HistoryLength].Capture(test.GetScene());
        frames.push_back(ReadState(test.GetScene()));
    }
    for (const std::size_t framesAgo : { std::size_t{ 1u }, std::size_t{ 10u }, HistoryLength - 1u })
    {
        const std::size_t frame = FrameCount - 1u - framesAgo;
        history[frame % HistoryLength].Restore(test.GetScene(), RestoreScope::All);
        Check(ReadState(test.GetScene()) == frames[frame], "a past frame is restored from the history");
        test.Step();
        Check(ReadState(test.GetScene()) == frames[frame + 1u], "the frame after the restored one is reproduced");
    }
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

void Measure(const SceneLayout& layout)
{
    constexpr std::size_t HistoryLength = 60u;
    constexpr int CaptureRounds = 10;
    TestScene test(layout);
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

    std::vector<SceneState> history(HistoryLength);
    const std::size_t bytesBefore = g_LiveAllocationBytes;
    for (SceneState& state : history)
    {
        state.Capture(test.GetScene());
    }
    const std::size_t historyBytes = g_LiveAllocationBytes - bytesBefore;

    // 2周目以降は確保済みの領域を再利用します。履歴が一巡した後の定常状態に相当します。
    std::vector<double> captureSamples;
    captureSamples.reserve(HistoryLength * CaptureRounds);
    const std::size_t allocationsBefore = g_AllocationCount;
    for (int round = 0; round < CaptureRounds; ++round)
    {
        for (SceneState& state : history)
        {
            const Clock::time_point start = Clock::now();
            state.Capture(test.GetScene());
            captureSamples.push_back(GetElapsedMilliseconds(start));
        }
    }
    const double allocationsPerCapture = static_cast<double>(g_AllocationCount - allocationsBefore)
        / static_cast<double>(captureSamples.size());

    std::vector<double> restoreSamples;
    for (const SceneState& state : history)
    {
        const Clock::time_point start = Clock::now();
        state.Restore(test.GetScene(), RestoreScope::All);
        restoreSamples.push_back(GetElapsedMilliseconds(start));
    }
    std::printf("measure,%s,bodies=%d,manifolds=%zu,step_p50_ms=%.4f,step_p95_ms=%.4f,capture_p50_ms=%.4f,"
        "capture_p95_ms=%.4f,restore_p50_ms=%.4f,restore_p95_ms=%.4f,bytes_per_frame=%zu,allocations_per_capture=%.1f\n",
        layout.pName, layout.BodyCount, test.GetScene().GetPhysicsWorld().GetContactManifolds().size(),
        GetPercentile(stepSamples, 0.5), GetPercentile(stepSamples, 0.95),
        GetPercentile(captureSamples, 0.5), GetPercentile(captureSamples, 0.95),
        GetPercentile(restoreSamples, 0.5), GetPercentile(restoreSamples, 0.95),
        historyBytes / HistoryLength, allocationsPerCapture);
}
}

int main(int argc, char** argv)
{
    const SceneLayout stacked{ "stacked", 100, 3, 1.3f, false };
    const SceneLayout centerOfMass{ "center-of-mass", 100, 3, 1.3f, true };
    const SceneLayout flat500{ "flat", 500, 1, 2.5f, false };
    const SceneLayout flat1000{ "flat", 1000, 1, 2.5f, false };
    try
    {
        TestReplay(stacked);
        TestReplay(centerOfMass);
        TestReplay(flat500);
        TestHistory(stacked);
        TestHistory(centerOfMass);
        TestFluidReplay();
        TestJellyReplay();
        if (argc > 1 && std::string_view(argv[1]) == "--measure")
        {
            Measure(stacked);
            Measure(flat500);
            Measure(flat1000);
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
