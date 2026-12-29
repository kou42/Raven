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
#include <memory>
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
    virtual ~SceneState() = default;
    virtual void Capture(Raven::Scene& scene) = 0;
    virtual void Restore(Raven::Scene& scene, RestoreScope scope) const = 0;
};

using SceneStateFactory = std::unique_ptr<SceneState> (*)();
SceneStateFactory g_CreateSceneState = nullptr;

template <auto Member, class TObject>
using MemberType = std::remove_cvref_t<decltype(std::declval<TObject&>().*Member)>;

// 非公開メンバーへのポインターをテンプレート引数で受け取る実装です。
// 明示的インスタンス化の引数にはアクセス検査が適用されないため、製品のヘッダーを変更せず、
// コンパイラ固有のオプションにも頼らずに状態を写し取れます。試験だけで使う手段です。
template <auto Slots, auto FreeIndices, auto DestroyQueue, auto Transforms, auto Accumulator, auto Storages,
    auto BroadPhase, auto Manifolds, auto PreviousManifolds, auto Joints, auto CenterOfMassBodies,
    auto Tick, auto TimeSeconds, auto BodyCenterOfMass>
class SceneStateImplementation final : public SceneState
{
public:
    void Capture(Raven::Scene& scene) override;
    void Restore(Raven::Scene& scene, RestoreScope scope) const override;

private:
    template <class TComponent>
    static Raven::ComponentStorage<TComponent>* FindStorage(Raven::Scene& scene)
    {
        auto& storages = scene.*Storages;
        const auto iterator = storages.find(std::type_index(typeid(TComponent)));
        if (iterator == storages.end())
        {
            return nullptr;
        }
        return static_cast<Raven::ComponentStorage<TComponent>*>(iterator->second.get());
    }

    static std::unique_ptr<SceneState> Create()
    {
        return std::make_unique<SceneStateImplementation>();
    }

    // 明示的インスタンス化でこの初期化も生成され、main()より前に生成関数が登録されます。
    static inline const bool s_IsRegistered = (g_CreateSceneState = &Create, true);

    std::tuple<
        Raven::ComponentStorage<Raven::TagComponent>,
        Raven::ComponentStorage<Raven::TransformComponent>,
        Raven::ComponentStorage<Raven::RigidBodyComponent>,
        Raven::ComponentStorage<Raven::ColliderComponent>> m_Components;
    std::vector<CenterOfMassRecord> m_CenterOfMass;
    MemberType<Slots, Raven::Scene> m_Slots;
    MemberType<FreeIndices, Raven::Scene> m_FreeIndices;
    MemberType<DestroyQueue, Raven::Scene> m_DestroyQueue;
    MemberType<Transforms, Raven::Scene> m_Transforms;
    float m_Accumulator = 0.0f;
    MemberType<BroadPhase, Ph::PhysicsWorld> m_BroadPhase;
    MemberType<Manifolds, Ph::PhysicsWorld> m_Manifolds;
    MemberType<PreviousManifolds, Ph::PhysicsWorld> m_PreviousManifolds;
    MemberType<Joints, Ph::PhysicsWorld> m_Joints;
    MemberType<CenterOfMassBodies, Ph::PhysicsWorld> m_CenterOfMassBodies;
    std::uint64_t m_Tick = 0u;
    double m_TimeSeconds = 0.0;
};

template <auto Slots, auto FreeIndices, auto DestroyQueue, auto Transforms, auto Accumulator, auto Storages,
    auto BroadPhase, auto Manifolds, auto PreviousManifolds, auto Joints, auto CenterOfMassBodies,
    auto Tick, auto TimeSeconds, auto BodyCenterOfMass>
void SceneStateImplementation<Slots, FreeIndices, DestroyQueue, Transforms, Accumulator, Storages,
    BroadPhase, Manifolds, PreviousManifolds, Joints, CenterOfMassBodies,
    Tick, TimeSeconds, BodyCenterOfMass>::Capture(Raven::Scene& scene)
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
            const auto& source = body.*BodyCenterOfMass;
            m_CenterOfMass.push_back({ source.m_Mode, source.m_pScene, source.m_Entity,
                source.m_IsBlocked, source.m_WasOverwritten });
        }
    }

    m_Slots = scene.*Slots;
    m_FreeIndices = scene.*FreeIndices;
    m_DestroyQueue = scene.*DestroyQueue;
    m_Transforms = scene.*Transforms;
    m_Accumulator = scene.*Accumulator;

    Ph::PhysicsWorld& world = scene.GetPhysicsWorld();
    m_BroadPhase = world.*BroadPhase;
    m_Manifolds = world.*Manifolds;
    m_PreviousManifolds = world.*PreviousManifolds;
    m_Joints = world.*Joints;
    m_CenterOfMassBodies = world.*CenterOfMassBodies;

    Ph::PhysicsSimulationWorld& simulation = scene.GetPhysicsSimulationWorld();
    m_Tick = simulation.*Tick;
    m_TimeSeconds = simulation.*TimeSeconds;
}

template <auto Slots, auto FreeIndices, auto DestroyQueue, auto Transforms, auto Accumulator, auto Storages,
    auto BroadPhase, auto Manifolds, auto PreviousManifolds, auto Joints, auto CenterOfMassBodies,
    auto Tick, auto TimeSeconds, auto BodyCenterOfMass>
