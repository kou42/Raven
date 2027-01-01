#include <cassert>
#include <cmath>
#include <memory>
#include <vector>
#include <cstdio>

#include "Raven/Physics/Collision/AABB.h"
#include "Raven/Physics/Collision/CollisionDetection.h"
#include "Raven/Physics/Collision/DynamicAABBTreeValidation.h"
#include "Raven/Physics/Collision/OBB.h"
#include "Raven/Physics/Collision/StaticSDFCollider.h"
#include "Raven/Physics/Debug/DestructionWallScene.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Physics/Field/DenseSDF.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Physics/Solver/ContactSolver.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Scene/Scene.h"

namespace Raven::ph::tests
{
namespace
{

bool NearlyEqual(float a, float b, float epsilon = 1.0e-5f)
{
    return std::abs(a - b) <= epsilon;
}

bool IsFinite(const math::Vec3& value)
{
    return std::isfinite(value.x)
        && std::isfinite(value.y)
        && std::isfinite(value.z);
}

Entity CreateBox(Scene& scene, const math::Vec3& position, BodyType type)
{
    Entity entity = scene.CreateEntity("PhysicsSelfTestBox");

    auto& transform = entity.GetComponent<TransformComponent>();
    transform.Position = position;

    auto& collider = entity.AddComponent<ColliderComponent>();
    collider.Type = ColliderType::Box;
    collider.HalfExtents = { 0.5f, 0.5f, 0.5f };
    collider.Restitution = 0.0f;
    collider.StaticFriction = 0.7f;
    collider.DynamicFriction = 0.5f;

    auto& body = entity.AddComponent<RigidBodyComponent>();
    body.SetBodyType(type);
    body.LinearDamping = 0.01f;
    body.AngularDamping = 0.01f;
    body.AllowSleep = false;

    return entity;
}

struct StackResult
{
    float MaxSpeed = 0.0f;
    float TopHeight = 0.0f;
    float MaximumPenetration = 0.0f;
    bool AllFinite = true;
    std::size_t PersistentImpulseFrames = 0;
};

StackResult RunBoxStackScenario(bool warmStart, uint32_t iterations)
{
    Scene scene;
    PhysicsWorld world;

    ContactSolverSettings settings{};
    settings.EnableWarmStart = warmStart;
    settings.VelocityIterations = iterations;
    world.SetSolverSettings(settings);

    Entity floor = CreateBox(scene, { 0.0f, -0.5f, 0.0f }, BodyType::Static);
    floor.GetComponent<ColliderComponent>().HalfExtents = { 5.0f, 0.5f, 5.0f };

    std::vector<Entity> boxes;
    for (int i = 0; i < 8; ++i)
    {
        boxes.push_back(CreateBox(scene, { 0.0f, 0.5f + i * 1.002f, 0.0f }, BodyType::Dynamic));
    }

    StackResult result{};

    // 10秒相当のステップを回し、安定性・最大貫通・Warm Start継続性を計測します。
    for (int step = 0; step < 600; ++step)
    {
        world.Step(scene, 1.0f / 60.0f);

        for (Entity box : boxes)
        {
            const auto& transform = box.GetComponent<TransformComponent>();
            const auto& body = box.GetComponent<RigidBodyComponent>();

            result.AllFinite = result.AllFinite
                && IsFinite(transform.Position)
                && IsFinite(body.LinearVelocity)
                && IsFinite(body.AngularVelocity);
            result.MaxSpeed = std::max(result.MaxSpeed, std::sqrt(body.LinearVelocity.LengthSq()));
        }

        bool foundImpulse = false;
        for (const auto& manifold : world.GetContactManifolds())
        {
            for (std::size_t i = 0; i < manifold.PointCount; ++i)
            {
                result.MaximumPenetration = std::max(
                    result.MaximumPenetration,
                    manifold.Points[i].Penetration);

                if (manifold.Points[i].AccumulatedNormalImpulse > 1.0e-5f)
                {
                    foundImpulse = true;
                }
            }
        }

        if (foundImpulse)
        {
            ++result.PersistentImpulseFrames;
        }
    }

    result.TopHeight = boxes.back().GetComponent<TransformComponent>().Position.y;
    return result;
}

} // namespace

void RunDynamicAABBTreeSelfTests()
{
    // 動的ツリーの作成・移動・削除と妥当性検証が壊れていないことを確認します。
    DynamicAABBTree tree;

    const uint32_t a = tree.CreateProxy(AABB{ { -1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f } }, 0u);
    const uint32_t b = tree.CreateProxy(AABB{ { 3.0f, -1.0f, -1.0f }, { 5.0f, 1.0f, 1.0f } }, 0u);
    const uint32_t c = tree.CreateProxy(AABB{ { 7.0f, -1.0f, -1.0f }, { 9.0f, 1.0f, 1.0f } }, 0u);

    assert(ValidateDynamicAABBTree(tree).IsValid());
    assert(tree.MoveProxy(a, AABB{ { -0.95f, -1.0f, -1.0f }, { 1.05f, 1.0f, 1.0f } }, { 0.05f, 0.0f, 0.0f }) == false);
    assert(tree.MoveProxy(b, AABB{ { 20.0f, -1.0f, -1.0f }, { 22.0f, 1.0f, 1.0f } }, { 17.0f, 0.0f, 0.0f }));

    uint32_t count = 0;
    tree.Query(AABB{ { -2.0f, -2.0f, -2.0f }, { 2.0f, 2.0f, 2.0f } },
        [&](uint64_t, uint32_t proxy)
        {
            if (proxy == a)
            {
                ++count;
            }
            return true;
        });

    assert(count == 1);

    tree.DestroyProxy(c);
    tree.DestroyProxy(b);
    tree.DestroyProxy(a);
    assert(ValidateDynamicAABBTree(tree).IsValid());
}

void RunOBBFoundationSelfTests()
{
    // OBB基礎: 回転後の軸が正規化され、姿勢計算が崩れていないことを確認します。
    ColliderComponent collider{};
    collider.Type = ColliderType::Box;
    collider.HalfExtents = { 1.0f, 0.5f, 0.25f };

    TransformComponent transform{};
    transform.Rotation = { 0.0f, 0.0f, 0.785398163f };

    OBB box{};
    assert(ComputeBoxOBB(transform, collider, box));
    assert(NearlyEqual(box.Axis[0].Length(), 1.0f, 1.0e-4f));
}

void RunOBBRayCastSelfTests()
{
    // OBBとAABBのレイ判定差分を使い、回転Box専用判定が効いていることを確認します。
    TransformComponent transform{};
    transform.Rotation = { 0.0f, 0.0f, 0.785398163f };

    ColliderComponent collider{};
    collider.Type = ColliderType::Box;
    collider.HalfExtents = { 1.0f, 0.25f, 0.5f };

    OBB box{};
    assert(ComputeBoxOBB(transform, collider, box));

    float fraction = 0.0f;
    math::Vec3 normal{};

    assert(box.RayCast({ -2.0f, -2.0f, 0.0f }, { 1.0f, 1.0f, 0.0f }, 10.0f, fraction, &normal));

    AABB aabb{};
    assert(ComputeColliderAABB(transform, collider, aabb));

    const math::Vec3 start{ aabb.Max.x - 0.02f, -2.0f, 0.0f };
    // xが投影AABB内なら長い垂直RayはOBBにも到達します（この入力ではfraction約2.51）。
    // AABBだけを通過する下側の空白で止め、Broad Phaseのfalse positiveを正しく検証します。
    assert(aabb.RayCast(start, { 0.0f, 1.0f, 0.0f }, 2.0f, fraction, &normal));
    assert(box.RayCast(start, { 0.0f, 1.0f, 0.0f }, 2.0f, fraction, &normal) == false);
}

void RunStaticMeshRayCastSelfTests()
{
    Scene scene;
    PhysicsWorld world;

    // Terrainの最小モデルとして水平Quadを2 Triangleで構成します。
    // Entity PositionとCollider Offsetを両方設定し、AABB計算とTriangle RayCastが
    // 同じworld変換規約を使っていることも同時に確認します。
    std::vector<MeshVertex> vertices{
        MeshVertex{ math::Vec3{ -2.0f, 0.0f, -2.0f } },
        MeshVertex{ math::Vec3{  2.0f, 0.0f, -2.0f } },
        MeshVertex{ math::Vec3{  2.0f, 0.0f,  2.0f } },
        MeshVertex{ math::Vec3{ -2.0f, 0.0f,  2.0f } }
    };
    std::vector<uint32_t> indices{ 0u, 1u, 2u, 0u, 2u, 3u };
    const std::shared_ptr<MeshGeometry> geometry =
        std::make_shared<MeshGeometry>(std::move(vertices), std::move(indices));

    Entity terrain = scene.CreateEntity("StaticMeshRayCastTerrain");
    terrain.GetComponent<TransformComponent>().Position = { 0.0f, 1.0f, 0.0f };

    ColliderComponent& collider = terrain.AddComponent<ColliderComponent>();
    collider.Type = ColliderType::StaticMesh;
    collider.Offset = { 0.0f, 0.5f, 0.0f };
    collider.StaticMeshGeometry = geometry;

    const math::Vec3 rayOrigin{ 0.0f, 5.0f, 0.0f };
    const math::Vec3 rayDirection{ 0.0f, -1.0f, 0.0f };

    // 既定RayCastはMouse Picking向けにDynamicだけを見るため、RigidBodyを持たないTerrainは除外されます。
    PhysicsRayCastHit defaultHit{};
    assert(world.RayCast(scene, rayOrigin, rayDirection, 10.0f, defaultHit) == false);

    PhysicsRayCastFilter filter = PhysicsRayCastFilter::All();
    filter.IncludePlanes = false;

    PhysicsRayCastHit hit{};
    assert(world.RayCast(scene, rayOrigin, rayDirection, 10.0f, filter, hit));
    assert(hit.HitEntity == terrain);
    assert(NearlyEqual(hit.Fraction, 3.5f));
    assert(NearlyEqual(hit.Point.x, 0.0f));
    assert(NearlyEqual(hit.Point.y, 1.5f));
    assert(NearlyEqual(hit.Point.z, 0.0f));
    assert(NearlyEqual(hit.Normal.x, 0.0f));
    assert(NearlyEqual(hit.Normal.y, 1.0f));
    assert(NearlyEqual(hit.Normal.z, 0.0f));

    // GroundQueryはPhysicsWorld::RayCastを共有するため、StaticMesh dispatchが接続されれば
    // Character Controller用の床問い合わせも同じTerrain Triangleをそのまま利用できます。
    PhysicsGroundQuerySettings groundSettings{};
    groundSettings.MaxDistance = 3.0f;
    groundSettings.IncludePlanes = false;

    PhysicsGroundQueryHit groundHit{};
    assert(world.GroundQuery(
        scene,
        math::Vec3{ 0.0f, 3.0f, 0.0f },
        groundSettings,
        groundHit));
    assert(groundHit.HitEntity == terrain);
    assert(NearlyEqual(groundHit.Distance, 1.5f));
    assert(NearlyEqual(groundHit.Point.y, 1.5f));
    assert(NearlyEqual(groundHit.Normal.y, 1.0f));
}

void RunSphereBoxSelfTests()
{
    // 球-箱の衝突/非衝突境界でマニホールド生成可否を検証します。
    ColliderComponent sphere{};
    sphere.Type = ColliderType::Sphere;
    sphere.Radius = 1.0f;

    ColliderComponent box{};
    box.Type = ColliderType::Box;
    box.HalfExtents = { 1.0f, 1.0f, 1.0f };

    TransformComponent boxTransform{};
    TransformComponent sphereTransform{};
    ContactManifold manifold{};

    sphereTransform.Position = { 1.5f, 0.0f, 0.0f };
    assert(GenerateSphereBoxManifold(Entity{}, sphereTransform, sphere, Entity{}, boxTransform, box, manifold));

    sphereTransform.Position = { 4.0f, 0.0f, 0.0f };
    assert(GenerateSphereBoxManifold(Entity{}, sphereTransform, sphere, Entity{}, boxTransform, box, manifold) == false);
}

void RunBoxPlaneSelfTests()
{
    // Box-Planeの基本契約をまとめて検証します。
    // 水平なBoxが面で接触した場合は底面4頂点が接触点となり、
    // それぞれがVertex(Box)-Face(Plane)として識別されることを保証します。
    ColliderComponent box{};
    box.Type = ColliderType::Box;
    box.HalfExtents = { 1.0f, 1.0f, 1.0f };

    ColliderComponent plane{};
    plane.Type = ColliderType::Plane;
    plane.PlaneNormal = { 0.0f, 1.0f, 0.0f };

    TransformComponent boxTransform{};
    TransformComponent planeTransform{};
    ContactManifold manifold{};

    // Box底面(y=-1)をPlane(y=0)へ0.1だけ貫通させます。
    // 水平面接触なので4頂点すべてが同じ深さで接触するはずです。
    boxTransform.Position = { 0.0f, 0.9f, 0.0f };
    assert(GenerateBoxPlaneManifold(
        Entity{}, boxTransform, box, Entity{}, planeTransform, plane, manifold));
    assert(manifold.PointCount == 4);
    assert(NearlyEqual(manifold.Normal.x, 0.0f));
    assert(NearlyEqual(manifold.Normal.y, -1.0f));
    assert(NearlyEqual(manifold.Normal.z, 0.0f));

    for (std::size_t i = 0; i < manifold.PointCount; ++i)
    {
        const ContactPoint& point = manifold.Points[i];
        assert(NearlyEqual(point.Position.y, 0.0f, 1.0e-4f));
        assert(NearlyEqual(point.Penetration, 0.1f, 1.0e-4f));
        assert(point.Feature.IsValid());
        assert(point.Feature.TypeA == ContactFeatureType::Vertex);
        assert(point.Feature.TypeB == ContactFeatureType::Face);
    }

    // Planeから十分離したBoxではManifoldを生成してはいけません。
    boxTransform.Position = { 0.0f, 2.5f, 0.0f };
    ContactManifold separated{};
    assert(GenerateBoxPlaneManifold(
        Entity{}, boxTransform, box, Entity{}, planeTransform, plane, separated) == false);

    // 回転BoxでもOBBのワールド頂点を使って判定できることを確認します。
    // Z軸回転により底面の一部だけがPlaneへ入り、支持点が生成されます。
    boxTransform.Position = { 0.0f, 1.2f, 0.0f };
    boxTransform.Rotation = { 0.0f, 0.0f, 0.35f };
    ContactManifold rotated{};
    assert(GenerateBoxPlaneManifold(
        Entity{}, boxTransform, box, Entity{}, planeTransform, plane, rotated));
    assert(rotated.PointCount > 0);
    assert(rotated.PointCount <= 4);

    for (std::size_t i = 0; i < rotated.PointCount; ++i)
    {
        const ContactPoint& point = rotated.Points[i];
        assert(point.Penetration >= 0.0f);
        assert(NearlyEqual(point.Position.y, 0.0f, 1.0e-4f));
        assert(point.Feature.IsValid());
        assert(point.Feature.TypeA == ContactFeatureType::Vertex);
        assert(point.Feature.TypeB == ContactFeatureType::Face);
    }
}

void RunBoxBoxSelfTests()
{
    // 箱-箱の基本重なり判定が、距離に応じて正しく切り替わることを検証します。
    ColliderComponent a{};
    a.Type = ColliderType::Box;
    a.HalfExtents = { 1.0f, 1.0f, 1.0f };

    ColliderComponent b = a;

    TransformComponent transformA{};
    TransformComponent transformB{};
    ContactManifold manifold{};

    transformB.Position = { 1.5f, 0.0f, 0.0f };
    assert(GenerateBoxBoxManifold(Entity{}, transformA, a, Entity{}, transformB, b, manifold));

    transformB.Position = { 3.0f, 0.0f, 0.0f };
    assert(GenerateBoxBoxManifold(Entity{}, transformA, a, Entity{}, transformB, b, manifold) == false);

    // 積み上げ中の微小回転では、面の支持点を数値誤差だけで単一Edgeへ縮めません。
    a.HalfExtents = math::Vec3(0.5f, 0.5f, 0.5f);
    b = a;
    transformB.Position = math::Vec3(0, 0.999f, 0);
    for (float tilt : {-0.0004f, -0.0002f, 0.0002f, 0.0004f})
    {
        transformB.Rotation = math::Vec3(tilt, tilt * 0.75f, tilt * -0.5f);
        assert(GenerateBoxBoxManifold(Entity{}, transformA, a, Entity{}, transformB, b, manifold) == true);
        assert(manifold.PointCount >= 2);
        transformB.Position.y = 1.01f;
        assert(GenerateBoxBoxManifold(Entity{}, transformA, a, Entity{}, transformB, b, manifold) == false);
        transformB.Position.y = 0.999f;
    }

    // 軸選択の優先度を変えても、本来の斜交した辺接触は1点のまま扱います。
    a.HalfExtents = math::Vec3(1, 0.15f, 0.15f);
    b = a;
    transformB.Position = math::Vec3(0, 0.15f, 0);
    transformB.Rotation = math::Vec3(0.3f, 0.6f, 0.4f);
    assert(GenerateBoxBoxManifold(Entity{}, transformA, a, Entity{}, transformB, b, manifold) == true);
    assert(manifold.PointCount == 1);
    assert(manifold.Points[0].Feature.TypeA == ContactFeatureType::Edge);
    assert(manifold.Points[0].Feature.TypeB == ContactFeatureType::Edge);
}

void RunContactFeatureIDSelfTests()
{
    // 永続接触キーとして使うFeature IDが、回転後も生成されることを検証します。
    ColliderComponent a{};
    a.Type = ColliderType::Box;
    a.HalfExtents = { 1.0f, 1.0f, 1.0f };

    ColliderComponent b = a;

    TransformComponent transformA{};
    TransformComponent transformB{};
    transformB.Position = { 1.5f, 0.0f, 0.0f };

    ContactManifold manifold{};
    assert(GenerateBoxBoxManifold(Entity{}, transformA, a, Entity{}, transformB, b, manifold));
    assert(manifold.PointCount > 0);

    for (std::size_t i = 0; i < manifold.PointCount; ++i)
    {
        // Feature IDは接触点の幾何対応を保持し、永続接触の再対応付けに使われます。
        assert(manifold.Points[i].Feature.IsValid());
        assert((manifold.Points[i].Feature.TypeA == ContactFeatureType::Face
            && manifold.Points[i].Feature.TypeB == ContactFeatureType::Vertex)
            || (manifold.Points[i].Feature.TypeA == ContactFeatureType::Vertex
                && manifold.Points[i].Feature.TypeB == ContactFeatureType::Face));
    }

    transformB.Rotation = { 0.0f, 0.0f, 0.08f };
    ContactManifold rotated{};

    assert(GenerateBoxBoxManifold(Entity{}, transformA, a, Entity{}, transformB, b, rotated));
    assert(rotated.PointCount > 0);

    for (std::size_t i = 0; i < rotated.PointCount; ++i)
    {
        assert(rotated.Points[i].Feature.IsValid());
    }
}

void RunAngularDynamicsSelfTests()
{
    // トルク入力が角速度へ反映される最短経路を確認します。
    Scene scene;
    PhysicsWorld world;
    world.SetGravity({ 0.0f, 0.0f, 0.0f });

    Entity entity = CreateBox(scene, { 0.0f, 0.0f, 0.0f }, BodyType::Dynamic);
    auto& body = entity.GetComponent<RigidBodyComponent>();

    world.AddTorque(scene, entity, { 0.0f, 0.0f, 1.0f });
    world.Step(scene, 1.0f / 60.0f);

    assert(body.AngularVelocity.z > 0.0f);
}

void RunPointImpulseSelfTests()
{
    // 対称な点インパルスで並進が相殺され、回転のみ残ることを確認します。
    Scene scene;
    PhysicsWorld world;

    Entity entity = CreateBox(scene, { 0.0f, 0.0f, 0.0f }, BodyType::Dynamic);
    auto& body = entity.GetComponent<RigidBodyComponent>();

    world.AddImpulseAtPoint(scene, entity, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.5f, 0.0f });
    world.AddImpulseAtPoint(scene, entity, { -1.0f, 0.0f, 0.0f }, { 0.0f, -0.5f, 0.0f });

