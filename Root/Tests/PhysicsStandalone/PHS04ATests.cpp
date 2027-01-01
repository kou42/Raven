// 衝突形状のCPU公開ヘッダーだけをincludeする。Scene / MeshGeometryを使う従来の入口は使わない。
#include "Raven/Physics/Collision/Geometry/ShapeContact.h"
#include "Raven/Physics/Collision/Geometry/TriangleMeshQuery.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <span>
#include <vector>

namespace Physics = Raven::ph;
using MathVec3 = Raven::math::Vec3;

namespace
{
constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
constexpr float Infinity = std::numeric_limits<float>::infinity();
constexpr float HalfPi = 1.57079632679f;

// NDEBUG でもチェックを無効にしない。
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

bool Near(float actual, float expected, float tolerance = 1.0e-5f)
{
    return std::abs(actual - expected) <= tolerance;
}

bool Near(const MathVec3& actual, const MathVec3& expected, float tolerance = 1.0e-5f)
{
    return Near(actual.x, expected.x, tolerance)
        && Near(actual.y, expected.y, tolerance)
        && Near(actual.z, expected.z, tolerance);
}

Physics::OBB MakeBox(const MathVec3& center, const MathVec3& halfExtents, const MathVec3& rotation = {})
{
    Physics::OBB box{};
    Check(Physics::TryBuildOBB({ center, rotation }, {}, halfExtents, box), "box");
    return box;
}

Physics::Capsule MakeCapsule(const MathVec3& center, float radius, float halfLength, const MathVec3& rotation = {})
{
    Physics::Capsule capsule{};
    Check(Physics::TryBuildCapsule({ center, rotation }, {}, radius, halfLength, capsule), "capsule");
    return capsule;
}

Physics::PlaneGeometry MakePlane(const MathVec3& point, const MathVec3& normal)
{
    Physics::PlaneGeometry plane{};
    Check(Physics::TryBuildPlane(point, {}, normal, 0.0f, plane), "plane");
    return plane;
}

void TestShapes()
{
    // Scaleは反映せず、寸法は絶対値、Offsetは回転後の軸に沿う。
    Physics::OBB box{};
    Check(Physics::TryBuildOBB({ { 1.0f, 2.0f, 3.0f }, {}, { 9.0f, 9.0f, 9.0f } }, { 1.0f, 0.0f, 0.0f }, { -1.0f, 2.0f, 3.0f }, box),
        "negative extents are magnitudes");
    Check(Near(box.Center, { 2.0f, 2.0f, 3.0f }) && Near(box.HalfExtents, { 1.0f, 2.0f, 3.0f }), "scale is not applied");
    Check(Physics::IsValidShape(box), "valid box");
    Check(Physics::TryBuildOBB({}, {}, { 1.0f, 0.0f, 1.0f }, box) == false, "zero extent");
    Check(Near(box.Center, { 2.0f, 2.0f, 3.0f }), "a rejected box leaves the output unchanged");

    const Physics::AABB bounds = Physics::ComputeBounds(MakeBox({}, { 2.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, HalfPi }));
    Check(Near(bounds.Max, { 1.0f, 2.0f, 1.0f }) && Near(bounds.Min, { -1.0f, -2.0f, -1.0f }), "rotated box bounds");

    const Physics::Capsule capsule = MakeCapsule({ 0.0f, 5.0f, 0.0f }, -0.5f, 2.0f);
    Check(Near(capsule.SegmentA, { 0.0f, 3.0f, 0.0f }) && Near(capsule.SegmentB, { 0.0f, 7.0f, 0.0f }), "capsule segment");
    Check(Near(Physics::ComputeBounds(capsule).Max, { 0.5f, 7.5f, 0.5f }), "capsule bounds");
    Physics::Capsule rejected{};
    Check(Physics::TryBuildCapsule({}, {}, 0.0f, 1.0f, rejected) == false, "zero radius capsule");

    Physics::PlaneGeometry plane{};
    Check(Physics::TryBuildPlane({ 0.0f, 1.0f, 0.0f }, { 0.0f, 2.0f, 0.0f }, { 0.0f, 4.0f, 0.0f }, 3.0f, plane), "plane");
    Check(Near(plane.Normal, { 0.0f, 1.0f, 0.0f }) && Near(plane.Point, { 0.0f, 6.0f, 0.0f }), "plane offset");
    Check(Physics::TryBuildPlane({}, {}, {}, 0.0f, plane) == false, "zero normal");

    Check(Physics::IsValidShape(Physics::SphereGeometry{ {}, 1.0f }), "valid sphere");
    Check(Physics::IsValidShape(Physics::SphereGeometry{ {}, 0.0f }) == false, "zero sphere");
    Check(Physics::IsValidShape(Physics::SphereGeometry{ { NaN, 0.0f, 0.0f }, 1.0f }) == false, "NaN sphere");
    Check(Physics::IsValidShape(Physics::PlaneGeometry{ { 0.0f, 2.0f, 0.0f }, {} }) == false, "non-unit normal");
    Check(Physics::IsValidShape(Physics::Capsule{ {}, { 0.0f, Infinity, 0.0f }, 1.0f }) == false, "infinite capsule");
    Check(Physics::IsValidShape(Physics::Capsule{ {}, {}, 1.0f }), "point capsule");
    Physics::OBB skewed = MakeBox({}, { 1.0f, 1.0f, 1.0f });
    skewed.Axis[1] = skewed.Axis[0];
    Check(Physics::IsValidShape(skewed) == false, "skewed box");
}

void TestSphereContacts()
{
    Physics::ContactGeometry contact{};
    const Physics::SphereGeometry a{ {}, 1.0f };
    const Physics::SphereGeometry b{ { 1.5f, 0.0f, 0.0f }, 1.0f };
    Check(Physics::GenerateSphereSphereContact(a, b, contact), "sphere overlap");
    Check(Near(contact.Normal, { 1.0f, 0.0f, 0.0f }) && contact.PointCount == 1, "normal from A to B");
    Check(Near(contact.Points[0].Penetration, 0.5f) && Near(contact.Points[0].Position, { 0.75f, 0.0f, 0.0f }), "sphere point");
    Check(Physics::GenerateSphereSphereContact(b, a, contact) && Near(contact.Normal, { -1.0f, 0.0f, 0.0f }), "swapped order");
    Check(Near(contact.Points[0].Position, { 0.75f, 0.0f, 0.0f }), "swapped order keeps the position");

    Check(Physics::GenerateSphereSphereContact(a, { { 2.0f, 0.0f, 0.0f }, 1.0f }, contact), "tangent spheres touch");
    Check(contact.Points[0].Penetration == 0.0f, "tangent penetration");
    contact.PointCount = 3;
    Check(Physics::GenerateSphereSphereContact(a, { { 2.1f, 0.0f, 0.0f }, 1.0f }, contact) == false, "separated spheres");
    Check(contact.PointCount == 3, "no contact leaves the output unchanged");
    Check(Physics::GenerateSphereSphereContact(a, a, contact) && Near(contact.Normal, { 1.0f, 0.0f, 0.0f }), "coincident centers");
    Check(contact.Points[0].Penetration == 2.0f, "coincident penetration");
    Check(Physics::GenerateSphereSphereContact(a, { {}, 0.0f }, contact) == false, "zero radius");

    const auto plane = MakePlane({}, { 0.0f, 1.0f, 0.0f });
    Check(Physics::GenerateSpherePlaneContact({ { 3.0f, 0.5f, 0.0f }, 1.0f }, plane, contact), "sphere on plane");
    Check(Near(contact.Normal, { 0.0f, -1.0f, 0.0f }) && Near(contact.Points[0].Penetration, 0.5f), "sphere plane");
    Check(Near(contact.Points[0].Position, { 3.0f, 0.0f, 0.0f }), "sphere plane position");
    Check(Physics::GenerateSpherePlaneContact({ { 0.0f, -5.0f, 0.0f }, 1.0f }, plane, contact), "behind the plane is a contact");
    Check(Physics::GenerateSpherePlaneContact({ { 0.0f, 1.5f, 0.0f }, 1.0f }, plane, contact) == false, "above the plane");

    const auto box = MakeBox({}, { 1.0f, 1.0f, 1.0f });
    Check(Physics::GenerateSphereBoxContact({ { 0.0f, 1.5f, 0.0f }, 1.0f }, box, contact), "sphere box face");
    Check(Near(contact.Normal, { 0.0f, -1.0f, 0.0f }) && Near(contact.Points[0].Penetration, 0.5f), "sphere box normal");
    // 中心がBox内部なら、最も近い面から押し出す。
    Check(Physics::GenerateSphereBoxContact({ { 0.0f, 0.0f, -0.75f }, 0.5f }, box, contact), "sphere inside box");
    Check(Near(contact.Normal, { 0.0f, 0.0f, 1.0f }) && Near(contact.Points[0].Penetration, 0.75f), "sphere inside box exit");
    Check(Physics::GenerateSphereBoxContact({ { 2.0f, 2.0f, 0.0f }, 1.0f }, box, contact) == false, "sphere misses the box edge");
}

void TestBoxContacts()
{
    Physics::ContactGeometry contact{};
    const auto lower = MakeBox({}, { 1.0f, 1.0f, 1.0f });
    Check(Physics::GenerateBoxBoxContact(lower, MakeBox({ 0.0f, 1.9f, 0.0f }, { 0.5f, 1.0f, 0.5f }), contact), "stacked boxes");
    Check(Near(contact.Normal, { 0.0f, 1.0f, 0.0f }) && contact.PointCount == 4, "face contact has four points");
    for (std::size_t index = 0; index < contact.PointCount; ++index)
    {
        Check(Near(contact.Points[index].Penetration, 0.1f) && contact.Points[index].Feature.IsValid(), "face contact point");
    }

    // 2辺が直交して交わる配置では、Edge同士の1点になる。
    const auto upper = MakeBox({ 0.0f, 2.7f, 0.0f }, { 1.0f, 1.0f, 1.0f }, { HalfPi * 0.5f, 0.0f, 0.0f });
    const auto rotated = MakeBox({}, { 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, HalfPi * 0.5f });
    Check(Physics::GenerateBoxBoxContact(rotated, upper, contact), "edge contact");
    Check(contact.PointCount == 1 && contact.Points[0].Feature.TypeA == Physics::ContactFeatureType::Edge, "edge feature");
    Check(Near(contact.Normal, { 0.0f, 1.0f, 0.0f }, 1.0e-4f), "edge normal");

    Check(Physics::GenerateBoxBoxContact(lower, MakeBox({ 2.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }), contact), "touching boxes");
    Check(contact.Points[0].Penetration == 0.0f, "touching penetration");
    Check(Physics::GenerateBoxBoxContact(lower, MakeBox({ 2.1f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }), contact) == false, "separated boxes");

    const auto plane = MakePlane({}, { 0.0f, 1.0f, 0.0f });
    Check(Physics::GenerateBoxPlaneContact(MakeBox({ 0.0f, 0.9f, 0.0f }, { 1.0f, 1.0f, 1.0f }), plane, contact), "box on plane");
    Check(contact.PointCount == 4 && Near(contact.Normal, { 0.0f, -1.0f, 0.0f }), "box plane points");
    Check(Near(contact.Points[0].Penetration, 0.1f) && Near(contact.Points[0].Position.y, 0.0f), "box plane projection");
    Check(Physics::GenerateBoxPlaneContact(MakeBox({ 0.0f, 2.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }), plane, contact) == false, "box above plane");
    Check(contact.PointCount == 0, "no box plane contact writes an empty result");
}

void TestCapsuleContacts()
{
    Physics::ContactGeometry contact{};
    const auto capsule = MakeCapsule({}, 0.5f, 1.0f);
    Check(Physics::GenerateSphereCapsuleContact({ { 0.9f, 0.5f, 0.0f }, 0.5f }, capsule, contact), "sphere capsule");
    Check(Near(contact.Normal, { -1.0f, 0.0f, 0.0f }) && Near(contact.Points[0].Penetration, 0.1f), "sphere capsule side");
    Check(Physics::GenerateSphereCapsuleContact({ { 0.0f, 1.9f, 0.0f }, 0.5f }, capsule, contact), "sphere capsule cap");
    Check(Near(contact.Normal, { 0.0f, -1.0f, 0.0f }), "sphere capsule cap normal");

    const auto crossed = MakeCapsule({ 0.0f, 0.0f, 0.9f }, 0.5f, 1.0f, { 0.0f, 0.0f, HalfPi });
    Check(Physics::GenerateCapsuleCapsuleContact(capsule, crossed, contact), "crossed capsules");
    Check(Near(contact.Normal, { 0.0f, 0.0f, 1.0f }) && Near(contact.Points[0].Penetration, 0.1f), "crossed capsule normal");
    Check(Physics::GenerateCapsuleCapsuleContact(crossed, capsule, contact), "swapped capsules");
    Check(Near(contact.Normal, { 0.0f, 0.0f, -1.0f }), "swapped capsule normal");
    Check(Physics::GenerateCapsuleCapsuleContact(capsule, capsule, contact), "coincident capsules");
    Check(std::isfinite(contact.Normal.x) && Near(contact.Normal.Length(), 1.0f), "coincident capsule normal");

    Check(Physics::GenerateCapsulePlaneContact(
        MakeCapsule({ 0.0f, 1.4f, 0.0f }, 0.5f, 1.0f), MakePlane({}, { 0.0f, 1.0f, 0.0f }), contact), "capsule plane");
    Check(Near(contact.Normal, { 0.0f, -1.0f, 0.0f }) && Near(contact.Points[0].Penetration, 0.1f), "capsule plane depth");

    const auto box = MakeBox({}, { 1.0f, 1.0f, 1.0f });
    Check(Physics::GenerateCapsuleBoxContact(MakeCapsule({ 1.4f, 0.0f, 0.0f }, 0.5f, 1.0f), box, contact), "capsule box");
    Check(Near(contact.Normal, { -1.0f, 0.0f, 0.0f }) && Near(contact.Points[0].Penetration, 0.1f, 1.0e-4f), "capsule box face");
    Check(Physics::GenerateCapsuleBoxContact(MakeCapsule({ 0.8f, 0.0f, 0.0f }, 0.5f, 0.2f), box, contact), "capsule in box");
    Check(Near(contact.Points[0].Penetration, 0.7f, 1.0e-4f), "capsule in box exit depth");
    Check(Physics::GenerateCapsuleBoxContact(MakeCapsule({ 1.6f, 0.0f, 0.0f }, 0.5f, 1.0f), box, contact) == false, "capsule misses box");
}

void TestRays()
{
    float fraction = 0.0f;
    MathVec3 normal{};
    const MathVec3 origin{ -5.0f, 0.0f, 0.0f };
    const MathVec3 direction{ 2.0f, 0.0f, 0.0f };
    Check(Physics::RayCastSphere(origin, direction, 10.0f, { {}, 1.0f }, fraction, normal), "ray sphere");
    Check(Near(fraction, 2.0f) && Near(normal, { -1.0f, 0.0f, 0.0f }), "the fraction scales with the direction");
    Check(Physics::RayCastSphere(origin, direction, 1.9f, { {}, 1.0f }, fraction, normal) == false, "ray limit");
    Check(Physics::RayCastSphere({}, direction, 1.0f, { {}, 1.0f }, fraction, normal) && fraction == 0.0f, "ray inside sphere");
    Check(Physics::RayCastSphere(origin, {}, 1.0f, { {}, 1.0f }, fraction, normal) == false, "zero direction");

    const auto plane = MakePlane({}, { 1.0f, 0.0f, 0.0f });
    Check(Physics::RayCastPlane(origin, direction, 10.0f, plane, fraction, normal), "ray plane");
    Check(Near(fraction, 2.5f) && Near(normal, { -1.0f, 0.0f, 0.0f }), "the plane normal faces the ray");
    Check(Physics::RayCastPlane(origin, { 0.0f, 1.0f, 0.0f }, 10.0f, plane, fraction, normal) == false, "parallel ray");

    const auto capsule = MakeCapsule({}, 1.0f, 2.0f);
    Check(Physics::RayCastCapsule(origin, direction, 10.0f, capsule, fraction, normal) && Near(fraction, 2.0f), "ray capsule side");
    Check(Physics::RayCastCapsule({ 0.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f, capsule, fraction, normal), "ray capsule cap");
    Check(Near(fraction, 7.0f) && Near(normal, { 0.0f, 1.0f, 0.0f }), "ray capsule cap hit");

    const auto box = MakeBox({}, { 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, HalfPi * 0.5f });
    Check(box.RayCast(origin, direction, 10.0f, fraction, &normal) && Near(fraction, (5.0f - std::sqrt(2.0f)) / 2.0f, 1.0e-4f),
        "ray rotated box");
}

void TestTriangleMeshInput()
{
    const std::vector<MathVec3> positions{
        { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 2.0f, 0.0f, 0.0f }, { NaN, 0.0f, 0.0f }};
    // 正常、範囲外、非有限、面積0の順。末尾の2個は三角形にならない。
    const std::vector<std::uint32_t> indices{ 0, 1, 2, 0, 1, 99, 0, 1, 4, 0, 1, 3, 0, 1 };
    const Physics::TriangleMeshView mesh(positions, indices);
    const auto inspection = Physics::InspectTriangleMesh(mesh);
    Check(inspection.TriangleCount == 4 && inspection.OutOfRangeTriangleCount == 1, "out of range triangle");
    Check(inspection.NonFiniteTriangleCount == 1 && inspection.DegenerateTriangleCount == 1, "bad triangles");
    Check(inspection.TrailingElementCount == 2 && inspection.GetUsableTriangleCount() == 1, "usable triangles");
    Physics::TriangleIndices triangle{};
    Check(mesh.TryGetTriangle(1, triangle) == false && mesh.TryGetTriangle(4, triangle) == false, "rejected triangles");

    Physics::TriangleBVH bvh;
    Check(bvh.Build(mesh) == false && bvh.IsEmpty(), "a non-finite triangle is rejected");
    const std::vector<std::uint32_t> withoutNaN{ 0, 1, 2, 0, 1, 99, 0, 1, 3 };
    Check(bvh.Build({ positions, withoutNaN }) && bvh.GetTriangleCount() == 2, "out of range triangles are skipped");
    const std::vector<std::uint32_t> allBad{ 0, 1, 99 };
    Check(bvh.Build({ positions, allBad }) == false && bvh.IsEmpty(), "no usable triangle clears the BVH");
    Check(bvh.Build({}) == false && Physics::InspectTriangleMesh({}).TriangleCount == 0, "empty mesh");

    // Indexなしでは3頂点ずつを使う。BVHは複製を持つため、元の配列を解放した後もQueryできる。
    {
        const std::vector<MathVec3> temporary(positions.begin(), positions.begin() + 3);
        Check(bvh.Build({ temporary, {} }) && bvh.GetTriangleCount() == 1, "non-indexed mesh");
    }
    std::vector<std::uint32_t> found;
    bvh.QueryAABB({ -1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f }, found);
    Check(found.size() == 1, "the BVH owns its triangles");

    // 位置が構造体の途中にある配列を、複製せずに参照する。
    struct Vertex
    {
        float Weight = 0.0f;
        MathVec3 Position{};
        double Mass = 0.0;
    };
    const std::array<Vertex, 3> vertices{{ { 1.0f, positions[0], 1.0 }, { 2.0f, positions[1], 2.0 }, { 3.0f, positions[2], 3.0 } }};
    const auto interleaved = Physics::TriangleMeshView::FromVertices<Vertex>(vertices, &Vertex::Position, {});
    Check(interleaved.GetVertexCount() == 3 && &interleaved.GetPosition(2) == &vertices[2].Position, "borrowed positions");
}

void TestTriangleMeshQueries()
{
    // 起伏のある格子を作り、BVH候補と全走査を、配置を変えながら比べる。
    constexpr std::uint32_t Size = 17;
    std::vector<MathVec3> positions;
    std::vector<std::uint32_t> indices;
    for (std::uint32_t z = 0; z < Size; ++z)
    {
        for (std::uint32_t x = 0; x < Size; ++x)
        {
            const float px = static_cast<float>(x) - 8.0f;
            const float pz = static_cast<float>(z) - 8.0f;
            positions.push_back({ px, std::sin(px * 0.7f) * std::cos(pz * 0.5f), pz });
            if (x + 1 < Size && z + 1 < Size)
            {
                const std::uint32_t first = z * Size + x;
                indices.insert(indices.end(), { first, first + Size, first + 1, first + 1, first + Size, first + Size + 1 });
            }
        }
    }
    const Physics::TriangleMeshView mesh(positions, indices);
    Physics::TriangleBVH bvh;
    Check(bvh.Build(mesh) && bvh.GetTriangleCount() == 512, "terrain BVH");

    std::mt19937 random(4);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    int rayHits = 0;
    int contacts = 0;
    std::size_t candidateSum = 0;
    std::vector<std::uint32_t> candidates;
    for (int step = 0; step < 400; ++step)
    {
        Physics::TriangleMeshInstance instance{ mesh, {}, { 0.1f, -0.2f, 0.3f } };
        instance.Pose.Position = { unit(random), unit(random), unit(random) };
        instance.Pose.Rotation = { unit(random), unit(random), unit(random) };
        instance.Pose.Scale = { 1.0f + unit(random) * 0.5f, step % 3 == 0 ? -1.0f : 1.0f, 1.0f };

        const MathVec3 origin{ unit(random) * 6.0f, 8.0f, unit(random) * 6.0f };
        const MathVec3 direction = MathVec3{ unit(random) * 4.0f, 0.0f, unit(random) * 4.0f } - origin;
        float bruteFraction = -1.0f;
        float fraction = -1.0f;
        MathVec3 bruteNormal{};
        MathVec3 normal{};
        const bool bruteHit = Physics::RayCastTriangleMesh(origin, direction, 2.0f, instance, bruteFraction, bruteNormal);
        Check(Physics::QueryTriangleBVHByWorldRay(origin, direction, 2.0f, instance.Pose, instance.Offset, bvh, candidates), "ray query");
        candidateSum += candidates.size();
        const bool hit = Physics::RayCastTriangleMesh(origin, direction, 2.0f, instance, bvh, candidates, fraction, normal);
        Check(hit == bruteHit && fraction == bruteFraction, "the BVH ray matches the full scan");
        rayHits += hit ? 1 : 0;

        const auto capsule = MakeCapsule({ unit(random) * 5.0f, unit(random) * 2.0f, unit(random) * 5.0f }, 0.4f, 0.6f,
            { unit(random), 0.0f, unit(random) });
        Physics::ContactGeometry bruteContact{};
        Physics::ContactGeometry contact{};
        Physics::TriangleMeshContactStatistics bruteStatistics{};
        Physics::TriangleMeshContactStatistics statistics{};
        const bool bruteTouch = Physics::GenerateCapsuleTriangleMeshContact(capsule, instance, bruteContact, &bruteStatistics);
        Check(Physics::QueryTriangleBVHByWorldAABB(
            Physics::ComputeBounds(capsule), instance.Pose, instance.Offset, bvh, candidates), "capsule query");
        const bool touch = Physics::GenerateCapsuleTriangleMeshContact(capsule, instance, bvh, candidates, contact, &statistics);
        Check(touch == bruteTouch && contact.Points[0].Penetration == bruteContact.Points[0].Penetration,
            "the BVH contact matches the full scan");
        Check(statistics.OverlapTriangleCount == bruteStatistics.OverlapTriangleCount, "no touching triangle is missed");
        contacts += touch ? 1 : 0;
    }
    Check(rayHits > 50 && contacts > 50, "the samples include hits");
    Check(candidateSum < 400u * 512u / 4u, "the BVH removes most ray candidates");

    // 法線はCapsuleからMeshへ、Rayの法線はRayと逆へ向く。
    const std::array<MathVec3, 3> flat{{ { -5.0f, 0.0f, -5.0f }, { 5.0f, 0.0f, -5.0f }, { 0.0f, 0.0f, 5.0f } }};
    const Physics::TriangleMeshInstance floor{ { flat, {} } };
    Physics::ContactGeometry contact{};
    Check(Physics::GenerateCapsuleTriangleMeshContact(MakeCapsule({ 0.0f, 1.4f, 0.0f }, 0.5f, 1.0f), floor, contact), "capsule floor");
    Check(Near(contact.Normal, { 0.0f, -1.0f, 0.0f }) && Near(contact.Points[0].Penetration, 0.1f), "capsule to mesh normal");
    float fraction = 0.0f;
    MathVec3 normal{};
    Check(Physics::RayCastTriangleMesh({ 0.0f, -1.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, 2.0f, floor, fraction, normal), "back face ray");
    Check(Near(fraction, 1.0f) && Near(normal, { 0.0f, -1.0f, 0.0f }), "back face normal");

    // BVHを使えない条件では、falseを返して候補を空にする。全走査はそのまま使える。
    const Physics::ShapePose flattened{ {}, {}, { 1.0f, 0.0f, 1.0f } };
    Check(Physics::QueryTriangleBVHByWorldRay({ 0.0f, 9.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 9.0f, flattened, {}, bvh, candidates) == false
        && candidates.empty(), "singular scale");
    Check(Physics::RayCastTriangleMesh({ 0.2f, 9.0f, 0.3f }, { 0.0f, -1.0f, 0.0f }, 9.0f, { mesh, flattened }, fraction, normal),
        "the full scan handles a flattened mesh");
    Check(Physics::QueryTriangleBVHByWorldRay({}, {}, 1.0f, {}, {}, bvh, candidates) == false, "zero ray");
    Check(Physics::QueryTriangleBVHByWorldAABB({ { 1.0f, 0.0f, 0.0f }, {} }, {}, {}, bvh, candidates) == false, "inverted bounds");
    Check(Physics::QueryTriangleBVHByWorldAABB({}, {}, {}, Physics::TriangleBVH{}, candidates) == false, "empty BVH");

    // 別のMeshのBVHを渡しても、頂点配列の範囲外を読まない。
    const std::array<std::uint32_t, 3> foreign{{ 0u, 511u, 9999u }};
    Check(Physics::GenerateCapsuleTriangleMeshContact(
        MakeCapsule({ 90.0f, 0.0f, 0.0f }, 0.5f, 1.0f), floor, bvh, foreign, contact) == false, "foreign BVH");
}
} // namespace

int main()
{
    TestShapes();
    TestSphereContacts();
    TestBoxContacts();
    TestCapsuleContacts();
    TestRays();
    TestTriangleMeshInput();
    TestTriangleMeshQueries();
    std::puts("PHS04A collision geometry PASS");
    return EXIT_SUCCESS;
}