void SceneStateImplementation<Slots, FreeIndices, DestroyQueue, Transforms, Accumulator, Storages,
    BroadPhase, Manifolds, PreviousManifolds, Joints, CenterOfMassBodies,
    Tick, TimeSeconds, BodyCenterOfMass>::Restore(Raven::Scene& scene, RestoreScope scope) const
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

    scene.*Slots = m_Slots;
    scene.*FreeIndices = m_FreeIndices;
    scene.*DestroyQueue = m_DestroyQueue;
    scene.*Transforms = m_Transforms;
    scene.*Accumulator = m_Accumulator;
    if (scope == RestoreScope::Components)
    {
        return;
    }

    Ph::PhysicsWorld& world = scene.GetPhysicsWorld();
    world.*BroadPhase = m_BroadPhase;
    world.*Manifolds = m_Manifolds;
    world.*PreviousManifolds = m_PreviousManifolds;
    world.*Joints = m_Joints;
    world.*CenterOfMassBodies = m_CenterOfMassBodies;

    Ph::PhysicsSimulationWorld& simulation = scene.GetPhysicsSimulationWorld();
    simulation.*Tick = m_Tick;
    simulation.*TimeSeconds = m_TimeSeconds;
    if (scope == RestoreScope::PhysicsState)
    {
        return;
    }

    std::size_t bodyIndex = 0u;
    for (auto& body : *FindStorage<Raven::RigidBodyComponent>(scene))
    {
        const CenterOfMassRecord& record = m_CenterOfMass[bodyIndex];
        auto& destination = body.*BodyCenterOfMass;
        destination.m_Mode = record.Mode;
        destination.m_pScene = record.pScene;
        destination.m_Entity = record.Entity;
        destination.m_IsBlocked = record.IsBlocked;
        destination.m_WasOverwritten = record.WasOverwritten;
        ++bodyIndex;
    }
}

template class SceneStateImplementation<
    &Raven::Scene::m_EntitySlots,
    &Raven::Scene::m_FreeEntityIndices,
    &Raven::Scene::m_DestroyQueue,
    &Raven::Scene::m_TransformSystem,
    &Raven::Scene::m_PhysicsAccumulator,
    &Raven::Scene::m_ComponentStorages,
    &Ph::PhysicsWorld::m_BroadPhase,
    &Ph::PhysicsWorld::m_Manifolds,
    &Ph::PhysicsWorld::m_PreviousManifolds,
    &Ph::PhysicsWorld::m_JointVelocityConstraints,
    &Ph::PhysicsWorld::m_CenterOfMassBodies,
    &Ph::PhysicsSimulationWorld::m_SimulationTick,
    &Ph::PhysicsSimulationWorld::m_SimulationTimeSeconds,
    &Raven::RigidBodyComponent::m_CenterOfMass>;

std::vector<std::unique_ptr<SceneState>> CreateHistory(std::size_t length)
{
    std::vector<std::unique_ptr<SceneState>> history;
    for (std::size_t index = 0u; index < length; ++index)
    {
        history.push_back(g_CreateSceneState());
    }
    return history;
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

    const std::unique_ptr<SceneState> saved = g_CreateSceneState();
    saved->Capture(test.GetScene());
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
    saved->Restore(test.GetScene(), RestoreScope::Components);
    const int componentMismatch = FindFirstMismatch(test, reference);
    Check(componentMismatch >= 0, "restoring only components diverges");

    saved->Restore(test.GetScene(), RestoreScope::PhysicsState);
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
        saved->Restore(test.GetScene(), RestoreScope::All);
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
    const std::vector<std::unique_ptr<SceneState>> history = CreateHistory(HistoryLength);
    std::vector<StateBits> frames;
    for (std::size_t frame = 0u; frame < FrameCount; ++frame)
    {
        test.Step();
        history[frame % HistoryLength]->Capture(test.GetScene());
        frames.push_back(ReadState(test.GetScene()));
    }
    for (const std::size_t framesAgo : { std::size_t{ 1u }, std::size_t{ 10u }, HistoryLength - 1u })
    {
        const std::size_t frame = FrameCount - 1u - framesAgo;
        history[frame % HistoryLength]->Restore(test.GetScene(), RestoreScope::All);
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

    const std::vector<std::unique_ptr<SceneState>> history = CreateHistory(HistoryLength);
    const std::size_t bytesBefore = g_LiveAllocationBytes;
    for (const std::unique_ptr<SceneState>& state : history)
    {
        state->Capture(test.GetScene());
    }
    const std::size_t historyBytes = g_LiveAllocationBytes - bytesBefore;

    // 2周目以降は確保済みの領域を再利用します。履歴が一巡した後の定常状態に相当します。
    std::vector<double> captureSamples;
    captureSamples.reserve(HistoryLength * CaptureRounds);
    const std::size_t allocationsBefore = g_AllocationCount;
    for (int round = 0; round < CaptureRounds; ++round)
    {
        for (const std::unique_ptr<SceneState>& state : history)
        {
            const Clock::time_point start = Clock::now();
            state->Capture(test.GetScene());
            captureSamples.push_back(GetElapsedMilliseconds(start));
        }
    }
    const double allocationsPerCapture = static_cast<double>(g_AllocationCount - allocationsBefore)
        / static_cast<double>(captureSamples.size());

    std::vector<double> restoreSamples;
    for (const std::unique_ptr<SceneState>& state : history)
    {
        const Clock::time_point start = Clock::now();
        state->Restore(test.GetScene(), RestoreScope::All);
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