    assert(body.LinearVelocity.LengthSq() <= 1.0e-12f);
    assert(std::abs(body.AngularVelocity.z) > 1.0e-5f);
}

void RunAngularPositionSolverSelfTests()
{
    // 位置補正フェーズで回転補正が必要なケース/不要なケースを分けて検証します。
    ContactSolverSettings settings{};
    settings.EnableWarmStart = false;
    settings.VelocityIterations = 1;
    settings.PositionIterations = 4;
    settings.PositionCorrectionPercent = 0.8f;
    settings.PenetrationSlop = 0.0f;

    {
        Scene scene;
        Entity a = CreateBox(scene, { 0.0f, 0.0f, 0.0f }, BodyType::Dynamic);
        Entity b = CreateBox(scene, { 0.0f, 0.0f, 0.0f }, BodyType::Static);

        auto& body = a.GetComponent<RigidBodyComponent>();
        auto& transform = a.GetComponent<TransformComponent>();

        ContactManifold manifold{};
        manifold.A = a;
        manifold.B = b;
        manifold.Normal = { 1.0f, 0.0f, 0.0f };
        manifold.PointCount = 1;
        manifold.Points[0].Position = { 0.0f, 0.5f, 0.0f };
        manifold.Points[0].Penetration = 0.2f;

        std::vector<ContactManifold> manifolds{ manifold };
        SolveContactManifolds(scene, manifolds, 1.0f / 60.0f, settings);

        assert(transform.Position.x < 0.0f);
        assert(body.OrientationInitialized);
        assert(std::abs(transform.Rotation.z) > 1.0e-5f);
        assert(body.LinearVelocity.LengthSq() <= 1.0e-12f);
        assert(body.AngularVelocity.LengthSq() <= 1.0e-12f);
        assert(manifolds[0].Points[0].Penetration < 0.2f);
    }

    {
        Scene scene;
        Entity a = CreateBox(scene, { 0.0f, 0.0f, 0.0f }, BodyType::Dynamic);
        Entity b = CreateBox(scene, { 0.0f, 0.0f, 0.0f }, BodyType::Static);

        auto& body = a.GetComponent<RigidBodyComponent>();
        auto& transform = a.GetComponent<TransformComponent>();

        ContactManifold manifold{};
        manifold.A = a;
        manifold.B = b;
        manifold.Normal = { 1.0f, 0.0f, 0.0f };
        manifold.PointCount = 1;
        manifold.Points[0].Position = { 0.0f, 0.0f, 0.0f };
        manifold.Points[0].Penetration = 0.2f;

        std::vector<ContactManifold> manifolds{ manifold };
        SolveContactManifolds(scene, manifolds, 1.0f / 60.0f, settings);

        assert(transform.Position.x < 0.0f);
        assert(std::abs(transform.Rotation.z) <= 1.0e-6f);
        assert(body.AngularVelocity.LengthSq() <= 1.0e-12f);
    }
}

