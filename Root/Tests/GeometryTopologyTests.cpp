// Computational Geometry ロードマップ Stage 0（CG01–CG03）のテストです。
// ビルド: Raven/Geometry/Core/*.cpp と Raven/Geometry/Topology/*.cpp を一緒にコンパイルしてリンクします。
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Core/InputNormalization.h"
#include "Raven/Geometry/Core/PolygonList.h"
#include "Raven/Geometry/Topology/HalfEdgeMesh.h"
#include "Raven/Geometry/Topology/QuadEdgeMesh.h"
#include "Raven/Geometry/Topology/SelfIntersectionCandidates.h"
#include "Raven/Geometry/Topology/TopologyConversion.h"
#include "Raven/Geometry/Topology/TopologyValidation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numbers>
#include <random>
#include <type_traits>
#include <vector>
using namespace Raven::geometry;
using Raven::math::DVec2;
using Raven::math::DVec3;
using Raven::math::Vec2;

namespace
{
int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

// 失敗した結果の状態が期待どおりかを調べます。
template<class TValue>
bool FailsWith(const GeometryResult<TValue>& result, GeometryStatus status)
{
    return result.HasValue() == false && result.GetError().m_Status == status;
}

template<class TValue>
bool FailsWith(const GeometryResult<TValue>& result, GeometryStatus status, std::uint64_t element)
{
    return FailsWith(result, status) == true && result.GetError().m_Element == element;
}

// ---------------------------------------------------------------------------------------------------------------------
// テスト用メッシュ（いずれも面は外側から見て反時計回り）
// ---------------------------------------------------------------------------------------------------------------------

struct TestMesh
{
    std::uint32_t m_VertexCount = 0;
    PolygonList m_Polygons;
};

// 正八面体（閉じた球面、V = 6、E = 12、F = 8、χ = 2）です。
TestMesh MakeOctahedron(std::uint32_t offset = 0)
{
    // 0: +x, 1: -x, 2: +y, 3: -y, 4: +z, 5: -z
    const std::array<std::array<std::uint32_t, 3>, 8> triangles{{{0, 2, 4}, {2, 1, 4}, {1, 3, 4}, {3, 0, 4}, {2, 0, 5}, {1, 2, 5}, {3, 1, 5}, {0, 3, 5}}};
    TestMesh mesh;
    mesh.m_VertexCount = 6 + offset;
    for (auto triangle : triangles)
    {
        for (auto& vertex : triangle)
        {
            vertex += offset;
        }
        mesh.m_Polygons.AddFace(triangle);
    }
    return mesh;
}

// 立方体（四角形 6 枚、χ = 2）です。頂点 i の座標は (i & 1, (i >> 1) & 1, (i >> 2) & 1)。
TestMesh MakeCube()
{
    TestMesh mesh;
    mesh.m_VertexCount = 8;
    const std::array<std::array<std::uint32_t, 4>, 6> quads{{{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}};
    for (const auto& quad : quads)
    {
        mesh.m_Polygons.AddFace(quad);
    }
    return mesh;
}

// 中心 0 と周上 1..n の扇形の円板（χ = 1、境界ループ 1）です。
TestMesh MakeDisk(std::uint32_t n)
{
    TestMesh mesh;
    mesh.m_VertexCount = n + 1;
    for (std::uint32_t i = 0; i < n; ++i)
    {
        const std::array<std::uint32_t, 3> triangle{0, 1 + i, 1 + (i + 1) % n};
        mesh.m_Polygons.AddFace(triangle);
    }
    return mesh;
}

// 円環（内周 0..n-1、外周 n..2n-1 を四角形でつなぐ、χ = 0、境界ループ 2）です。
TestMesh MakeAnnulus(std::uint32_t n)
{
    TestMesh mesh;
    mesh.m_VertexCount = 2 * n;
    for (std::uint32_t i = 0; i < n; ++i)
    {
        const std::uint32_t j = (i + 1) % n;
        const std::array<std::uint32_t, 4> quad{i, n + i, n + j, j};
        mesh.m_Polygons.AddFace(quad);
    }
    return mesh;
}

// m × n の格子を周期的につないだトーラス（三角形 2mn 枚、χ = 0）です。
TestMesh MakeTorus(std::uint32_t m, std::uint32_t n)
{
    TestMesh mesh;
    mesh.m_VertexCount = m * n;
    const auto id = [m, n](std::uint32_t i, std::uint32_t j)
    {
        return (i % m) * n + (j % n);
    };
    for (std::uint32_t i = 0; i < m; ++i)
    {
        for (std::uint32_t j = 0; j < n; ++j)
        {
            const std::array<std::uint32_t, 3> lower{id(i, j), id(i + 1, j), id(i + 1, j + 1)};
            const std::array<std::uint32_t, 3> upper{id(i, j), id(i + 1, j + 1), id(i, j + 1)};
            mesh.m_Polygons.AddFace(lower);
            mesh.m_Polygons.AddFace(upper);
        }
    }
    return mesh;
}

// (m+1) × (n+1) 頂点の平面格子（三角形、円板と同相）です。
TestMesh MakeGrid(std::uint32_t m, std::uint32_t n, std::vector<DVec3>* pPositions = nullptr)
{
    TestMesh mesh;
    mesh.m_VertexCount = (m + 1) * (n + 1);
    const auto id = [n](std::uint32_t i, std::uint32_t j)
    {
        return i * (n + 1) + j;
    };
    for (std::uint32_t i = 0; i < m; ++i)
    {
        for (std::uint32_t j = 0; j < n; ++j)
        {
            const std::array<std::uint32_t, 3> lower{id(i, j), id(i + 1, j), id(i + 1, j + 1)};
            const std::array<std::uint32_t, 3> upper{id(i, j), id(i + 1, j + 1), id(i, j + 1)};
            mesh.m_Polygons.AddFace(lower);
            mesh.m_Polygons.AddFace(upper);
        }
    }
    if (pPositions != nullptr)
    {
        pPositions->clear();
        for (std::uint32_t i = 0; i <= m; ++i)
        {
            for (std::uint32_t j = 0; j <= n; ++j)
            {
                pPositions->push_back(DVec3{static_cast<double>(i), static_cast<double>(j), 0.0});
            }
        }
    }
    return mesh;
}

// メビウスの帯（四角形 n 枚、最後の 1 枚をねじってつなぐ、向き付け不可能、境界ループ 1）です。
TestMesh MakeMobius(std::uint32_t n)
{
    TestMesh mesh;
    mesh.m_VertexCount = 2 * n;
    for (std::uint32_t i = 0; i + 1 < n; ++i)
    {
        const std::array<std::uint32_t, 4> quad{i, i + 1, n + i + 1, n + i};
        mesh.m_Polygons.AddFace(quad);
    }
    // 上下を入れ替えてつなぎます。
    const std::array<std::uint32_t, 4> twisted{n - 1, n, 0, 2 * n - 1};
    mesh.m_Polygons.AddFace(twisted);
    return mesh;
}

// 面の頂点列を巡回シフトで正規化（最小の頂点から開始）した面の集合です。並びや開始頂点の違いを無視した比較に使います。
std::vector<std::vector<std::uint32_t>> CanonicalFaces(const PolygonList& polygons)
{
    std::vector<std::vector<std::uint32_t>> faces;
    for (std::uint32_t f = 0; f < polygons.GetFaceCount(); ++f)
    {
        const auto face = polygons.GetFace(f);
        std::vector<std::uint32_t> vertices(face.begin(), face.end());
        std::rotate(vertices.begin(), std::min_element(vertices.begin(), vertices.end()), vertices.end());
        faces.push_back(vertices);
    }
    std::sort(faces.begin(), faces.end());
    return faces;
}

// 面の順序をシャッフルし、各面の開始頂点を回転させます（向きは保つ）。
PolygonList ShufflePolygons(const PolygonList& polygons, std::mt19937& random)
{
    std::vector<std::uint32_t> order(polygons.GetFaceCount());
    for (std::uint32_t i = 0; i < order.size(); ++i)
    {
        order[i] = i;
    }
    std::shuffle(order.begin(), order.end(), random);
    PolygonList shuffled;
    for (const std::uint32_t f : order)
    {
        const auto face = polygons.GetFace(f);
        std::vector<std::uint32_t> vertices(face.begin(), face.end());
        std::rotate(vertices.begin(), vertices.begin() + random() % vertices.size(), vertices.end());
        shuffled.AddFace(vertices);
    }
    return shuffled;
}

// ---------------------------------------------------------------------------------------------------------------------
// CG01
// ---------------------------------------------------------------------------------------------------------------------

void TestIndexAndResult()
{
    static_assert(std::is_convertible_v<VertexIndex, FaceIndex> == false, "Index types must not convert");
    static_assert(std::is_convertible_v<std::uint32_t, VertexIndex> == false, "Index construction must be explicit");
    static_assert(sizeof(VertexIndex) == 4, "Index is 32-bit");
    Check(VertexIndex{}.IsValid() == false && VertexIndex::Invalid().IsValid() == false, "Default index is invalid");
    Check(VertexIndex{3}.IsValid() == true && VertexIndex{3} < VertexIndex{4}, "Index comparison");
    Check(Handle<EdgeTag>{}.IsValid() == false, "Default handle is invalid");
    Check(GetGeometryStatusName(GeometryStatus::NonManifoldEdge) == "NonManifoldEdge", "Status name");
    Check(GetGeometryStatusName(GeometryStatus::InvalidArgument) == "InvalidArgument", "Status name last");
    const GeometryResult<int> error = MakeGeometryError(GeometryStatus::IndexOutOfRange, 7);
    Check(FailsWith(error, GeometryStatus::IndexOutOfRange, 7), "MakeGeometryError");
}

void TestInputNormalization()
{
    // 重複点の統合: 初出順、対応表、-0 と +0 の同一視。
    const std::vector<DVec2> points{DVec2{1, 2}, DVec2{0, 0}, DVec2{1, 2}, DVec2{-0.0, 0}, DVec2{3, -1}, DVec2{0, 0}};
    const auto normalized = NormalizePoints<double, 2>(points);
    Check(normalized.HasValue() == true, "Normalize succeeds");
    if (normalized.HasValue() == true)
    {
        Check(normalized->m_Points.size() == 3 && normalized->m_DuplicateCount == 3 && normalized->m_Completeness == Completeness::Partial, "Duplicates merged");
        Check(normalized->m_Points[0] == DVec2{1, 2} && normalized->m_Points[1] == DVec2{0, 0} && normalized->m_Points[2] == DVec2{3, -1}, "First-occurrence order");
        const std::vector<std::uint32_t> expected{0, 1, 0, 1, 2, 1};
        bool isMappingCorrect = normalized->m_InputToUnique.size() == expected.size();
        for (std::size_t i = 0; i < expected.size() && isMappingCorrect == true; ++i)
        {
            isMappingCorrect = normalized->m_InputToUnique[i].m_Value == expected[i];
        }
        Check(isMappingCorrect == true, "Input-to-unique mapping");
        Check(normalized->m_UniqueToInput == std::vector<std::uint32_t>{0, 1, 4}, "Unique-to-input mapping");
        Check(normalized->m_Bounds.m_Min == DVec2{0, -1} && normalized->m_Bounds.m_Max == DVec2{3, 2}, "Bounds");
    }

    // 重複のない入力は Complete。
    const std::vector<Vec2> unique{Vec2{0, 0}, Vec2{1, 0}};
    const auto uniqueResult = NormalizePoints<float, 2>(unique);
    Check(uniqueResult.HasValue() == true && uniqueResult->m_Completeness == Completeness::Complete && uniqueResult->m_DuplicateCount == 0, "Unique input is complete");

    // 空の入力は成功（空）、境界は EmptyInput。
    const std::vector<DVec3> empty;
    const auto emptyResult = NormalizePoints<double, 3>(empty);
    Check(emptyResult.HasValue() == true && emptyResult->m_Points.empty() == true, "Empty normalize");
    Check(FailsWith(ComputeBounds<double, 3>(empty), GeometryStatus::EmptyInput), "Empty bounds");

    // 非有限値は位置付きで拒否。
    const std::vector<DVec3> invalid{DVec3{0, 0, 0}, DVec3{1, 1, 1}, DVec3{0, std::numeric_limits<double>::infinity(), 0}};
    Check(FailsWith(NormalizePoints<double, 3>(invalid), GeometryStatus::NonFiniteInput, 2), "Infinity rejected");
    const std::vector<DVec3> nan{DVec3{std::numeric_limits<double>::quiet_NaN(), 0, 0}};
    Check(FailsWith(ValidateFinitePoints<double, 3>(nan), GeometryStatus::NonFiniteInput, 0), "NaN rejected");

    // 入力順を入れ替えても一意な点の集合と重複数は変わらない。
    std::mt19937 random(12345);
    std::vector<DVec3> cloud;
    std::uniform_int_distribution<int> coordinate(0, 4);
    for (int i = 0; i < 400; ++i)
    {
        cloud.push_back(DVec3{static_cast<double>(coordinate(random)), static_cast<double>(coordinate(random)), static_cast<double>(coordinate(random))});
    }
    const auto first = NormalizePoints<double, 3>(cloud);
    std::shuffle(cloud.begin(), cloud.end(), random);
    const auto second = NormalizePoints<double, 3>(cloud);
    const auto sortedPoints = [](std::vector<DVec3> values)
    {
        std::sort(values.begin(), values.end(), [](const DVec3& a, const DVec3& b)
        {
            return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z);
        });
        return values;
    };
    Check(first.HasValue() == true && second.HasValue() == true && first->m_DuplicateCount == second->m_DuplicateCount && sortedPoints(first->m_Points) == sortedPoints(second->m_Points), "Order-independent unique set");
    bool isMappingConsistent = second.HasValue() == true;
    for (std::size_t i = 0; i < cloud.size() && isMappingConsistent == true; ++i)
    {
        isMappingConsistent = second->m_Points[second->m_InputToUnique[i].m_Value] == cloud[i];
    }
    Check(isMappingConsistent == true, "Mapping points to equal coordinates");
}

void TestPolygonListValidation()
{
    const TestMesh octahedron = MakeOctahedron();
    Check(ValidatePolygonList(octahedron.m_Polygons, octahedron.m_VertexCount).HasValue() == true, "Valid polygon list");
    Check(octahedron.m_Polygons.GetFaceCount() == 8 && octahedron.m_Polygons.GetFace(1)[0] == 2, "Polygon list access");

    PolygonList outOfRange = octahedron.m_Polygons;
    outOfRange.m_Indices[5] = 6;
    Check(FailsWith(ValidatePolygonList(outOfRange, 6), GeometryStatus::IndexOutOfRange, 5), "Index out of range");

    PolygonList repeated;
    const std::array<std::uint32_t, 4> repeatedFace{0, 1, 2, 1};
    repeated.AddFace(repeatedFace);
    Check(FailsWith(ValidatePolygonList(repeated, 3), GeometryStatus::DegenerateElement, 0), "Repeated vertex in face");

    PolygonList shortFace;
    const std::array<std::uint32_t, 2> segment{0, 1};
    shortFace.AddFace(segment);
    Check(FailsWith(ValidatePolygonList(shortFace, 2), GeometryStatus::DegenerateElement, 0), "Face with two vertices");

    PolygonList badStarts = octahedron.m_Polygons;
    badStarts.m_FaceStarts[3] = 1;
    Check(FailsWith(ValidatePolygonList(badStarts, 6), GeometryStatus::InvalidArgument, 3), "Non-monotone face starts");
    PolygonList badEnd = octahedron.m_Polygons;
    badEnd.m_Indices.push_back(0);
    Check(FailsWith(ValidatePolygonList(badEnd, 6), GeometryStatus::InvalidArgument), "Face starts end mismatch");
    PolygonList noStarts;
    noStarts.m_FaceStarts.clear();
    Check(FailsWith(ValidatePolygonList(noStarts, 0), GeometryStatus::InvalidArgument, 0), "Empty face starts");
    Check(ValidatePolygonList(PolygonList{}, 0).HasValue() == true && PolygonList{}.GetFaceCount() == 0, "Empty polygon list");
}

// ---------------------------------------------------------------------------------------------------------------------
// CG02: Half-Edge
// ---------------------------------------------------------------------------------------------------------------------

// Half-Edge の不変条件を公開 API だけで確認します。
bool CheckHalfEdgeInvariants(const HalfEdgeMesh& mesh)
{
    for (std::uint32_t i = 0; i < mesh.GetHalfEdgeCount(); ++i)
    {
        const HalfEdgeIndex h{i};
        if (mesh.GetTwin(mesh.GetTwin(h)) != h || mesh.GetTwin(h) == h)
        {
            return false;
        }
        if (mesh.GetNext(mesh.GetPrev(h)) != h || mesh.GetPrev(mesh.GetNext(h)) != h)
        {
            return false;
        }
        if (mesh.GetFace(mesh.GetNext(h)) != mesh.GetFace(h))
        {
            return false;
        }
        if (mesh.GetTarget(h) != mesh.GetOrigin(mesh.GetNext(h)) || mesh.GetOrigin(mesh.RotateAroundOrigin(h)) != mesh.GetOrigin(h))
        {
            return false;
        }
    }
    return true;
}

// 頂点の周りの輪の長さ（出ていく半辺の数）を数えます。
std::uint32_t Valence(const HalfEdgeMesh& mesh, VertexIndex vertex)
{
    const HalfEdgeIndex start = mesh.GetVertexHalfEdge(vertex);
    if (start.IsValid() == false)
    {
        return 0;
    }
    std::uint32_t count = 0;
    HalfEdgeIndex current = start;
    do
    {
        ++count;
        current = mesh.RotateAroundOrigin(current);
    } while (current != start);
    return count;
}

void TestHalfEdge()
{
    // 閉じた球面。
    const TestMesh octahedron = MakeOctahedron();
    const auto closed = HalfEdgeMesh::Build(octahedron.m_VertexCount, octahedron.m_Polygons);
    Check(closed.HasValue() == true, "Octahedron builds");
    if (closed.HasValue() == true)
    {
        Check(closed->GetHalfEdgeCount() == 24 && closed->GetEdgeCount() == 12 && closed->GetFaceCount() == 8 && closed->GetVertexCount() == 6, "Octahedron counts");
        Check(CheckHalfEdgeInvariants(*closed) == true, "Octahedron invariants");
        Check(closed->GetBoundaryLoops().empty() == true, "Octahedron has no boundary");
        bool isValenceFour = true;
        for (std::uint32_t v = 0; v < 6; ++v)
        {
            isValenceFour = isValenceFour && Valence(*closed, VertexIndex{v}) == 4 && closed->IsBoundaryVertex(VertexIndex{v}) == false;
        }
        Check(isValenceFour == true, "Octahedron valence");
        Check(CanonicalFaces(closed->ToPolygonList()) == CanonicalFaces(octahedron.m_Polygons) && closed->ToPolygonList().m_Indices == octahedron.m_Polygons.m_Indices, "Octahedron round trip");
        // 半辺 0 は面 0 の (0 → 2) で、次は (2 → 4)、twin は面 4 の (2 → 0)。
        Check(closed->GetOrigin(HalfEdgeIndex{0}) == VertexIndex{0} && closed->GetTarget(HalfEdgeIndex{0}) == VertexIndex{2} && closed->GetFace(closed->GetTwin(HalfEdgeIndex{0})) == FaceIndex{4}, "Octahedron twin");
    }

    // 四角形の立方体。
    const TestMesh cube = MakeCube();
    const auto cubeMesh = HalfEdgeMesh::Build(cube.m_VertexCount, cube.m_Polygons);
    Check(cubeMesh.HasValue() == true && cubeMesh->GetEdgeCount() == 12 && CheckHalfEdgeInvariants(*cubeMesh) == true, "Cube builds");

    // 円板: 境界ループ 1、境界頂点の代表半辺は境界半辺。
    const TestMesh disk = MakeDisk(6);
    const auto diskMesh = HalfEdgeMesh::Build(disk.m_VertexCount, disk.m_Polygons);
    Check(diskMesh.HasValue() == true, "Disk builds");
    if (diskMesh.HasValue() == true)
    {
        Check(CheckHalfEdgeInvariants(*diskMesh) == true, "Disk invariants");
        const auto loops = diskMesh->GetBoundaryLoops();
        Check(loops.size() == 1, "Disk boundary loop");
        Check(diskMesh->IsBoundaryVertex(VertexIndex{0}) == false && diskMesh->IsBoundaryVertex(VertexIndex{1}) == true && diskMesh->IsBoundary(diskMesh->GetVertexHalfEdge(VertexIndex{1})) == true, "Disk boundary vertices");
        Check(Valence(*diskMesh, VertexIndex{0}) == 6 && Valence(*diskMesh, VertexIndex{3}) == 3, "Disk valence");
        std::uint32_t loopLength = 0;
        if (loops.empty() == false)
        {
            HalfEdgeIndex current = loops[0];
            do
            {
                ++loopLength;
                current = diskMesh->GetNext(current);
            } while (current != loops[0]);
        }
        Check(loopLength == 6, "Disk boundary loop length");
    }

    // 穴あき（円環）: 境界ループ 2。孤立頂点も許容。
    TestMesh annulus = MakeAnnulus(5);
    annulus.m_VertexCount += 1;
    const auto annulusMesh = HalfEdgeMesh::Build(annulus.m_VertexCount, annulus.m_Polygons);
    Check(annulusMesh.HasValue() == true && annulusMesh->GetBoundaryLoops().size() == 2 && CheckHalfEdgeInvariants(*annulusMesh) == true, "Annulus has two boundary loops");
    Check(annulusMesh.HasValue() == true && annulusMesh->IsIsolatedVertex(VertexIndex{10}) == true, "Isolated vertex allowed");

    // 非多様体辺・蝶ネクタイ頂点・2 つの閉じた扇・向きの不一致は失敗。
    PolygonList fin;
    const std::array<std::array<std::uint32_t, 3>, 3> finTriangles{{{0, 1, 2}, {1, 0, 3}, {0, 1, 4}}};
    for (const auto& triangle : finTriangles)
    {
        fin.AddFace(triangle);
    }
    Check(FailsWith(HalfEdgeMesh::Build(5, fin), GeometryStatus::NonManifoldEdge, 2), "Non-manifold edge rejected");

    PolygonList bowtie;
    const std::array<std::array<std::uint32_t, 3>, 2> bowtieTriangles{{{0, 1, 2}, {0, 3, 4}}};
    for (const auto& triangle : bowtieTriangles)
    {
        bowtie.AddFace(triangle);
    }
    Check(FailsWith(HalfEdgeMesh::Build(5, bowtie), GeometryStatus::NonManifoldVertex, 0), "Bowtie vertex rejected");

    // 2 つの八面体を頂点 0 で接合（閉じた扇が 2 つ）。
    TestMesh pinched = MakeOctahedron();
    TestMesh second = MakeOctahedron(5);
    pinched.m_VertexCount = 11;
    for (std::uint32_t f = 0; f < second.m_Polygons.GetFaceCount(); ++f)
    {
        std::vector<std::uint32_t> face(second.m_Polygons.GetFace(f).begin(), second.m_Polygons.GetFace(f).end());
        for (auto& vertex : face)
        {
            // 2 つ目の八面体の頂点 5（+x）を頂点 0 と同一視します。
            vertex = vertex == 5 ? 0 : vertex;
        }
        pinched.m_Polygons.AddFace(face);
    }
    Check(FailsWith(HalfEdgeMesh::Build(pinched.m_VertexCount, pinched.m_Polygons), GeometryStatus::NonManifoldVertex, 0), "Pinched closed fans rejected");

    PolygonList flipped;
    const std::array<std::array<std::uint32_t, 3>, 2> flippedTriangles{{{0, 1, 2}, {0, 1, 3}}};
    for (const auto& triangle : flippedTriangles)
    {
        flipped.AddFace(triangle);
    }
    Check(FailsWith(HalfEdgeMesh::Build(4, flipped), GeometryStatus::InconsistentOrientation, 1), "Inconsistent orientation rejected");
    PolygonList duplicateFace;
    duplicateFace.AddFace(flippedTriangles[0]);
    duplicateFace.AddFace(flippedTriangles[0]);
    Check(FailsWith(HalfEdgeMesh::Build(3, duplicateFace), GeometryStatus::InconsistentOrientation, 1), "Duplicate face rejected");
    PolygonList outOfRange = octahedron.m_Polygons;
    outOfRange.m_Indices[0] = 99;
    Check(FailsWith(HalfEdgeMesh::Build(6, outOfRange), GeometryStatus::IndexOutOfRange, 0), "Build rejects out-of-range index");

    // 空のメッシュ。
    const auto empty = HalfEdgeMesh::Build(3, PolygonList{});
    Check(empty.HasValue() == true && empty->GetHalfEdgeCount() == 0 && empty->IsIsolatedVertex(VertexIndex{2}) == true, "Empty half-edge mesh");

    // 破損した生の配列の検出。
    if (closed.HasValue() == true)
    {
        const HalfEdgeArrays good = closed->GetArrays();
        Check(HalfEdgeMesh::FromArrays(good).HasValue() == true, "FromArrays accepts valid arrays");

        HalfEdgeArrays badTwin = good;
        badTwin.m_Twin[0] = HalfEdgeIndex{1};
        Check(FailsWith(HalfEdgeMesh::FromArrays(badTwin), GeometryStatus::BrokenConnectivity), "Broken twin detected");

        HalfEdgeArrays badNext = good;
        std::swap(badNext.m_Next[0], badNext.m_Next[3]);
        Check(FailsWith(HalfEdgeMesh::FromArrays(badNext), GeometryStatus::BrokenConnectivity), "Broken next detected");

        HalfEdgeArrays badFace = good;
        badFace.m_Face[0] = FaceIndex{1};
        Check(FailsWith(HalfEdgeMesh::FromArrays(badFace), GeometryStatus::BrokenConnectivity), "Broken face detected");

        HalfEdgeArrays badRange = good;
        badRange.m_Origin[4] = VertexIndex{100};
        Check(FailsWith(HalfEdgeMesh::FromArrays(badRange), GeometryStatus::BrokenConnectivity, 4), "Out-of-range origin detected");

        HalfEdgeArrays badVertex = good;
        badVertex.m_VertexHalfEdge[0] = HalfEdgeIndex::Invalid();
        Check(FailsWith(HalfEdgeMesh::FromArrays(badVertex), GeometryStatus::BrokenConnectivity, 0), "Missing vertex half-edge detected");

        HalfEdgeArrays badSize = good;
        badSize.m_Next.pop_back();
        Check(FailsWith(HalfEdgeMesh::FromArrays(badSize), GeometryStatus::InvalidArgument), "Array size mismatch detected");
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// CG02: Quad-Edge
// ---------------------------------------------------------------------------------------------------------------------

// Guibas–Stolfi の代数的性質をすべての向き付き辺で確認します（E1–E5 相当: Rot^4 = e、Rot^2 != e、
// Rot(Onext(Rot(Onext(e)))) = e、Onext(Rot(Onext(Rot(e)))) = e、および導出移動の整合）。
bool CheckQuadEdgeIdentities(const QuadEdgeMesh& mesh)
{
    for (const QuadEdgeRef edge : mesh.GetLiveEdges())
    {
        for (std::uint32_t r = 0; r < 4; ++r)
        {
            const QuadEdgeRef e{edge.m_Value + r};
            if (e.Rot().Rot().Rot().Rot() != e || e.Rot().Rot() == e || e.Sym() != e.Rot().Rot() || e.InvRot() != e.Rot().Rot().Rot())
            {
                return false;
            }
            if (mesh.Onext(mesh.Onext(e).Rot()).Rot() != e || mesh.Onext(mesh.Onext(e.Rot()).Rot()) != e)
            {
                return false;
            }
            if (mesh.Lnext(mesh.Lprev(e)) != e || mesh.Lprev(mesh.Lnext(e)) != e || mesh.Rnext(mesh.Rprev(e)) != e || mesh.Dnext(mesh.Dprev(e)) != e || mesh.Oprev(mesh.Onext(e)) != e)
            {
                return false;
            }
            if (mesh.IsAlive(mesh.Onext(e)) == false || mesh.Onext(e).IsPrimal() != e.IsPrimal())
            {
                return false;
            }
        }
    }
    return true;
}

// 主辺の Lnext の輪（面）と Onext の輪（頂点）の数を数えます。
struct OrbitCounts
{
    std::uint32_t m_Faces = 0;
    std::uint32_t m_Vertices = 0;
};

OrbitCounts CountOrbits(const QuadEdgeMesh& mesh)
{
    OrbitCounts counts;
    std::vector<bool> isFaceVisited(static_cast<std::size_t>(mesh.GetRecordCount()) * 4, false);
    std::vector<bool> isVertexVisited(isFaceVisited.size(), false);
    for (const QuadEdgeRef edge : mesh.GetLiveEdges())
    {
        for (const QuadEdgeRef start : {edge, edge.Sym()})
        {
            if (isFaceVisited[start.m_Value] == false)
            {
                ++counts.m_Faces;
                QuadEdgeRef current = start;
                do
                {
                    isFaceVisited[current.m_Value] = true;
                    current = mesh.Lnext(current);
                } while (current != start);
            }
            if (isVertexVisited[start.m_Value] == false)
            {
                ++counts.m_Vertices;
                QuadEdgeRef current = start;
                do
                {
                    isVertexVisited[current.m_Value] = true;
                    current = mesh.Onext(current);
                } while (current != start);
            }
        }
    }
    return counts;
}

void TestQuadEdgePrimitives()
{
    QuadEdgeMesh mesh;
    const auto made = mesh.MakeEdge();
    Check(made.HasValue() == true, "MakeEdge succeeds");
    const QuadEdgeRef e = *made;
    // 孤立辺: Onext(e) = e、Onext(Sym e) = Sym e、双対側は Rot と InvRot が互いを指す（左右が同じ面）。
    Check(mesh.Onext(e) == e && mesh.Onext(e.Sym()) == e.Sym() && mesh.Onext(e.Rot()) == e.InvRot() && mesh.Onext(e.InvRot()) == e.Rot(), "Isolated edge rings");
    Check(mesh.Lnext(e) == e.Sym() && mesh.Lnext(e.Sym()) == e, "Isolated edge left face");
    Check(CheckQuadEdgeIdentities(mesh) == true, "Isolated edge identities");

    // Guibas–Stolfi の手順で三角形を作ります: a = 0 → 1、b = 1 → 2、Splice(Sym a, b)、c = Connect(b, a)。
    QuadEdgeMesh triangleMesh;
    const QuadEdgeRef a = *triangleMesh.MakeEdge();
    const QuadEdgeRef b = *triangleMesh.MakeEdge();
    triangleMesh.SetEndpoints(a, VertexIndex{0}, VertexIndex{1});
    triangleMesh.SetEndpoints(b, VertexIndex{1}, VertexIndex{2});
    Check(triangleMesh.Splice(a.Sym(), b).HasValue() == true, "Splice succeeds");
    const auto connected = triangleMesh.Connect(b, a);
    Check(connected.HasValue() == true, "Connect succeeds");
    if (connected.HasValue() == true)
    {
        const QuadEdgeRef c = *connected;
        Check(triangleMesh.GetOrigin(c) == VertexIndex{2} && triangleMesh.GetDestination(c) == VertexIndex{0}, "Connect endpoints");
        Check(triangleMesh.Lnext(a) == b && triangleMesh.Lnext(b) == c && triangleMesh.Lnext(c) == a, "Triangle left face orbit");
        const OrbitCounts counts = CountOrbits(triangleMesh);
        // 三角形は平面上で内側と外側の 2 面、頂点 3: V - E + F = 3 - 3 + 2 = 2。
        Check(counts.m_Faces == 2 && counts.m_Vertices == 3 && triangleMesh.GetLiveEdgeCount() == 3, "Triangle orbits");
        Check(CheckQuadEdgeIdentities(triangleMesh) == true, "Triangle identities");
    }

    // Splice は自己逆: 同じ引数でもう一度呼ぶと元に戻る。
    QuadEdgeMesh spliceMesh;
    const QuadEdgeRef x = *spliceMesh.MakeEdge();
    const QuadEdgeRef y = *spliceMesh.MakeEdge();
    Check(spliceMesh.Splice(x, y).HasValue() == true && spliceMesh.Onext(x) == y && spliceMesh.Onext(y) == x, "Splice joins rings");
    Check(spliceMesh.Splice(x, y).HasValue() == true && spliceMesh.Onext(x) == x && spliceMesh.Onext(y) == y && CheckQuadEdgeIdentities(spliceMesh) == true, "Splice is an involution");
    Check(FailsWith(spliceMesh.Splice(x, y.Rot()), GeometryStatus::InvalidArgument), "Splice rejects primal/dual mix");

    // 削除・再利用・世代付き Handle。
    QuadEdgeMesh lifetimeMesh;
    const QuadEdgeRef first = *lifetimeMesh.MakeEdge();
    const QuadEdgeRef keep = *lifetimeMesh.MakeEdge();
    Check(lifetimeMesh.Splice(first, keep).HasValue() == true, "Lifetime splice");
    const QuadEdgeHandle oldHandle = lifetimeMesh.MakeHandle(first.Sym());
    Check(lifetimeMesh.Resolve(oldHandle).HasValue() == true && *lifetimeMesh.Resolve(oldHandle) == first.Sym(), "Handle resolves while alive");
    Check(lifetimeMesh.DeleteEdge(first).HasValue() == true, "DeleteEdge succeeds");
    Check(lifetimeMesh.IsAlive(first) == false && lifetimeMesh.GetLiveEdgeCount() == 1 && lifetimeMesh.Onext(keep) == keep, "Deleted edge removed from ring");
    Check(FailsWith(lifetimeMesh.Resolve(oldHandle), GeometryStatus::InvalidHandle), "Handle invalid after delete");
    Check(FailsWith(lifetimeMesh.DeleteEdge(first), GeometryStatus::InvalidHandle) && FailsWith(lifetimeMesh.Splice(first, keep), GeometryStatus::InvalidHandle) && FailsWith(lifetimeMesh.Connect(first, keep), GeometryStatus::InvalidHandle) && FailsWith(lifetimeMesh.Swap(first), GeometryStatus::InvalidHandle), "Operations reject deleted edge");
    Check(lifetimeMesh.Onext(keep) == keep, "Rejected operations leave mesh unchanged");
    const QuadEdgeRef reused = *lifetimeMesh.MakeEdge();
    Check(reused.GetRecord() == first.GetRecord() && lifetimeMesh.GetRecordCount() == 2, "Record reused");
    Check(FailsWith(lifetimeMesh.Resolve(oldHandle), GeometryStatus::InvalidHandle), "Old handle stays invalid after reuse");
    Check(lifetimeMesh.Resolve(lifetimeMesh.MakeHandle(reused)).HasValue() == true, "New handle resolves");
    Check(lifetimeMesh.MakeHandle(QuadEdgeRef{}).m_Ref.IsValid() == false && FailsWith(lifetimeMesh.Resolve(QuadEdgeHandle{}), GeometryStatus::InvalidHandle), "Invalid ref handle");
    Check(CheckQuadEdgeIdentities(lifetimeMesh) == true, "Identities after delete and reuse");
}

void TestTopologyConversion()
{
    const std::array<TestMesh, 5> meshes{MakeOctahedron(), MakeCube(), MakeDisk(7), MakeAnnulus(6), MakeTorus(4, 5)};
    const std::array<std::uint32_t, 5> boundaryLoops{0, 0, 1, 2, 0};
    for (std::size_t i = 0; i < meshes.size(); ++i)
    {
        const auto halfEdge = HalfEdgeMesh::Build(meshes[i].m_VertexCount, meshes[i].m_Polygons);
        if (halfEdge.HasValue() == false)
        {
            Check(false, "Conversion input builds");
            continue;
        }
        const auto conversion = ConvertToQuadEdge(*halfEdge);
        if (conversion.HasValue() == false)
        {
            Check(false, "ConvertToQuadEdge succeeds");
            continue;
        }
        const QuadEdgeMesh& quad = conversion->m_Mesh;
        Check(quad.GetLiveEdgeCount() == halfEdge->GetEdgeCount(), "Quad-Edge edge count");
        Check(CheckQuadEdgeIdentities(quad) == true, "Converted identities");
        const OrbitCounts counts = CountOrbits(quad);
        Check(counts.m_Faces == halfEdge->GetFaceCount() + boundaryLoops[i] && counts.m_Vertices == meshes[i].m_VertexCount, "Converted orbit counts");

        bool isMappingConsistent = true;
        for (std::uint32_t h = 0; h < halfEdge->GetHalfEdgeCount(); ++h)
        {
            const HalfEdgeIndex index{h};
            const QuadEdgeRef e = conversion->m_HalfEdgeToQuadEdge[h];
            isMappingConsistent = isMappingConsistent && quad.GetOrigin(e) == halfEdge->GetOrigin(index) && quad.GetDestination(e) == halfEdge->GetTarget(index) && quad.GetLeft(e) == halfEdge->GetFace(index) && quad.Lnext(e) == conversion->m_HalfEdgeToQuadEdge[halfEdge->GetNext(index).m_Value] && quad.Onext(e) == conversion->m_HalfEdgeToQuadEdge[halfEdge->RotateAroundOrigin(index).m_Value] && e.Sym() == conversion->m_HalfEdgeToQuadEdge[halfEdge->GetTwin(index).m_Value];
        }
        Check(isMappingConsistent == true, "Half-edge to quad-edge mapping");

        const auto back = ConvertToHalfEdge(quad, meshes[i].m_VertexCount);
        Check(back.HasValue() == true && CanonicalFaces(back->ToPolygonList()) == CanonicalFaces(meshes[i].m_Polygons) && back->GetBoundaryLoops().size() == boundaryLoops[i], "Round trip through quad-edge");
    }

    // Swap: 正方形を対角線 0–2 で分けた 2 三角形を、対角線 1–3 に付け替えます。
    PolygonList square;
    const std::array<std::array<std::uint32_t, 3>, 2> squareTriangles{{{0, 1, 2}, {0, 2, 3}}};
    for (const auto& triangle : squareTriangles)
    {
        square.AddFace(triangle);
    }
    const auto squareMesh = HalfEdgeMesh::Build(4, square);
    auto squareQuad = squareMesh.HasValue() == true ? ConvertToQuadEdge(*squareMesh) : GeometryResult<QuadEdgeConversion>(MakeGeometryError(GeometryStatus::InvalidArgument));
    Check(squareQuad.HasValue() == true, "Square converts");
    if (squareQuad.HasValue() == true)
    {
        // 半辺 2 は面 0 の (2 → 0)、つまり対角線です。
        QuadEdgeMesh& quad = squareQuad->m_Mesh;
        const QuadEdgeRef diagonal = squareQuad->m_HalfEdgeToQuadEdge[2];
        Check(quad.GetOrigin(diagonal) == VertexIndex{2} && quad.GetDestination(diagonal) == VertexIndex{0}, "Diagonal located");
        const QuadEdgeHandle handle = quad.MakeHandle(diagonal);
        Check(quad.Swap(diagonal).HasValue() == true, "Swap succeeds");
        const VertexIndex origin = quad.GetOrigin(diagonal);
        const VertexIndex destination = quad.GetDestination(diagonal);
        Check(std::min(origin, destination) == VertexIndex{1} && std::max(origin, destination) == VertexIndex{3}, "Swap moves diagonal");
        Check(quad.Resolve(handle).HasValue() == true, "Swap keeps handle");
        Check(CheckQuadEdgeIdentities(quad) == true, "Swap identities");
        // 面データは Swap で更新されないため、左右の面を付け直してから Half-Edge へ戻します。
        quad.SetFaces(diagonal, FaceIndex{0}, FaceIndex{1});
        QuadEdgeRef current = quad.Lnext(diagonal);
        while (current != diagonal)
        {
            quad.SetData(current.InvRot(), 0);
            current = quad.Lnext(current);
        }
        current = quad.Lnext(diagonal.Sym());
        while (current != diagonal.Sym())
        {
            quad.SetData(current.InvRot(), 1);
            current = quad.Lnext(current);
        }
        const auto swapped = ConvertToHalfEdge(quad, 4);
        Check(swapped.HasValue() == true && swapped->GetFaceCount() == 2 && swapped->GetBoundaryLoops().size() == 1, "Swapped mesh converts back");
        if (swapped.HasValue() == true)
        {
            const auto report = AnalyzeTopology(4, swapped->ToPolygonList());
            Check(report.HasValue() == true && report->m_Class == SurfaceClass::ManifoldWithBoundary && report->m_EulerCharacteristic == 1, "Swapped mesh is a disk");
            bool hasNewDiagonal = false;
            for (std::uint32_t h = 0; h < swapped->GetHalfEdgeCount(); ++h)
            {
                const auto o = swapped->GetOrigin(HalfEdgeIndex{h}).m_Value;
                const auto t = swapped->GetTarget(HalfEdgeIndex{h}).m_Value;
                hasNewDiagonal = hasNewDiagonal || (o == 1 && t == 3);
            }
            Check(hasNewDiagonal == true, "Swapped mesh uses diagonal 1-3");
        }
    }

    // 破損した Quad-Edge（始点データ未設定）は変換で失敗。
    QuadEdgeMesh unset;
    (void)unset.MakeEdge();
    Check(FailsWith(ConvertToHalfEdge(unset, 4), GeometryStatus::BrokenConnectivity, 0), "Unset origin rejected");
}

// ---------------------------------------------------------------------------------------------------------------------
// CG03
// ---------------------------------------------------------------------------------------------------------------------

void TestTopologyValidation()
{
    const auto sphere = AnalyzeTopology(6, MakeOctahedron().m_Polygons);
    Check(sphere.HasValue() == true && sphere->m_Class == SurfaceClass::ClosedManifold && sphere->m_EulerCharacteristic == 2 && sphere->m_Components.size() == 1 && sphere->m_IsOrientable == true && sphere->m_BoundaryLoopCount == 0, "Sphere classified");

    const auto cube = AnalyzeTopology(8, MakeCube().m_Polygons);
    Check(cube.HasValue() == true && cube->m_Class == SurfaceClass::ClosedManifold && cube->m_EulerCharacteristic == 2 && cube->m_EdgeCount == 12, "Cube classified");

    const TestMesh torusMesh = MakeTorus(5, 6);
    const auto torus = AnalyzeTopology(torusMesh.m_VertexCount, torusMesh.m_Polygons);
    Check(torus.HasValue() == true && torus->m_Class == SurfaceClass::ClosedManifold && torus->m_EulerCharacteristic == 0, "Torus classified");

    const auto disk = AnalyzeTopology(9, MakeDisk(8).m_Polygons);
    Check(disk.HasValue() == true && disk->m_Class == SurfaceClass::ManifoldWithBoundary && disk->m_EulerCharacteristic == 1 && disk->m_BoundaryLoopCount == 1 && disk->m_BoundaryEdgeCount == 8 && disk->m_IsClosed == false, "Disk classified");

    const TestMesh annulusMesh = MakeAnnulus(6);
    const auto annulus = AnalyzeTopology(annulusMesh.m_VertexCount + 2, annulusMesh.m_Polygons);
    Check(annulus.HasValue() == true && annulus->m_Class == SurfaceClass::ManifoldWithBoundary && annulus->m_EulerCharacteristic == 0 && annulus->m_BoundaryLoopCount == 2 && annulus->m_IsolatedVertexCount == 2, "Annulus (hole) classified");

    const TestMesh gridMesh = MakeGrid(4, 3);
    const auto grid = AnalyzeTopology(gridMesh.m_VertexCount, gridMesh.m_Polygons);
    Check(grid.HasValue() == true && grid->m_EulerCharacteristic == 1 && grid->m_BoundaryLoopCount == 1 && grid->m_BoundaryEdgeCount == 14, "Grid classified");

    const TestMesh mobiusMesh = MakeMobius(6);
    const auto mobius = AnalyzeTopology(mobiusMesh.m_VertexCount, mobiusMesh.m_Polygons);
    Check(mobius.HasValue() == true && mobius->m_Class == SurfaceClass::InconsistentlyOriented && mobius->m_IsOrientable == false && mobius->m_BoundaryLoopCount == 1 && mobius->m_EulerCharacteristic == 0 && mobius->m_InconsistentEdges.size() == 1, "Mobius strip classified");

    // 1 面だけ裏返した八面体: 向きは不一致だが向き付け可能。
    PolygonList flippedOctahedron = MakeOctahedron().m_Polygons;
    std::swap(flippedOctahedron.m_Indices[0], flippedOctahedron.m_Indices[1]);
    const auto flipped = AnalyzeTopology(6, flippedOctahedron);
    Check(flipped.HasValue() == true && flipped->m_Class == SurfaceClass::InconsistentlyOriented && flipped->m_IsOrientable == true && flipped->m_InconsistentEdges.size() == 3, "Flipped face classified");

    // 非多様体辺（3 面が共有）。
    PolygonList fin;
    const std::array<std::array<std::uint32_t, 3>, 3> finTriangles{{{0, 1, 2}, {1, 0, 3}, {0, 1, 4}}};
    for (const auto& triangle : finTriangles)
    {
        fin.AddFace(triangle);
    }
    const auto finReport = AnalyzeTopology(5, fin);
    Check(finReport.HasValue() == true && finReport->m_Class == SurfaceClass::NonManifold && finReport->m_NonManifoldEdges.size() == 1 && finReport->m_NonManifoldEdges[0] == VertexPair{0, 1}, "Non-manifold edge reported");
    Check(finReport.HasValue() == true && finReport->m_NonManifoldVertices.size() == 2 && finReport->m_IsOrientable == false, "Non-manifold edge endpoints reported");

    // 蝶ネクタイ: 1 成分（頂点で接続）、頂点 0 が非多様体、境界ループは 1 と数える。
    PolygonList bowtie;
    const std::array<std::array<std::uint32_t, 3>, 2> bowtieTriangles{{{0, 1, 2}, {0, 3, 4}}};
    for (const auto& triangle : bowtieTriangles)
    {
        bowtie.AddFace(triangle);
    }
    const auto bowtieReport = AnalyzeTopology(5, bowtie);
    Check(bowtieReport.HasValue() == true && bowtieReport->m_Class == SurfaceClass::NonManifold && bowtieReport->m_NonManifoldVertices.size() == 1 && bowtieReport->m_NonManifoldVertices[0] == VertexIndex{0} && bowtieReport->m_Components.size() == 1 && bowtieReport->m_NonManifoldEdges.empty() == true, "Bowtie classified");

    // 2 成分: 八面体 + 円板（別頂点）。成分ごとの Euler 標数と面の成分番号。
    PolygonList twoParts = MakeOctahedron().m_Polygons;
    const TestMesh diskMesh = MakeDisk(5);
    for (std::uint32_t f = 0; f < diskMesh.m_Polygons.GetFaceCount(); ++f)
    {
        std::vector<std::uint32_t> face(diskMesh.m_Polygons.GetFace(f).begin(), diskMesh.m_Polygons.GetFace(f).end());
        for (auto& vertex : face)
        {
            vertex += 6;
        }
        twoParts.AddFace(face);
    }
    const auto parts = AnalyzeTopology(12, twoParts);
    Check(parts.HasValue() == true && parts->m_Components.size() == 2 && parts->m_Components[0].m_EulerCharacteristic == 2 && parts->m_Components[1].m_EulerCharacteristic == 1 && parts->m_EulerCharacteristic == 3, "Two components classified");
    Check(parts.HasValue() == true && parts->m_FaceComponent[0] == 0 && parts->m_FaceComponent[8] == 1 && parts->m_Components[1].m_BoundaryLoopCount == 1 && parts->m_Class == SurfaceClass::ManifoldWithBoundary, "Component assignment");

    // 破損した接続は失敗。空は Empty。
    PolygonList broken = MakeOctahedron().m_Polygons;
    broken.m_Indices[3] = 42;
    Check(FailsWith(AnalyzeTopology(6, broken), GeometryStatus::IndexOutOfRange, 3), "Broken connectivity rejected");
    const auto empty = AnalyzeTopology(4, PolygonList{});
    Check(empty.HasValue() == true && empty->m_Class == SurfaceClass::Empty && empty->m_IsolatedVertexCount == 4, "Empty classified");

    // 面の順序・開始頂点を入れ替えても分類は同じ。
    std::mt19937 random(2026);
    const std::array<TestMesh, 4> meshes{MakeOctahedron(), MakeTorus(4, 4), MakeAnnulus(7), MakeMobius(5)};
    bool isOrderInvariant = true;
    for (const TestMesh& mesh : meshes)
    {
        const auto original = AnalyzeTopology(mesh.m_VertexCount, mesh.m_Polygons);
        for (int trial = 0; trial < 5; ++trial)
        {
            const auto shuffled = AnalyzeTopology(mesh.m_VertexCount, ShufflePolygons(mesh.m_Polygons, random));
            isOrderInvariant = isOrderInvariant && original.HasValue() == true && shuffled.HasValue() == true && original->m_Class == shuffled->m_Class && original->m_EulerCharacteristic == shuffled->m_EulerCharacteristic && original->m_BoundaryLoopCount == shuffled->m_BoundaryLoopCount && original->m_IsOrientable == shuffled->m_IsOrientable && original->m_InconsistentEdges == shuffled->m_InconsistentEdges && original->m_Components.size() == shuffled->m_Components.size();
        }
    }
    Check(isOrderInvariant == true, "Classification is order invariant");

    // Half-Edge で構築できるものと AnalyzeTopology の多様体判定（向き一貫）が一致すること。
    const std::array<PolygonList, 5> candidates{MakeOctahedron().m_Polygons, fin, bowtie, flippedOctahedron, MakeAnnulus(4).m_Polygons};
    const std::array<std::uint32_t, 5> vertexCounts{6, 5, 5, 6, 8};
    bool isAgreeing = true;
    for (std::size_t i = 0; i < candidates.size(); ++i)
    {
        const auto report = AnalyzeTopology(vertexCounts[i], candidates[i]);
        const bool isRepresentable = report.HasValue() == true && report->m_IsManifold == true && report->m_IsConsistentlyOriented == true;
        isAgreeing = isAgreeing && isRepresentable == HalfEdgeMesh::Build(vertexCounts[i], candidates[i]).HasValue();
    }
    Check(isAgreeing == true, "Half-edge representability matches analysis");
}

// 総当たりの参照実装です（AABB の重なり、共有頂点のない組）。
std::vector<std::array<std::uint32_t, 2>> BruteForceCandidates(const std::vector<DVec3>& positions, const PolygonList& polygons, bool includeShared)
{
    std::vector<std::array<std::uint32_t, 2>> pairs;
    const auto box = [&](std::uint32_t f, std::size_t axis, bool isMax)
    {
        double value = positions[polygons.GetFace(f)[0]][axis];
        for (const auto v : polygons.GetFace(f))
        {
            value = isMax == true ? std::max(value, positions[v][axis]) : std::min(value, positions[v][axis]);
        }
        return value;
    };
    for (std::uint32_t a = 0; a < polygons.GetFaceCount(); ++a)
    {
        for (std::uint32_t b = a + 1; b < polygons.GetFaceCount(); ++b)
        {
            bool isOverlapping = true;
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                isOverlapping = isOverlapping && box(a, axis, true) >= box(b, axis, false) && box(b, axis, true) >= box(a, axis, false);
            }
            bool isSharing = false;
            for (const auto va : polygons.GetFace(a))
            {
                for (const auto vb : polygons.GetFace(b))
                {
                    isSharing = isSharing || va == vb;
                }
            }
            if (isOverlapping == true && (isSharing == false || includeShared == true))
            {
                pairs.push_back({a, b});
            }
        }
    }
    return pairs;
}

void TestSelfIntersectionCandidates()
{
    std::mt19937 random(7);
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    std::vector<DVec3> positions;
    for (int i = 0; i < 90; ++i)
    {
        positions.push_back(DVec3{uniform(random), uniform(random), uniform(random)});
    }
    PolygonList soup;
    for (std::uint32_t i = 0; i < 60; ++i)
    {
        std::uint32_t a = random() % 90;
        std::uint32_t b = random() % 90;
        std::uint32_t c = random() % 90;
        if (a == b || b == c || a == c)
        {
            continue;
        }
        const std::array<std::uint32_t, 3> triangle{a, b, c};
        soup.AddFace(triangle);
    }
    for (const bool includeShared : {false, true})
    {
        SelfIntersectionCandidateOptions options;
        options.m_IncludeFacesSharingVertex = includeShared;
        const auto candidates = FindSelfIntersectionCandidates<double, 3>(positions, soup, options);
        const auto reference = BruteForceCandidates(positions, soup, includeShared);
        bool isMatching = candidates.HasValue() == true && candidates->size() == reference.size();
        for (std::size_t i = 0; isMatching == true && i < reference.size(); ++i)
        {
            isMatching = (*candidates)[i].m_First.m_Value == reference[i][0] && (*candidates)[i].m_Second.m_Value == reference[i][1];
        }
        Check(isMatching == true, "Candidates match brute force");
    }

    // 平面格子を折り返して重ねると、共有頂点のない面同士が候補になる。平らなままなら候補は対角で接する組だけ。
    std::vector<DVec3> gridPositions;
    const TestMesh grid = MakeGrid(4, 1, &gridPositions);
    const auto flat = FindSelfIntersectionCandidates<double, 3>(gridPositions, grid.m_Polygons);
    Check(flat.HasValue() == true && flat->size() == BruteForceCandidates(gridPositions, grid.m_Polygons, false).size(), "Flat grid candidates");
    std::vector<DVec3> folded = gridPositions;
    for (auto& p : folded)
    {
        // x > 2 の部分を x = 2 で折り返し、z を少しずらして重ねます。
        if (p.x > 2.0)
        {
            p = DVec3{4.0 - p.x, p.y, 1e-3};
        }
    }
    const auto overlap = FindSelfIntersectionCandidates<double, 3>(folded, grid.m_Polygons);
    Check(overlap.HasValue() == true && overlap->size() > flat->size(), "Folded grid adds candidates");

    std::vector<DVec3> badPositions = gridPositions;
    badPositions[3].y = std::numeric_limits<double>::quiet_NaN();
    Check(FailsWith(FindSelfIntersectionCandidates<double, 3>(badPositions, grid.m_Polygons), GeometryStatus::NonFiniteInput, 3), "Candidates reject NaN");
    Check(FailsWith(FindSelfIntersectionCandidates<double, 3>(std::span<const DVec3>(gridPositions.data(), 4), grid.m_Polygons), GeometryStatus::IndexOutOfRange), "Candidates reject short positions");

    // 2D 版。
    const std::vector<DVec2> square{DVec2{0, 0}, DVec2{1, 0}, DVec2{1, 1}, DVec2{0, 1}, DVec2{0.5, 0.5}, DVec2{2, 0.5}, DVec2{2, 2}};
    PolygonList planar;
    const std::array<std::array<std::uint32_t, 3>, 2> planarTriangles{{{0, 1, 2}, {4, 5, 6}}};
    for (const auto& triangle : planarTriangles)
    {
        planar.AddFace(triangle);
    }
    const auto planarCandidates = FindSelfIntersectionCandidates<double, 2>(square, planar);
    Check(planarCandidates.HasValue() == true && planarCandidates->size() == 1 && planarCandidates->front().m_SharedVertexCount == 0, "2D candidates");
}
}

int main()
{
    TestIndexAndResult();
    TestInputNormalization();
    TestPolygonListValidation();
    TestHalfEdge();
    TestQuadEdgePrimitives();
    TestTopologyConversion();
    TestTopologyValidation();
    TestSelfIntersectionCandidates();
    if (g_FailureCount != 0)
    {
        std::printf("%d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("GeometryTopology tests passed\n");
    return 0;
}