void RunContactAnchorPositionSelfTests()
{
    // ローカルアンカー固定により、反復回数増加で貫通が減ることを検証します。
    auto solve = [](uint32_t iterations)
    {
        Scene scene;
        Entity a = CreateBox(scene, { 0.0f, 0.0f, 0.0f }, BodyType::Dynamic);
        Entity b = CreateBox(scene, { 0.0f, 0.0f, 0.0f }, BodyType::Static);

        ContactManifold manifold{};
        manifold.A = a;
        manifold.B = b;
        manifold.Normal = { 1.0f, 0.0f, 0.0f };
        manifold.PointCount = 1;
        manifold.Points[0].Position = { 0.0f, 0.5f, 0.0f };
        manifold.Points[0].Penetration = 0.25f;

        ContactSolverSettings settings{};
        settings.EnableWarmStart = false;
        settings.VelocityIterations = 1;
        settings.PositionIterations = iterations;
        settings.PositionCorrectionPercent = 0.5f;
        settings.PenetrationSlop = 0.0f;

        std::vector<ContactManifold> manifolds{ manifold };
        SolveContactManifolds(scene, manifolds, 1.0f / 60.0f, settings);

        assert(manifolds[0].Points[0].PositionAnchorsInitialized);
        assert(IsFinite(a.GetComponent<TransformComponent>().Position));
        assert(IsFinite(a.GetComponent<RigidBodyComponent>().AngularVelocity));

        // Penetration診断値は最終反復の「補正前」です。1反復では初期値のままなので、
        // 収束検証では出力姿勢から固定アンカーをWorldへ戻し、補正後の幾何誤差を測ります。
        const ContactPoint& point = manifolds[0].Points[0];
        const auto& transformA = a.GetComponent<TransformComponent>();
        const auto& transformB = b.GetComponent<TransformComponent>();
        const auto& bodyA = a.GetComponent<RigidBodyComponent>();
        const auto& bodyB = b.GetComponent<RigidBodyComponent>();
        const math::Quat rotationA = bodyA.OrientationInitialized == true
            ? bodyA.Orientation : PhysicsOrientationFromEuler(transformA.Rotation);
        const math::Quat rotationB = bodyB.OrientationInitialized == true
            ? bodyB.Orientation : PhysicsOrientationFromEuler(transformB.Rotation);
        const math::Vec3 anchorA = transformA.Position + rotationA.Normalized().Rotate(point.LocalAnchorA);
        const math::Vec3 anchorB = transformB.Position + rotationB.Normalized().Rotate(point.LocalAnchorB);
        return std::max(-(point.InitialSeparation + math::Vec3::Dot(anchorB - anchorA, manifold.Normal)), 0.0f);
    };

    const float afterOne = solve(1);
    const float afterFour = solve(4);

    assert(afterOne < 0.25f);
    assert(afterFour < afterOne);
    assert(afterFour >= 0.0f);
}

void RunContactPersistenceWarmStartSelfTests()
{
    // Warm Start有効時に、積み上げ安定性と接触継続が改善することを確認します。
    // 8段を10秒維持する条件はEngine既定の反復予算で比較します。1反復は8段全体の支持力が
    // 収束する保証を持たないため、下の単点テストでWarm Startの運動量整合性を別に確認します。
    const uint32_t iterations = ContactSolverSettings{}.VelocityIterations;
    const StackResult cold = RunBoxStackScenario(false, iterations);
    const StackResult warm = RunBoxStackScenario(true, iterations);
    std::fprintf(stderr, "Stack cold height=%g penetration=%g speed=%g persistent=%zu; warm height=%g penetration=%g speed=%g persistent=%zu\n",
        cold.TopHeight, cold.MaximumPenetration, cold.MaxSpeed, cold.PersistentImpulseFrames,
        warm.TopHeight, warm.MaximumPenetration, warm.MaxSpeed, warm.PersistentImpulseFrames);

    assert(cold.AllFinite && warm.AllFinite);
    assert(warm.PersistentImpulseFrames > 0);
    assert(warm.TopHeight > 6.5f && warm.TopHeight < 8.5f);
    assert(warm.MaximumPenetration <= cold.MaximumPenetration + 0.05f);
}

void RunWarmStartFrictionBasisSelfTests()
{
    Scene scene;
    Entity a = CreateBox(scene, {}, BodyType::Static);
    Entity b = CreateBox(scene, {}, BodyType::Dynamic);
    auto& body = b.GetComponent<RigidBodyComponent>();
    ContactManifold contact;
    contact.A = a;
    contact.B = b;
    contact.Normal = math::Vec3(0, 1, 0);
    contact.StaticFriction = 1;
    contact.DynamicFriction = 1;
    contact.PointCount = 1;
    contact.Points[0].AccumulatedNormalImpulse = 1;
    contact.Points[0].CachedTangent = math::Vec3(1, 0, 0);
    contact.Points[0].AccumulatedTangentImpulse = -0.25f;
    ContactSolverSettings settings;
    settings.VelocityIterations = 1;
    settings.PositionCorrectionPercent = 0;
    std::vector<ContactManifold> contacts{contact};
    // 前Stepと滑り方向が反転・回転する場合も、保存したWorld摩擦Impulseが実運動量差と一致する必要があります。
    // 2 Step目はその保存値をWarm Startへ戻し、架空のImpulseが再適用されないことを確認します。
    for (int step = 0; step < 2; ++step)
    {
        body.LinearVelocity = math::Vec3(-0.25f, -1, -0.25f);
        SolveContactManifolds(scene, contacts, 1.0f / 60.0f, settings);
        assert(body.LinearVelocity.LengthSq() < 1.0e-10f);
        const auto& point = contacts[0].Points[0];
        const math::Vec3 stored = point.CachedTangent * point.AccumulatedTangentImpulse;
        assert(NearlyEqual(stored.x, 0.25f));
        assert(NearlyEqual(stored.y, 0));
        assert(NearlyEqual(stored.z, 0.25f));
    }
}

void RunBoxStackStressTest()
{
    // 高反復設定で長時間ステップしても数値破綻しないことを確認します。
    const StackResult result = RunBoxStackScenario(true, 8);

    assert(result.AllFinite);
    assert(result.PersistentImpulseFrames > 100);
    assert(result.TopHeight > 6.5f && result.TopHeight < 8.5f);
    assert(result.MaximumPenetration < 0.25f);
}

// Plane一覧はStep内だけ保持します。形状の種類・順序と、Step間のPlane移動/削除を
// 全Collider走査の参照結果と比較し、キャッシュの取り残しと接触順の変化を防ぎます。
// 反発の大きさが反復回数によらないことと、静止した剛体が接触したままSleepを続けることを確認します。
void RunRestitutionAndRestSelfTests()
{
    constexpr float StepSeconds = 1.0f / 60.0f;
    for (const uint32_t iterations : { 1u, 2u, 8u })
    {
        Scene scene;
        PhysicsWorld world;
        world.GetSolverSettings().VelocityIterations = iterations;
        Entity floor = CreateBox(scene, { 0.0f, -0.5f, 0.0f }, BodyType::Static);
        floor.GetComponent<ColliderComponent>().Restitution = 0.5f;
        Entity ball = CreateBox(scene, { 0.0f, 0.499f, 0.0f }, BodyType::Dynamic);
        auto& collider = ball.GetComponent<ColliderComponent>();
        collider.Type = ColliderType::Sphere;
        collider.Radius = 0.5f;
        collider.Restitution = 0.5f;
        ball.GetComponent<RigidBodyComponent>().LinearVelocity = { 0.0f, -4.0f, 0.0f };
        world.Step(scene, StepSeconds);
        assert(std::abs(ball.GetComponent<RigidBodyComponent>().LinearVelocity.y - 2.08f) < 0.02f);
    }

    Scene scene;
    PhysicsWorld world;
    Entity floor = CreateBox(scene, { 0.0f, -0.5f, 0.0f }, BodyType::Static);
    Entity lower = CreateBox(scene, { 0.0f, 0.5f, 0.0f }, BodyType::Dynamic);
    Entity upper = CreateBox(scene, { 0.0f, 1.5f, 0.0f }, BodyType::Dynamic);
    const auto isSleeping = [](Entity entity)
    {
        return entity.GetComponent<RigidBodyComponent>().IsSleeping;
    };
    const auto step = [&](int count)
    {
        for (int index = 0; index < count; ++index)
        {
            world.Step(scene, StepSeconds);
        }
    };
    lower.GetComponent<RigidBodyComponent>().AllowSleep = true;
    upper.GetComponent<RigidBodyComponent>().AllowSleep = true;
    step(300);
    for (int index = 0; index < 60; ++index)
    {
        step(1);
        assert(isSleeping(lower) && isSleeping(upper));
    }

    // Componentの速度やTransformを直接変えた場合も、Sleepしたまま取り残されません。
    upper.GetComponent<RigidBodyComponent>().LinearVelocity = { 0.0f, 2.0f, 0.0f };
    step(1);
    assert(isSleeping(lower) == false && upper.GetComponent<RigidBodyComponent>().LinearVelocity.y > 1.5f);
    step(600);
    assert(isSleeping(lower) && isSleeping(upper));
    floor.GetComponent<TransformComponent>().Position.y = -0.495f;
    step(1);
    assert(isSleeping(lower) == false && isSleeping(upper) == false);
    step(600);
    assert(isSleeping(lower) && isSleeping(upper));
    const float height = upper.GetComponent<TransformComponent>().Position.y;
    world.SetGravity({ 0.0f, 3.0f, 0.0f });
    step(1);
    assert(isSleeping(upper) == false);
    world.SetGravity({ 0.0f, -9.81f, 0.0f });
    step(600);
    assert(isSleeping(upper));
    scene.DestroyEntity(floor);
    step(30);
    assert(upper.GetComponent<TransformComponent>().Position.y < height - 0.5f);
}

void RunPlaneCollectionSelfTests()
{
    Scene scene;
    PhysicsWorld world;
    for (uint32_t i = 0u; i < 3u; ++i)
    {
        Entity shape = scene.CreateEntity("PlaneCollectionShape");
        shape.GetComponent<TransformComponent>().Position = { static_cast<float>(i) * 3.0f, 0.1f, 0.0f };
        auto& collider = shape.AddComponent<ColliderComponent>();
        collider.Type = i == 0u ? ColliderType::Sphere : (i == 1u ? ColliderType::Box : ColliderType::Capsule);
        collider.IsTrigger = true; // 接触応答による位置変化を分離し、検出だけを比較します。
    }

    const auto checkContacts = [&scene, &world](std::size_t expectedManifoldCount)
    {
        std::vector<ContactManifold> expected;
        for (auto [shape, transform, collider] : scene.View<TransformComponent, ColliderComponent>())
        {
            for (auto [plane, planeTransform, planeCollider] : scene.View<TransformComponent, ColliderComponent>())
            {
                if (planeCollider.Type != ColliderType::Plane)
                {
                    continue;
                }
                ContactManifold contact{};
                bool generated = false;
                if (collider.Type == ColliderType::Sphere)
                {
                    generated = GenerateSpherePlaneManifold(shape, transform, collider, plane, planeTransform, planeCollider, contact);
                }
                else if (collider.Type == ColliderType::Box)
                {
                    generated = GenerateBoxPlaneManifold(shape, transform, collider, plane, planeTransform, planeCollider, contact);
                }
                else if (collider.Type == ColliderType::Capsule)
                {
                    generated = GenerateCapsulePlaneManifold(shape, transform, collider, plane, planeTransform, planeCollider, contact);
                }
                if (generated == true)
                {
                    expected.push_back(contact);
                }
            }
        }
        // 参照側も空のままなら一致する、という無意味な成功を避けます。
        assert(expected.size() == expectedManifoldCount);
        world.Step(scene, 1.0f / 60.0f);
        const auto& actual = world.GetContactManifolds();
        assert(actual.size() == expected.size());
        for (std::size_t i = 0u; i < expected.size(); ++i)
        {
            assert(actual[i].A == expected[i].A && actual[i].B == expected[i].B);
            assert(actual[i].Normal == expected[i].Normal);
            assert(actual[i].PointCount == expected[i].PointCount);
            assert(actual[i].IsTrigger == expected[i].IsTrigger);
            for (std::size_t j = 0u; j < expected[i].PointCount; ++j)
            {
                assert(actual[i].Points[j].Position == expected[i].Points[j].Position);
                assert(actual[i].Points[j].Penetration == expected[i].Points[j].Penetration);
                assert(actual[i].Points[j].Feature == expected[i].Points[j].Feature);
            }
        }
    };

    checkContacts(0u); // Planeなしでも前Stepの候補を持ち越さないことを確認します。
    Entity planeA = scene.CreateEntity("PlaneA");
    planeA.AddComponent<ColliderComponent>().Type = ColliderType::Plane;
    checkContacts(3u);
    Entity planeB = scene.CreateEntity("PlaneB");
    planeB.AddComponent<ColliderComponent>().Type = ColliderType::Plane;
    checkContacts(6u);
    planeB.GetComponent<TransformComponent>().Position.y = -0.15f;
    checkContacts(6u);
    scene.DestroyEntity(planeA);
    scene.FlushDestroyedEntities();
    checkContacts(3u);
    planeB.GetComponent<ColliderComponent>().Type = ColliderType::Sphere;
    planeB.GetComponent<TransformComponent>().Position = { 100.0f, 100.0f, 100.0f };
    checkContacts(0u); // Component削除だけでなくCollider Type変更にも追従します。
}

struct DestructionWallTests
{
    static void RunEffectTests()
    {
        DestructionWallScene scene;
        scene.CreateWall({}, {}, {});
        scene.m_Radius = 0.0f;
        const auto shoot = [&](int index)
        {
            const auto& block = scene.m_Wall[index];
            scene.QueueHit({ block.m_Entity, block.m_InitialCenter + math::Vec3{ 0.0f, 0.0f, 0.125f },
                { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f } });
        };
        scene.OnBeforePhysicsStep();
        assert(scene.m_DustCount == 0 && scene.m_ChipCount == 0);
        shoot(24);
        shoot(24);
        scene.OnBeforePhysicsStep();
        assert(scene.m_DustCount == 12 && scene.m_ChipCount == 6);
        const auto firstDust = scene.m_Dust[0];
        const auto firstChip = scene.m_Chips[0];
        assert(firstDust.m_Velocity.z > 0.0f);
        assert(firstChip.m_Velocity.z < 0.0f);
        scene.OnUpdateGame(0.4f);
        assert(scene.m_DustCount == 0 && scene.m_ChipCount == 6);
        assert(scene.m_Chips[0].m_Velocity.y < firstChip.m_Velocity.y);
        scene.OnUpdateGame(0.2f);
        assert(scene.m_ChipCount == 0);
        scene.ResetWall();
        for (int index = 20; index < 30; ++index)
        {
            shoot(index);
        }
        scene.OnBeforePhysicsStep();
        assert(scene.m_DustCount == scene.s_DustLimit && scene.m_ChipCount == scene.s_ChipLimit);
        scene.OnUpdateGame(0.6f);
        assert(scene.m_DustCount == 0 && scene.m_ChipCount == 0);
        // 2段目より上は崩落済みなので、支持が残っている下の段を撃ちます。
        shoot(35);
        scene.OnBeforePhysicsStep();
        assert(scene.m_DustCount == 0 && scene.m_ChipCount == 0);
        shoot(10);
        scene.OnBeforePhysicsStep();
        assert(scene.m_DustCount == 12 && scene.m_ChipCount == 6);
        scene.ResetWall();
        assert(scene.m_DustCount == 0 && scene.m_ChipCount == 0);

        // 同じ射撃を演出の有無だけ変えて実行し、全ブロックの位置・姿勢・速度を比較します。
        DestructionWallScene silent;
        silent.CreateWall({}, {}, {});
        scene.m_UseFragments = scene.BuildFragmentShapes();
        silent.m_UseFragments = silent.BuildFragmentShapes();
        assert(scene.m_UseFragments && silent.m_UseFragments);
        silent.m_EffectsEnabled = false;
        silent.m_Radius = scene.m_Radius;
        const auto rayHit = [](DestructionWallScene& wall)
        {
            PhysicsRayCastHit hit{};
            wall.GetPhysicsWorld().RayCast(wall, { -0.25f, 1.25f, 7.0f },
                { 0.0f, 0.0f, -1.0f }, 100.0f, PhysicsRayCastFilter::All(), hit);
            return hit;
        };
        shoot(24);
        silent.QueueHit({ silent.m_Wall[24].m_Entity, scene.m_Hit->m_Point,
            scene.m_Hit->m_Direction, scene.m_Hit->m_Normal });
        for (int step = 0; step < 40; ++step)
        {
            scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
            silent.OnUpdate(silent.GetFixedPhysicsDeltaTime());
            if (step == 0)
            {
                assert((scene.m_Dust[0].m_Velocity - firstDust.m_Velocity).Length() == 0.0f);
                assert((scene.m_Chips[0].m_Velocity - firstChip.m_Velocity).Length() == 0.0f);
            }
            const auto hitA = rayHit(scene);
            const auto hitB = rayHit(silent);
            assert(static_cast<bool>(hitA.HitEntity) == static_cast<bool>(hitB.HitEntity));
            if (hitA.HitEntity)
            {
                assert(hitA.HitEntity.GetIndex() == hitB.HitEntity.GetIndex());
            }
            assert((hitA.Point - hitB.Point).Length() == 0.0f);
            assert(scene.m_DirectCount == silent.m_DirectCount);
            assert(scene.m_CollapseCount == silent.m_CollapseCount);
            assert(silent.m_DustCount == 0 && silent.m_ChipCount == 0);
            const auto compare = [](const Entity& a, const Entity& b)
            {
                const auto& bodyA = a.GetComponent<RigidBodyComponent>();
                const auto& bodyB = b.GetComponent<RigidBodyComponent>();
                const auto& transformA = a.GetComponent<TransformComponent>();
                const auto& transformB = b.GetComponent<TransformComponent>();
                assert(bodyA.Type == bodyB.Type);
                assert((bodyA.LinearVelocity - bodyB.LinearVelocity).Length() == 0.0f);
                assert((bodyA.AngularVelocity - bodyB.AngularVelocity).Length() == 0.0f);
                assert((transformA.Position - transformB.Position).Length() == 0.0f);
                assert((transformA.Rotation - transformB.Rotation).Length() == 0.0f);
            };
            for (size_t index = 0; index < scene.m_Wall.size(); ++index)
            {
                const auto& a = scene.m_Wall[index];
                const auto& b = silent.m_Wall[index];
                assert(a.m_IsReleased == b.m_IsReleased);
                compare(a.m_Entity, b.m_Entity);
                if (a.m_IsReleased)
                {
                    for (int child = 0; child < scene.s_FragmentCount; ++child)
                    {
                        compare(a.m_Fragments[child], b.m_Fragments[child]);
                    }
                }
            }
        }
        assert(scene.m_DustCount == 0 && scene.m_ChipCount == 0);
        scene.OnDestroy();
        silent.OnDestroy();
    }

    static void RunFragmentTests()
    {
        DestructionWallScene scene;
        scene.CreateWall({}, {}, {});
        scene.m_UseFragments = scene.BuildFragmentShapes();
        assert(scene.m_UseFragments);
        const auto original = scene.m_Shapes;
        const bool rebuilt = scene.BuildFragmentShapes();
        assert(rebuilt);
        float mass = 0.0f;
        for (int index = 0; index < scene.s_FragmentCount; ++index)
        {
            const auto& shape = scene.m_Shapes[index];
            mass += shape.m_MassFraction;
            const auto& vertices = shape.m_Geometry->GetVertices();
            const auto& indices = shape.m_Geometry->GetIndices();
            assert(indices == original[index].m_Geometry->GetIndices());
            assert(vertices.size() == original[index].m_Geometry->GetVertices().size());
            for (size_t vertex = 0; vertex < vertices.size(); ++vertex)
            {
                assert((vertices[vertex].Position - original[index].m_Geometry->GetVertices()[vertex].Position).Length() == 0.0f);
            }
            for (size_t i = 0; i < indices.size(); i += 3)
            {
                const auto& a = vertices[indices[i]];
                const auto& b = vertices[indices[i + 1]];
                const auto& c = vertices[indices[i + 2]];
                const auto cross = math::Vec3::Cross(b.Position - a.Position, c.Position - a.Position);
                assert(math::Vec3::Dot(cross, a.Normal) > 0.0f);
                assert(math::Vec3::Dot(a.Normal, a.Position) > 0.0f);
            }
        }
        assert(std::abs(mass - 1.0f) < 1.0e-6f);

        auto& block = scene.m_Wall[24];
        scene.GetPhysicsWorld().SetGravity({});
        scene.m_Radius = 0.0f;
        scene.m_Impulse = 0.0f;
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            scene.QueueHit({ block.m_Entity, block.m_InitialCenter + math::Vec3{ 0.0f, 0.0f, 0.125f },
                { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f } });
            for (int step = 0; step < 10; ++step)
            {
                scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
            }
            assert(block.m_IsReleased);
            assert(block.m_Entity.HasComponent<ColliderComponent>() == false);
            float totalMass = 0.0f;
            for (const auto& fragment : block.m_Fragments)
            {
                const auto& body = fragment.GetComponent<RigidBodyComponent>();
                totalMass += body.Mass;
                assert(body.LinearVelocity.Length() < 1.0e-5f);
                assert(body.AngularVelocity.Length() < 1.0e-5f);
            }
            assert(std::abs(totalMass - 1.0f) < 1.0e-6f);
            const auto children = block.m_Fragments;
            scene.ResetWall();
            assert(block.m_Entity.HasComponent<ColliderComponent>());
            for (const auto& child : children)
            {
                assert(scene.IsEntityAlive(child) == false);
            }
        }
        // 最下段だけを直接解放し、崩落で生じた破片も含めて全240片を検証します。
        scene.GetPhysicsWorld().SetGravity({ 0.0f, -10.0f, 0.0f });
        scene.m_Impulse = 3.0f;
        for (int column = 0; column < scene.s_Columns; ++column)
        {
            const auto& bottom = scene.m_Wall[column];
            scene.QueueHit({ bottom.m_Entity, bottom.m_InitialCenter + math::Vec3{ 0.0f, 0.0f, 0.125f },
                { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f } });
        }
        scene.OnBeforePhysicsStep();
        assert(scene.m_DirectCount == 10);
        assert(scene.m_CollapseCount == 50);
        int count = 0;
        for (const auto& parent : scene.m_Wall)
        {
            assert(parent.m_IsReleased);
            for (const auto& child : parent.m_Fragments)
            {
                assert(scene.IsEntityAlive(child));
                const auto& childBody = child.GetComponent<RigidBodyComponent>();
                assert(childBody.Type == BodyType::Dynamic);
                if (parent.m_InitialCenter.y > 0.25f)
                {
                    assert(childBody.LinearVelocity.Length() == 0.0f);
                    assert(childBody.AngularVelocity.Length() == 0.0f);
                }
                ++count;
            }
        }
        assert(count == 240);
        scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        assert(block.m_Fragments[0].GetComponent<RigidBodyComponent>().LinearVelocity.y < 0.0f);
        scene.ResetWall();
        for (const auto& parent : scene.m_Wall)
        {
            assert(parent.m_IsReleased == false);
            assert(parent.m_Entity.HasComponent<ColliderComponent>());
            for (const auto& child : parent.m_Fragments)
            {
                assert(scene.IsEntityAlive(child) == false);
            }
        }
        scene.OnDestroy();
    }

    static void RunCollapseTests()
    {
        DestructionWallScene scene;
        scene.CreateWall({}, {}, {});
        scene.m_Radius = 0.0f;
        const auto body = [&](int index) -> const RigidBodyComponent&
        {
            return scene.m_Wall[index].m_Entity.GetComponent<RigidBodyComponent>();
        };
        const auto fire = [&](int index)
        {
            const auto& block = scene.m_Wall[index];
            scene.QueueHit({ block.m_Entity, block.m_InitialCenter + math::Vec3{ 0.0f, 0.0f, 0.125f },
                { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f } });
        };
        const auto check = [&](int direct, int collapsed, int supported)
        {
            int staticCount = 0;
            for (const auto& block : scene.m_Wall)
            {
                if (block.m_Entity.GetComponent<RigidBodyComponent>().Type == BodyType::Static)
                {
                    ++staticCount;
                }
            }
            assert(scene.m_DirectCount == direct);
            assert(scene.m_CollapseCount == collapsed);
            assert(staticCount == supported);
            assert(direct + collapsed + supported == 60);
        };

        int edges = 0;
        for (const auto& block : scene.m_Wall)
        {
            edges += block.m_NeighborCount;
        }
        assert(edges == 2 * 104);
        scene.ReleaseUnsupportedBlocks();
        check(0, 0, 60);
        fire(24);
        scene.OnBeforePhysicsStep();
        check(1, 0, 59);

        scene.ResetWall();
        for (int index = 10; index < 19; ++index)
        {
            fire(index);
        }
        scene.OnBeforePhysicsStep();
        check(9, 0, 51);
        assert(body(20).Type == BodyType::Static);
        fire(19);
        scene.OnBeforePhysicsStep();
        check(10, 40, 10);
        for (int index = 20; index < 60; ++index)
        {
            assert(body(index).Type == BodyType::Dynamic);
            assert(body(index).LinearVelocity.Length() == 0.0f);
            assert(body(index).AngularVelocity.Length() == 0.0f);
        }
        fire(20);
        scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        check(10, 40, 10);
        assert(body(24).LinearVelocity.y < 0.0f);

        scene.ResetWall();
        for (int index = 0; index < 10; ++index)
        {
            fire(index);
        }
        scene.OnBeforePhysicsStep();
        check(10, 50, 0);

        // 左端のブロック10は斜め下の1や前の行の右端9から支持されません。
        scene.ResetWall();
        fire(0);
        fire(11);
        fire(20);
        scene.OnBeforePhysicsStep();
        check(3, 1, 56);
        assert(body(10).Type == BodyType::Dynamic);
        assert(body(9).Type == BodyType::Static);

        // 支持を失う同じステップの後続弾は、崩落判定より先に直接衝撃を与えます。
        scene.ResetWall();
        for (int index = 10; index < 20; ++index)
        {
            fire(index);
        }
        fire(24);
        fire(24);
        scene.OnBeforePhysicsStep();
        check(11, 39, 10);
        assert(body(24).LinearVelocity.z < 0.0f);
        assert(body(25).LinearVelocity.Length() == 0.0f);
        scene.ResetWall();
        scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        check(0, 0, 60);
        scene.OnDestroy();
    }

    static void Run()
    {
        RunEffectTests();
        RunFragmentTests();
        RunCollapseTests();
        DestructionWallScene scene;
        scene.CreateWall({}, {}, {});
        const auto& target = scene.m_Wall[24];
        const auto& neighbor = scene.m_Wall[25];
        const auto& distant = scene.m_Wall[26];
        const auto shot = DestructionWallScene::WallHit{
            target.m_Entity, target.m_InitialCenter, { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f }
        };
        const auto& body = target.m_Entity.GetComponent<RigidBodyComponent>();
        scene.m_Radius = 0.5f;
        scene.QueueHit(shot);
        scene.OnUpdate(0.0f);
        assert(body.Type == BodyType::Static);
        scene.QueueHit(shot);
        scene.OnBeforePhysicsStep();
        assert(body.Type == BodyType::Dynamic);
        assert(body.InverseMass == 1.0f);
        assert(body.LinearVelocity.z == -scene.m_Impulse);
        assert(body.AngularVelocity.Length() == 0.0f);
        assert(neighbor.m_Entity.GetComponent<RigidBodyComponent>().Type == BodyType::Dynamic);
        assert(distant.m_Entity.GetComponent<RigidBodyComponent>().Type == BodyType::Static);
        const auto previousVelocity = body.LinearVelocity;
        scene.QueueHit(shot);
        scene.OnBeforePhysicsStep();
        assert((body.LinearVelocity - previousVelocity).Length() == 0.0f);

        scene.ResetWall();
        scene.m_Radius = 0.0f;
        auto offsetShot = shot;
        offsetShot.m_Point += math::Vec3{ 0.15f, 0.0f, 0.125f };
        scene.QueueHit(offsetShot);
        scene.OnBeforePhysicsStep();
        assert(body.Type == BodyType::Dynamic);
        assert(std::isfinite(body.LinearVelocity.Length()));
        assert(std::isfinite(body.AngularVelocity.Length()));
        assert(body.AngularVelocity.Length() > 0.0f);
        assert(neighbor.m_Entity.GetComponent<RigidBodyComponent>().Type == BodyType::Static);

        scene.ResetWall();
        // 同じ位置に別の壁のブロックがあっても、所属が異なる発射は拒否します。
        Entity other = CreateBox(scene, target.m_InitialCenter, BodyType::Static);
        auto otherShot = shot;
        otherShot.m_Block = other;
        scene.QueueHit(otherShot);
        scene.OnBeforePhysicsStep();
        assert(body.Type == BodyType::Static);
        scene.DestroyEntity(other);

        scene.m_Radius = 0.8f;
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            scene.QueueHit(offsetShot);
            scene.QueueHit(offsetShot);
            scene.QueueHit({ distant.m_Entity, distant.m_InitialCenter, shot.m_Direction, shot.m_Normal });
            scene.OnUpdate(2.0f * scene.GetFixedPhysicsDeltaTime());
            assert(scene.m_PendingHits.empty());
            assert(body.Type == BodyType::Dynamic);
            assert(distant.m_Entity.GetComponent<RigidBodyComponent>().Type == BodyType::Dynamic);
            // 密着した壁から実際に抜け出し、周囲と床に接触したことを確認します。
            bool hasFloorContact = false;
            bool hasWallContact = false;
            for (int step = 0; step < 120; ++step)
            {
                scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
                for (const auto& contact : scene.GetPhysicsWorld().GetContactManifolds())
                {
                    const auto typeA = contact.A.GetComponent<RigidBodyComponent>().Type;
                    const auto typeB = contact.B.GetComponent<RigidBodyComponent>().Type;
                    if (typeA == typeB)
                    {
                        continue;
                    }
                    const Entity stationary = typeA == BodyType::Static ? contact.A : contact.B;
                    if (stationary == scene.m_Floor)
                    {
                        hasFloorContact = true;
                    }
                    else
                    {
                        hasWallContact = true;
                    }
                }
            }
            assert(hasFloorContact);
            assert(hasWallContact);
            const auto& position = target.m_Entity.GetComponent<TransformComponent>().Position;
            assert(std::abs(position.z - target.m_InitialCenter.z) > 0.25f);
            scene.QueueHit(shot);
            scene.ResetWall();
            scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
            assert(scene.m_Hit.has_value() == false);
            assert(scene.m_PendingHits.empty());
            for (const auto& block : scene.m_Wall)
            {
                const auto& restored = block.m_Entity.GetComponent<RigidBodyComponent>();
                const auto& transform = block.m_Entity.GetComponent<TransformComponent>();
                assert(restored.Type == BodyType::Static);
                assert(restored.LinearVelocity.Length() == 0.0f);
                assert(restored.AngularVelocity.Length() == 0.0f);
                assert((transform.Position - block.m_InitialCenter).Length() == 0.0f);
                assert(transform.Rotation.Length() == 0.0f);
            }
        }
        scene.OnDestroy();
    }
};

void RunPhysicsCollisionSelfTests()
{
    DestructionWallTests::Run();
    {
        Scene scene;
        PhysicsWorld world;
        world.SetGravity({});
        const auto source = DenseSDFSource::CreateSphere({}, 1.0f);
        const auto field = StaticSDFBoundary::FromAnalytic(CreateRef<DenseSDFSource>(*source), 0.01f);
        Entity boundary = scene.CreateEntity("Static SDF");
        boundary.AddComponent<StaticSDFColliderComponent>().Boundary = field;
        Entity sphere = scene.CreateEntity("Dynamic sphere");
        sphere.GetComponent<TransformComponent>().Position = {1.12f, 0, 0};
        auto& collider = sphere.AddComponent<ColliderComponent>();
        collider.Type = ColliderType::Sphere;
        collider.Radius = 0.20f;
        auto& body = sphere.AddComponent<RigidBodyComponent>();
        body.SetBodyType(BodyType::Dynamic);
        body.LinearVelocity = {-1, 0, 0};
        world.Step(scene, 1.0f / 60.0f);
        const auto& contacts = world.GetContactManifolds();
        assert(contacts.size() == 1 && contacts[0].A == sphere && contacts[0].B == boundary);
        assert(contacts[0].Normal.x < -0.999f && body.LinearVelocity.x >= -1.0e-4f);
        SDFSphereContact undefined{};
        assert(GenerateSDFSphereContact(*field, {}, collider.Radius, undefined) == false);
    }
    RunPlaneCollectionSelfTests();
    // Collisionまわりの回帰テストを一括実行します。
    RunDynamicAABBTreeSelfTests();
    RunOBBFoundationSelfTests();
    RunOBBRayCastSelfTests();
    RunStaticMeshRayCastSelfTests();
    RunSphereBoxSelfTests();
    RunBoxPlaneSelfTests();
    RunBoxBoxSelfTests();
    RunContactFeatureIDSelfTests();
    RunAngularDynamicsSelfTests();
    RunPointImpulseSelfTests();
    RunAngularPositionSolverSelfTests();
    RunContactAnchorPositionSelfTests();
    RunWarmStartFrictionBasisSelfTests();
    RunContactPersistenceWarmStartSelfTests();
    RunBoxStackStressTest();
    RunRestitutionAndRestSelfTests();
}

} // namespace Raven::ph::tests
