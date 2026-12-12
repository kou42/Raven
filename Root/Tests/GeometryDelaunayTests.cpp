// Computational Geometry ロードマップ Stage 2（CG07–CG11）のテストです。
// ビルド: Raven/Geometry/Core/*.cpp、Raven/Geometry/Topology/*.cpp、Raven/Geometry/Delaunay/*.cpp、
// Raven/Math/Precision/RobustPredicate.cpp を一緒にリンクします。
#include "Raven/Geometry/ConvexHull/ConvexHull2D.h"
#include "Raven/Geometry/Delaunay/DelaunayDivideConquer2D.h"
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
#include "Raven/Geometry/Delaunay/TriangleConnectivity2D.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numbers>
#include <random>
#include <set>
#include <vector>
using namespace Raven::geometry;
using Raven::math::DVec2;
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

template<class TValue>
bool FailsWith(const GeometryResult<TValue>& result, GeometryStatus status)
{
    return result.HasValue() == false && result.GetError().m_Status == status;
}

template<class TValue>
bool FailsWithElement(const GeometryResult<TValue>& result, GeometryStatus status, std::uint64_t element)
{
    return FailsWith(result, status) == true && result.GetError().m_Element == element;
}

Raven::math::DenseVector<double, 2> ToDense(const DVec2& point)
{
    return Raven::math::DenseVector<double, 2>{point[0], point[1]};
}

int Orient(const DVec2& a, const DVec2& b, const DVec2& c)
{
    return Raven::math::Orient2DSign(ToDense(a), ToDense(b), ToDense(c));
}

int InCircle(const DVec2& a, const DVec2& b, const DVec2& c, const DVec2& d)
{
    return Raven::math::InCircleSign(ToDense(a), ToDense(b), ToDense(c), ToDense(d));
}

// ---------------------------------------------------------------------------------------------------------------------
// 入力群
// ---------------------------------------------------------------------------------------------------------------------

enum class Distribution
{
    Uniform,
    Circle,
    IntegerGrid,
    Cluster,
    NearDegenerate,
};

// IntegerGrid は共線・共円・重複を大量に含み、Circle は全点がほぼ共円、NearDegenerate は 0.5 付近を 1 ULP 刻みにした格子です。
std::vector<DVec2> MakePoints(Distribution distribution, std::size_t count, std::mt19937_64& random)
{
    std::vector<DVec2> points;
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    std::uniform_int_distribution<int> integer(0, 9);
    for (std::size_t i = 0; i < count; ++i)
    {
        switch (distribution)
        {
        case Distribution::Uniform:
            points.push_back(DVec2{uniform(random), uniform(random)});
            break;
        case Distribution::Circle:
        {
            const double angle = (uniform(random) + 1.0) * std::numbers::pi;
            points.push_back(DVec2{std::cos(angle), std::sin(angle)});
            break;
        }
        case Distribution::IntegerGrid:
            points.push_back(DVec2{static_cast<double>(integer(random)), static_cast<double>(integer(random))});
            break;
        case Distribution::Cluster:
            points.push_back(DVec2{1e6 + uniform(random) * 1e-6, -3.0 + uniform(random) * 1e-6});
            break;
        case Distribution::NearDegenerate:
        {
            const double ulp = std::ldexp(1.0, -53);
            points.push_back(DVec2{0.5 + ulp * integer(random), 0.5 + ulp * integer(random)});
            break;
        }
        }
    }
    return points;
}

// 正方格子（全点が共線・共円の大きな集合に属する、最も退化した入力）です。
std::vector<DVec2> MakeGrid(int size)
{
    std::vector<DVec2> points;
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            points.push_back(DVec2{static_cast<double>(x), static_cast<double>(y)});
        }
    }
    return points;
}

// 三角形を「最小の頂点番号が先頭」になるよう回して整列した集合です（向きを保ったまま比較するため）。
std::vector<TriangleVertices> Canonicalize(std::vector<TriangleVertices> triangles)
{
    for (TriangleVertices& triangle : triangles)
    {
        while (triangle[0] > triangle[1] || triangle[0] > triangle[2])
        {
            triangle = TriangleVertices{triangle[1], triangle[2], triangle[0]};
        }
    }
    std::sort(triangles.begin(), triangles.end());
    return triangles;
}

// 独立参照による Delaunay 性の検査です。
// - 全三角形が反時計回り（Orient2D > 0）。
// - 全三角形の外接円の内側（厳密）に頂点がない（全頂点との総当たり、厳密 InCircle）。
// - 三角形数が 2n - h - 2（h は凸包の境界上の点数。共線点を含む）。三角形分割の三角形数は点集合だけで決まります。
// - 全頂点がいずれかの三角形に使われる。
// これらがすべて成り立てば、交差のない Delaunay 三角形分割です（重なりがあれば三角形数か空円条件が崩れます）。
bool IsDelaunayByBruteForce(const std::vector<DVec2>& points, const std::vector<std::uint32_t>& vertices, const std::vector<TriangleVertices>& triangles)
{
    std::vector<DVec2> livePoints;
    for (const std::uint32_t v : vertices)
    {
        livePoints.push_back(points[v]);
    }
    const auto hull = ComputeConvexHull2D<double>(livePoints, ConvexHull2DOptions{true});
    if (hull.HasValue() == false)
    {
        return false;
    }
    if (hull->m_Dimension != HullDimension::Polygon)
    {
        return triangles.empty();
    }
    const std::size_t expected = 2u * vertices.size() - hull->m_Vertices.size() - 2u;
    if (triangles.size() != expected)
    {
        return false;
    }
    std::set<std::uint32_t> used;
    for (const TriangleVertices& triangle : triangles)
    {
        const DVec2& a = points[triangle[0]];
        const DVec2& b = points[triangle[1]];
        const DVec2& c = points[triangle[2]];
        if (Orient(a, b, c) <= 0)
        {
            return false;
        }
        for (const std::uint32_t v : vertices)
        {
            if (InCircle(a, b, c, points[v]) > 0)
            {
                return false;
            }
        }
        used.insert(triangle[0]);
        used.insert(triangle[1]);
        used.insert(triangle[2]);
    }
    return used.size() == vertices.size();
}

template<class TTriangulation>
std::vector<std::uint32_t> LiveVertices(const TTriangulation& triangulation)
{
    std::vector<std::uint32_t> result;
    for (std::uint32_t v = 0; v < triangulation.GetVertexSlotCount(); ++v)
    {
        if (triangulation.IsVertexAlive(VertexIndex{v}) == true)
        {
            result.push_back(v);
        }
    }
    return result;
}

std::vector<DVec2> UniquePoints(const std::vector<DVec2>& points)
{
    const auto normalized = NormalizePoints<double, 2>(points);
    return normalized->m_Points;
}

// ---------------------------------------------------------------------------------------------------------------------
// CG07: Triangle Connectivity
// ---------------------------------------------------------------------------------------------------------------------

void TestTriangleConnectivity()
{
    // 単位正方形を 2 三角形に分けた分割: 0(0,0) 1(1,0) 2(1,1) 3(0,1)。
    const std::vector<TriangleVertices> square = {{0, 1, 2}, {0, 2, 3}};
    auto built = TriangleConnectivity2D::Build(4, square);
    Check(built.HasValue() == true, "CG07 build square");
    if (built.HasValue() == true)
    {
        TriangleConnectivity2D& connectivity = *built;
        Check(connectivity.GetLiveTriangleCount() == 6u, "CG07 square has 2 real + 4 ghost triangles");
        Check(connectivity.GetLiveRealTriangleCount() == 2u, "CG07 square real triangle count");
        Check(ValidateTriangleConnectivity(connectivity).HasValue() == true, "CG07 square validates");
        // 相互隣接: 三角形 0 の辺 (2, 0)（頂点 1 の対辺）は三角形 1 と共有します。
        const TriangleIndex first{0};
        const TriangleIndex second{1};
        Check(connectivity.GetNeighbor(first, 1) == second, "CG07 shared edge neighbor");
        Check(connectivity.FindNeighbor(second, first) == 2, "CG07 shared edge back pointer");
        // 境界の辺は全てゴーストと隣接します。
        int ghostNeighbors = 0;
        for (int i = 0; i < 3; ++i)
        {
            ghostNeighbors += connectivity.IsGhost(connectivity.GetNeighbor(first, i)) == true ? 1 : 0;
        }
        Check(ghostNeighbors == 2, "CG07 boundary edges adjacent to ghosts");
        // 頂点の星は閉じています（頂点 0 は実三角形 2 + ゴースト 2）。
        const auto star = connectivity.CollectVertexStar(VertexIndex{0});
        Check(star.HasValue() == true && star->size() == 4u, "CG07 star of boundary vertex is closed");
        const auto infiniteStar = connectivity.CollectVertexStar(TriangleConnectivity2D::InfiniteVertex);
        Check(infiniteStar.HasValue() == true && infiniteStar->size() == 4u, "CG07 star of infinite vertex");

        // 局所編集: 三角形 0 の内部に頂点 4 を入れる（3 分割）。
        const std::array<TriangleIndex, 1> cavity = {first};
        const auto created = connectivity.ReplaceCavity(cavity, VertexIndex{4});
        Check(created.HasValue() == true && created->size() == 3u, "CG07 cavity split creates 3 triangles");
        Check(connectivity.GetLiveRealTriangleCount() == 4u, "CG07 cavity split real count");
        Check(ValidateTriangleConnectivity(connectivity).HasValue() == true, "CG07 cavity split validates");
        if (created.HasValue() == true)
        {
            for (const TriangleIndex t : *created)
            {
                Check(connectivity.GetVertex(t, 0) == VertexIndex{4}, "CG07 new triangles start with inserted vertex");
            }
        }

        // flip: 頂点 4 の対辺のうち三角形 1 と共有する辺 (2, 0) を反転します。
        TriangleIndex facing;
        for (const TriangleIndex t : *created)
        {
            if (connectivity.GetNeighbor(t, 0) == second)
            {
                facing = t;
            }
        }
        Check(facing.IsValid() == true, "CG07 find triangle facing neighbor");
        if (facing.IsValid() == true)
        {
            Check(connectivity.Flip(facing, 0).HasValue() == true, "CG07 flip");
            Check(ValidateTriangleConnectivity(connectivity).HasValue() == true, "CG07 flip validates");
            Check(connectivity.GetVertex(facing, 0) == VertexIndex{4} && connectivity.GetVertex(second, 0) == VertexIndex{4}, "CG07 flip keeps pivot at v0");
            Check(connectivity.FindVertex(facing, VertexIndex{3}) >= 0 && connectivity.FindVertex(second, VertexIndex{3}) >= 0, "CG07 flip creates diagonal 4-3");
        }

        // 円板でないキャビティ（離れた 2 三角形）は拒否され、構造は変わりません。
        const std::vector<TriangleIndex> live = connectivity.GetLiveTriangles();
        std::vector<TriangleIndex> realTriangles;
        for (const TriangleIndex t : live)
        {
            if (connectivity.IsGhost(t) == false)
            {
                realTriangles.push_back(t);
            }
        }
        const std::uint32_t before = connectivity.GetLiveTriangleCount();
        const std::array<TriangleIndex, 2> duplicate = {realTriangles[0], realTriangles[0]};
        Check(FailsWith(connectivity.ReplaceCavity(duplicate, VertexIndex{5}), GeometryStatus::InvalidHandle), "CG07 duplicate cavity triangle rejected");
        const std::array<TriangleIndex, 1> touching = {realTriangles[0]};
        Check(FailsWith(connectivity.ReplaceCavity(touching, connectivity.GetVertex(realTriangles[0], 0)), GeometryStatus::InvalidArgument), "CG07 cavity containing boundary vertex rejected");
        Check(connectivity.GetLiveTriangleCount() == before && ValidateTriangleConnectivity(connectivity).HasValue() == true, "CG07 rejected cavity leaves structure unchanged");

        // Quad-Edge 変換: 5 頂点、実三角形 4（正方形 + 内部 1 点）なので辺は 8 本、面は 4 + 外側 1 = 5。V - E + F = 2。
        const auto converted = ConvertToQuadEdge(connectivity);
        Check(converted.HasValue() == true, "CG07 convert to Quad-Edge");
        if (converted.HasValue() == true)
        {
            const QuadEdgeMesh& mesh = converted->m_Mesh;
            Check(mesh.GetLiveEdgeCount() == 8u, "CG07 Quad-Edge edge count");
            std::set<std::uint32_t> visited;
            int faceCount = 0;
            int triangleFaces = 0;
            for (const QuadEdgeRef edge : mesh.GetLiveEdges())
            {
                for (const QuadEdgeRef start : {edge, edge.Sym()})
                {
                    if (visited.contains(start.m_Value) == true)
                    {
                        continue;
                    }
                    ++faceCount;
                    int length = 0;
                    QuadEdgeRef e = start;
                    do
                    {
                        visited.insert(e.m_Value);
                        e = mesh.Lnext(e);
                        ++length;
                    } while (e != start && length < 100);
                    triangleFaces += length == 3 ? 1 : 0;
                }
            }
            Check(5 - 8 + faceCount == 2, "CG07 Quad-Edge Euler characteristic");
            Check(triangleFaces == 4, "CG07 Quad-Edge triangle faces");
            // 各実三角形の辺は左に自分の三角形番号を持ちます。
            bool isFaceDataConsistent = true;
            for (const TriangleIndex t : realTriangles)
            {
                const QuadEdgeRef e = converted->m_TriangleEdges[t.m_Value];
                isFaceDataConsistent = isFaceDataConsistent && e.IsValid() == true && mesh.GetLeft(e) == FaceIndex{t.m_Value} && mesh.GetOrigin(e) == connectivity.GetVertex(t, 0) && mesh.GetDestination(e) == connectivity.GetVertex(t, 1);
            }
            Check(isFaceDataConsistent == true, "CG07 Quad-Edge face data");
        }
    }

    // Build の失敗契約。
    const std::vector<TriangleVertices> outOfRange = {{0, 1, 5}};
    Check(FailsWithElement(TriangleConnectivity2D::Build(4, outOfRange), GeometryStatus::IndexOutOfRange, 0), "CG07 build index out of range");
    const std::vector<TriangleVertices> degenerate = {{0, 1, 1}};
    Check(FailsWith(TriangleConnectivity2D::Build(4, degenerate), GeometryStatus::DegenerateElement), "CG07 build degenerate triangle");
    const std::vector<TriangleVertices> flipped = {{0, 1, 2}, {0, 1, 3}};
    Check(FailsWith(TriangleConnectivity2D::Build(4, flipped), GeometryStatus::NonManifoldEdge), "CG07 build inconsistent orientation");
    // 蝶ネクタイ型（頂点 0 を共有する 2 三角形）は境界の頂点から出る境界辺が 2 本です。
    const std::vector<TriangleVertices> bowTie = {{0, 1, 2}, {0, 3, 4}};
    Check(FailsWithElement(TriangleConnectivity2D::Build(5, bowTie), GeometryStatus::NonManifoldVertex, 0), "CG07 build bow-tie vertex");
    const auto empty = TriangleConnectivity2D::Build(0, {});
    Check(empty.HasValue() == true && empty->GetLiveTriangleCount() == 0u, "CG07 build empty");
}

// ---------------------------------------------------------------------------------------------------------------------
// CG08 / CG09: Bowyer–Watson と Lawson flip
// ---------------------------------------------------------------------------------------------------------------------

void CheckBuiltTriangulation(const std::vector<DVec2>& points, const DelaunayBuildOptions& options, const char* name)
{
    const auto built = BuildDelaunayTriangulation2D<double>(points, options);
    Check(built.HasValue() == true, name);
    if (built.HasValue() == false)
    {
        return;
    }
    const auto& triangulation = built->m_Triangulation;
    const std::vector<DVec2> unique = UniquePoints(points);
    Check(triangulation.GetVertexCount() == unique.size(), name);
    Check(triangulation.Validate().HasValue() == true, name);
    Check(IsDelaunayByBruteForce(unique, LiveVertices(triangulation), triangulation.GetTriangles()) == true, name);
    Check(triangulation.GetStatistics().m_LinearScanFallbacks == 0u, name);
}

void TestIncrementalDelaunay()
{
    // 次元の遷移: 空 → 1 点 → 共線 → 三角形分割。
    DelaunayTriangulation2D<double> triangulation;
    Check(triangulation.GetDimension() == DelaunayDimension::Empty, "CG08 empty dimension");
    Check(FailsWith(triangulation.LocatePoint(DVec2{0.0, 0.0}), GeometryStatus::EmptyInput), "CG08 locate on empty");
    const auto first = triangulation.InsertPoint(DVec2{0.0, 0.0});
    Check(first.HasValue() == true && *first == VertexIndex{0} && triangulation.GetDimension() == DelaunayDimension::Point, "CG08 point dimension");
    for (int i = 1; i <= 4; ++i)
    {
        Check(triangulation.InsertPoint(DVec2{static_cast<double>(i), static_cast<double>(2 * i)}).HasValue() == true, "CG08 collinear insert");
    }
    Check(triangulation.GetDimension() == DelaunayDimension::Collinear && triangulation.GetTriangles().empty() == true, "CG08 collinear has no triangles");
    Check(triangulation.Validate().HasValue() == true, "CG08 collinear validates");
    const auto hullCollinear = triangulation.GetHullVertices();
    Check(hullCollinear.size() == 2u && hullCollinear[0] == 0u && hullCollinear[1] == 4u, "CG08 collinear hull endpoints");
    Check(FailsWithElement(triangulation.InsertPoint(DVec2{2.0, 4.0}), GeometryStatus::DuplicateElement, 2), "CG08 duplicate in collinear state");
    Check(triangulation.GetVertexSlotCount() == 5u, "CG08 failed insert does not consume vertex index");
    Check(triangulation.InsertPoint(DVec2{3.0, 0.0}).HasValue() == true, "CG08 first non-collinear point");
    Check(triangulation.GetDimension() == DelaunayDimension::Triangulated && triangulation.GetTriangles().size() == 4u, "CG08 fan over collinear points");
    Check(triangulation.Validate().HasValue() == true, "CG08 fan validates");
    // 凸包の外、凸包の辺の延長上、凸包の辺上、内部、既存頂点。
    Check(triangulation.InsertPoint(DVec2{-1.0, -2.0}).HasValue() == true, "CG08 insert on hull edge extension");
    Check(triangulation.InsertPoint(DVec2{10.0, 10.0}).HasValue() == true, "CG08 insert outside hull");
    Check(triangulation.InsertPoint(DVec2{1.5, 0.0}).HasValue() == true, "CG08 insert on hull edge");
    Check(triangulation.InsertPoint(DVec2{2.0, 2.0}).HasValue() == true, "CG08 insert inside");
    Check(FailsWithElement(triangulation.InsertPoint(DVec2{10.0, 10.0}), GeometryStatus::DuplicateElement, 7), "CG08 duplicate vertex");
    Check(FailsWith(triangulation.InsertPoint(DVec2{std::numeric_limits<double>::quiet_NaN(), 0.0}), GeometryStatus::NonFiniteInput), "CG08 NaN rejected");
    Check(FailsWith(triangulation.InsertPoint(DVec2{std::numeric_limits<double>::infinity(), 0.0}), GeometryStatus::NonFiniteInput), "CG08 infinity rejected");
    Check(triangulation.Validate().HasValue() == true, "CG08 mixed inserts validate");
    {
        std::vector<DVec2> points;
        for (std::uint32_t v = 0; v < triangulation.GetVertexSlotCount(); ++v)
        {
            points.push_back(triangulation.GetPoint(VertexIndex{v}));
        }
        Check(IsDelaunayByBruteForce(points, LiveVertices(triangulation), triangulation.GetTriangles()) == true, "CG08 mixed inserts are Delaunay");
    }
    // 点位置探索: 内部の点は閉三角形に含まれ、凸包の外の点はゴーストになります。
    const auto inside = triangulation.LocatePoint(DVec2{2.0, 1.0});
    Check(inside.HasValue() == true && triangulation.GetConnectivity().IsGhost(*inside) == false, "CG08 locate inside");
    const auto outside = triangulation.LocatePoint(DVec2{-100.0, 50.0});
    Check(outside.HasValue() == true && triangulation.GetConnectivity().IsGhost(*outside) == true, "CG08 locate outside");

    // 凸包（ゴーストからたどる）は ConvexHull2D（共線点を含む）と同じ点集合・同じ巡回順です。
    {
        std::vector<DVec2> points;
        for (std::uint32_t v = 0; v < triangulation.GetVertexSlotCount(); ++v)
        {
            points.push_back(triangulation.GetPoint(VertexIndex{v}));
        }
        const auto expected = ComputeConvexHull2D<double>(points, ConvexHull2DOptions{true});
        std::vector<std::uint32_t> hull = triangulation.GetHullVertices();
        const auto minimum = std::find(hull.begin(), hull.end(), expected->m_Vertices.front());
        if (minimum != hull.end())
        {
            std::rotate(hull.begin(), minimum, hull.end());
        }
        Check(hull == expected->m_Vertices, "CG08 hull from ghosts matches convex hull");
    }

    const std::array<Distribution, 5> distributions = {Distribution::Uniform, Distribution::Circle, Distribution::IntegerGrid, Distribution::Cluster, Distribution::NearDegenerate};
    const std::array<DelaunayInsertionMethod, 2> methods = {DelaunayInsertionMethod::BowyerWatson, DelaunayInsertionMethod::LawsonFlip};
    const std::array<DelaunayInsertionOrder, 3> orders = {DelaunayInsertionOrder::Input, DelaunayInsertionOrder::Random, DelaunayInsertionOrder::SpatialBrio};
    std::mt19937_64 random(20261212);
    for (const Distribution distribution : distributions)
    {
        const std::vector<DVec2> points = MakePoints(distribution, 300, random);
        for (const DelaunayInsertionMethod method : methods)
        {
            for (const DelaunayInsertionOrder order : orders)
            {
                CheckBuiltTriangulation(points, DelaunayBuildOptions{method, order, 7}, "CG08/09 build distribution x method x order");
            }
        }
    }
    CheckBuiltTriangulation(MakeGrid(12), DelaunayBuildOptions{DelaunayInsertionMethod::BowyerWatson, DelaunayInsertionOrder::Input, 0}, "CG08 grid input order");
    CheckBuiltTriangulation(MakeGrid(12), DelaunayBuildOptions{DelaunayInsertionMethod::LawsonFlip, DelaunayInsertionOrder::SpatialBrio, 3}, "CG09 grid brio");

    // 極端な座標: 積がオーバーフロー・アンダーフローする範囲（述語は大整数段で厳密に評価されます）。
    for (const double scale : {1e-300, 1e-150, 1e150, 1e300})
    {
        std::vector<DVec2> scaled;
        for (const DVec2& point : MakePoints(Distribution::Uniform, 60, random))
        {
            scaled.push_back(DVec2{point[0] * scale, point[1] * scale});
        }
        CheckBuiltTriangulation(scaled, DelaunayBuildOptions{}, "CG08 extreme scale");
        CheckBuiltTriangulation(scaled, DelaunayBuildOptions{DelaunayInsertionMethod::LawsonFlip, DelaunayInsertionOrder::Random, 1}, "CG09 extreme scale");
    }

    // 一般位置の入力では Delaunay 三角形分割は一意です。方式・順序・平行移動（整数の平行移動は誤差なし）に依存しません。
    {
        std::vector<DVec2> points;
        std::uniform_int_distribution<int> coordinate(-1000000, 1000000);
        for (int i = 0; i < 400; ++i)
        {
            points.push_back(DVec2{coordinate(random) / 1024.0, coordinate(random) / 1024.0});
        }
        const auto reference = BuildDelaunayTriangulation2D<double>(points, DelaunayBuildOptions{DelaunayInsertionMethod::BowyerWatson, DelaunayInsertionOrder::Input, 0});
        const auto canonical = Canonicalize(reference->m_Triangulation.GetTriangles());
        bool hasCocircular = false;
        for (const TriangleVertices& triangle : canonical)
        {
            for (std::uint32_t v = 0; v < points.size() && hasCocircular == false; ++v)
            {
                if (v != triangle[0] && v != triangle[1] && v != triangle[2])
                {
                    hasCocircular = InCircle(points[triangle[0]], points[triangle[1]], points[triangle[2]], points[v]) == 0;
                }
            }
        }
        Check(hasCocircular == false, "CG08 random input is in general position");
        for (const DelaunayInsertionMethod method : methods)
        {
            for (const DelaunayInsertionOrder order : orders)
            {
                const auto other = BuildDelaunayTriangulation2D<double>(points, DelaunayBuildOptions{method, order, 11});
                Check(Canonicalize(other->m_Triangulation.GetTriangles()) == canonical, "CG08/09 unique triangulation independent of method and order");
            }
        }
        std::vector<DVec2> translated;
        for (const DVec2& point : points)
        {
            translated.push_back(DVec2{point[0] + 4096.0, point[1] - 2048.0});
        }
        const auto shifted = BuildDelaunayTriangulation2D<double>(translated, DelaunayBuildOptions{});
        Check(Canonicalize(shifted->m_Triangulation.GetTriangles()) == canonical, "CG08 translation invariance");
    }

    // 重複点と非有限値。
    {
        const std::vector<DVec2> points = {DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{0.0, 1.0}, DVec2{1.0, 0.0}, DVec2{0.0, 0.0}};
        const auto built = BuildDelaunayTriangulation2D<double>(points);
        Check(built.HasValue() == true && built->m_Completeness == Completeness::Partial && built->m_DuplicateCount == 2u, "CG08 duplicates are merged");
        Check(built.HasValue() == true && built->m_InputToVertex[3] == VertexIndex{1} && built->m_InputToVertex[4] == VertexIndex{0}, "CG08 duplicate mapping");
        Check(built.HasValue() == true && built->m_Triangulation.GetTriangles().size() == 1u, "CG08 duplicates triangle count");
        const std::vector<DVec2> invalid = {DVec2{0.0, 0.0}, DVec2{std::numeric_limits<double>::quiet_NaN(), 1.0}};
        Check(FailsWithElement(BuildDelaunayTriangulation2D<double>(invalid), GeometryStatus::NonFiniteInput, 1), "CG08 build rejects NaN");
        const auto empty = BuildDelaunayTriangulation2D<double>(std::span<const DVec2>{});
        Check(empty.HasValue() == true && empty->m_Triangulation.GetDimension() == DelaunayDimension::Empty, "CG08 build empty");
    }

    // float 入力（double へ誤差なく変換されるため、符号は厳密）。
    {
        std::vector<Vec2> points;
        for (int i = 0; i < 100; ++i)
        {
            points.push_back(Vec2{static_cast<float>(i % 10) * 0.1f, static_cast<float>(i / 10) * 0.1f});
        }
        const auto built = BuildDelaunayTriangulation2D<float>(points);
        Check(built.HasValue() == true && built->m_Triangulation.Validate().HasValue() == true, "CG08 float grid validates");
    }

    // 挿入順序は点の添字の並べ替えです（同じ seed なら同じ順序）。
    {
        const std::vector<DVec2> points = MakePoints(Distribution::Uniform, 1000, random);
        for (const DelaunayInsertionOrder order : orders)
        {
            std::vector<std::uint32_t> sequence = ComputeDelaunayInsertionOrder<double>(points, order, 5);
            Check(sequence == ComputeDelaunayInsertionOrder<double>(points, order, 5), "CG11 insertion order deterministic");
            std::sort(sequence.begin(), sequence.end());
            bool isPermutation = sequence.size() == points.size();
            for (std::uint32_t i = 0; i < sequence.size() && isPermutation == true; ++i)
            {
                isPermutation = sequence[i] == i;
            }
            Check(isPermutation == true, "CG11 insertion order is a permutation");
        }
    }
}

void TestConstrainedLawson()
{
    // 正方形 0(0,0) 1(2,0) 2(2,2) 3(0,2) の対角線を制約にしてから、反対側の対角線を Delaunay にする点を加えます。
    DelaunayTriangulation2D<double> triangulation(DelaunayInsertionMethod::LawsonFlip);
    (void)triangulation.InsertPoint(DVec2{0.0, 0.0});
    (void)triangulation.InsertPoint(DVec2{2.0, 0.0});
    (void)triangulation.InsertPoint(DVec2{2.0, 2.0});
    (void)triangulation.InsertPoint(DVec2{0.0, 2.0});
    // 4 点は共円なので、どちらの対角線になるかは挿入順に依存します。存在する方に制約を付けます。
    const bool hasDiagonal02 = triangulation.SetEdgeConstrained(VertexIndex{0}, VertexIndex{2}, true).HasValue();
    VertexIndex a{0};
    VertexIndex b{2};
    if (hasDiagonal02 == false)
    {
        Check(triangulation.SetEdgeConstrained(VertexIndex{1}, VertexIndex{3}, true).HasValue() == true, "CG09 constrain existing diagonal");
        a = VertexIndex{1};
        b = VertexIndex{3};
    }
    Check(FailsWith(triangulation.SetEdgeConstrained(VertexIndex{0}, VertexIndex{0}, true), GeometryStatus::InvalidArgument), "CG09 constrain degenerate edge");
    Check(FailsWith(triangulation.SetEdgeConstrained(VertexIndex{0}, VertexIndex{9}, true), GeometryStatus::InvalidHandle), "CG09 constrain dead vertex");
    // 制約のない対角線は存在しないため印を付けられません。
    const VertexIndex otherA = a == VertexIndex{0} ? VertexIndex{1} : VertexIndex{0};
    const VertexIndex otherB = a == VertexIndex{0} ? VertexIndex{3} : VertexIndex{2};
    Check(FailsWith(triangulation.SetEdgeConstrained(otherA, otherB, true), GeometryStatus::InvalidArgument), "CG09 constrain missing edge");
    // 制約辺の外接円の内側で、制約辺を壊すと Delaunay になる位置に点を入れます。
    const DVec2 pull = a == VertexIndex{0} ? DVec2{2.0, -0.5} : DVec2{-0.5, -0.5};
    const auto inserted = triangulation.InsertPoint(pull);
    Check(inserted.HasValue() == true, "CG09 insert near constrained edge");
    Check(triangulation.IsEdgeConstrained(a, b) == true, "CG09 constrained edge kept");
    bool hasEdge = false;
    for (const TriangleVertices& triangle : triangulation.GetTriangles())
    {
        const bool hasA = triangle[0] == a.m_Value || triangle[1] == a.m_Value || triangle[2] == a.m_Value;
        const bool hasB = triangle[0] == b.m_Value || triangle[1] == b.m_Value || triangle[2] == b.m_Value;
        hasEdge = hasEdge || (hasA == true && hasB == true);
    }
    Check(hasEdge == true, "CG09 constrained edge survives Lawson insertion");
    Check(triangulation.Validate().HasValue() == true, "CG09 locally Delaunay except constrained edge");
    // 制約辺の内部の点: 部分辺に印を引き継ぎます。
    const auto middle = triangulation.InsertPoint(DVec2{(triangulation.GetPoint(a)[0] + triangulation.GetPoint(b)[0]) * 0.5, (triangulation.GetPoint(a)[1] + triangulation.GetPoint(b)[1]) * 0.5});
    Check(middle.HasValue() == true && triangulation.IsEdgeConstrained(a, *middle) == true && triangulation.IsEdgeConstrained(*middle, b) == true && triangulation.IsEdgeConstrained(a, b) == false, "CG09 split constrained edge");
    Check(triangulation.Validate().HasValue() == true, "CG09 split constrained edge validates");
    // 制約辺の端点は削除・移動できません（削除は別契約）。
    Check(FailsWith(triangulation.RemoveVertex(a), GeometryStatus::InvalidArgument), "CG09 remove constrained endpoint rejected");
    Check(FailsWith(triangulation.MoveVertex(a, DVec2{5.0, 5.0}), GeometryStatus::InvalidArgument), "CG09 move constrained endpoint rejected");
    // 印を外せば、Lawson flip で全体が Delaunay に戻せます（削除で局所再構築）。
    Check(triangulation.SetEdgeConstrained(a, *middle, false).HasValue() == true && triangulation.SetEdgeConstrained(*middle, b, false).HasValue() == true, "CG09 unconstrain");
    Check(triangulation.RemoveVertex(*middle).HasValue() == true, "CG09 remove after unconstrain");
    Check(triangulation.Validate().HasValue() == true, "CG09 Delaunay restored after unconstrain");
}

// ---------------------------------------------------------------------------------------------------------------------
// CG10: Divide and Conquer
// ---------------------------------------------------------------------------------------------------------------------

void CheckDivideConquer(const std::vector<DVec2>& points, const char* name)
{
    const auto result = ComputeDelaunayDivideConquer2D<double>(points);
    Check(result.HasValue() == true, name);
    if (result.HasValue() == false)
    {
        return;
    }
    const std::vector<DVec2> unique = UniquePoints(points);
    std::vector<std::uint32_t> vertices(unique.size());
    for (std::uint32_t i = 0; i < vertices.size(); ++i)
    {
        vertices[i] = i;
    }
    Check(IsDelaunayByBruteForce(unique, vertices, result->m_Triangles) == true, name);
    // CG08 と同じ不変条件: 三角形数は点集合だけで決まります（辺の集合の一致は退化時には強制しません）。
    const auto incremental = BuildDelaunayTriangulation2D<double>(points);
    Check(incremental->m_Triangulation.GetTriangles().size() == result->m_Triangles.size(), name);
}

void TestDivideConquer()
{
    // 小さな入力: 0, 1, 2, 3 点（反時計回り・時計回り・共線）。
    Check(ComputeDelaunayDivideConquer2D<double>(std::span<const DVec2>{}).HasValue() == true, "CG10 empty");
    const std::vector<DVec2> one = {DVec2{1.0, 2.0}};
    const auto single = ComputeDelaunayDivideConquer2D<double>(one);
    Check(single.HasValue() == true && single->m_Mesh.GetLiveEdgeCount() == 0u && single->m_HullEdge.IsValid() == false, "CG10 single point");
    const std::vector<DVec2> two = {DVec2{1.0, 2.0}, DVec2{0.0, 0.0}};
    const auto pair = ComputeDelaunayDivideConquer2D<double>(two);
    Check(pair.HasValue() == true && pair->m_Mesh.GetLiveEdgeCount() == 1u && pair->m_Triangles.empty() == true, "CG10 two points");
    Check(pair.HasValue() == true && pair->m_Mesh.GetOrigin(pair->m_HullEdge) == VertexIndex{1}, "CG10 hull edge starts at lexicographic minimum");
    for (const auto& triple : {std::vector<DVec2>{DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{0.0, 1.0}}, std::vector<DVec2>{DVec2{0.0, 0.0}, DVec2{1.0, 1.0}, DVec2{2.0, 0.0}}})
    {
        const auto result = ComputeDelaunayDivideConquer2D<double>(triple);
        Check(result.HasValue() == true && result->m_Mesh.GetLiveEdgeCount() == 3u && result->m_Triangles.size() == 1u, "CG10 three points ccw/cw");
    }
    const std::vector<DVec2> collinear = {DVec2{0.0, 0.0}, DVec2{3.0, 3.0}, DVec2{1.0, 1.0}, DVec2{2.0, 2.0}, DVec2{-1.0, -1.0}};
    const auto line = ComputeDelaunayDivideConquer2D<double>(collinear);
    Check(line.HasValue() == true && line->m_Mesh.GetLiveEdgeCount() == 4u && line->m_Triangles.empty() == true, "CG10 collinear points form a path");
    const std::vector<DVec2> duplicates = {DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{0.0, 0.0}, DVec2{0.0, 1.0}};
    const auto merged = ComputeDelaunayDivideConquer2D<double>(duplicates);
    Check(merged.HasValue() == true && merged->m_Completeness == Completeness::Partial && merged->m_DuplicateCount == 1u && merged->m_Triangles.size() == 1u, "CG10 duplicates merged");
    const std::vector<DVec2> invalid = {DVec2{0.0, 0.0}, DVec2{1.0, std::numeric_limits<double>::infinity()}};
    Check(FailsWithElement(ComputeDelaunayDivideConquer2D<double>(invalid), GeometryStatus::NonFiniteInput, 1), "CG10 rejects infinity");

    std::mt19937_64 random(1985);
    const std::array<Distribution, 5> distributions = {Distribution::Uniform, Distribution::Circle, Distribution::IntegerGrid, Distribution::Cluster, Distribution::NearDegenerate};
    for (const Distribution distribution : distributions)
    {
        for (const std::size_t count : {4u, 5u, 7u, 16u, 300u})
        {
            CheckDivideConquer(MakePoints(distribution, count, random), "CG10 distribution");
        }
    }
    CheckDivideConquer(MakeGrid(15), "CG10 grid");

    // 一般位置では CG08 と同じ三角形の集合です（頂点番号は同じ規則で振られます）。
    {
        std::vector<DVec2> points;
        std::uniform_int_distribution<int> coordinate(-1000000, 1000000);
        for (int i = 0; i < 500; ++i)
        {
            points.push_back(DVec2{coordinate(random) / 1024.0, coordinate(random) / 1024.0});
        }
        const auto divided = ComputeDelaunayDivideConquer2D<double>(points);
        const auto incremental = BuildDelaunayTriangulation2D<double>(points);
        Check(Canonicalize(divided->m_Triangles) == Canonicalize(incremental->m_Triangulation.GetTriangles()), "CG10 matches Bowyer-Watson in general position");
        // Quad-Edge の位相: V - E + F = 2（F は三角形 + 外側の面）。
        const std::size_t vertexCount = points.size();
        const std::size_t edgeCount = divided->m_Mesh.GetLiveEdgeCount();
        Check(vertexCount + divided->m_Triangles.size() + 1u == edgeCount + 2u, "CG10 Euler characteristic");
        // 凸包の辺 le の左が内側: le.Lnext をたどる輪は三角形です。
        const QuadEdgeRef le = divided->m_HullEdge;
        Check(divided->m_Mesh.Lnext(divided->m_Mesh.Lnext(divided->m_Mesh.Lnext(le))) == le, "CG10 hull edge has triangle on its left");
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// CG11: Dynamic Delaunay（削除・移動、全再構築との比較）
// ---------------------------------------------------------------------------------------------------------------------

std::vector<DVec2> CollectPoints(const DelaunayTriangulation2D<double>& triangulation)
{
    std::vector<DVec2> points;
    for (std::uint32_t v = 0; v < triangulation.GetVertexSlotCount(); ++v)
    {
        points.push_back(triangulation.GetPoint(VertexIndex{v}));
    }
    return points;
}

void TestDynamicDelaunay()
{
    std::mt19937_64 random(4242);
    const std::array<DelaunayInsertionMethod, 2> methods = {DelaunayInsertionMethod::BowyerWatson, DelaunayInsertionMethod::LawsonFlip};
    const std::array<Distribution, 4> distributions = {Distribution::Uniform, Distribution::IntegerGrid, Distribution::Circle, Distribution::NearDegenerate};
    for (const DelaunayInsertionMethod method : methods)
    {
        for (const Distribution distribution : distributions)
        {
            const std::vector<DVec2> points = MakePoints(distribution, 250, random);
            auto built = BuildDelaunayTriangulation2D<double>(points, DelaunayBuildOptions{method, DelaunayInsertionOrder::SpatialBrio, 9});
            auto& triangulation = built->m_Triangulation;
            // 半分を削除（凸包上の頂点を含む）。途中でも毎回不変条件を確認します。
            std::vector<std::uint32_t> order = LiveVertices(triangulation);
            std::shuffle(order.begin(), order.end(), random);
            bool isAlwaysValid = true;
            for (std::size_t i = 0; i < order.size() / 2u; ++i)
            {
                isAlwaysValid = isAlwaysValid && triangulation.RemoveVertex(VertexIndex{order[i]}).HasValue() == true;
                isAlwaysValid = isAlwaysValid && triangulation.Validate().HasValue() == true;
            }
            Check(isAlwaysValid == true, "CG11 remove keeps invariants");
            const std::vector<DVec2> all = CollectPoints(triangulation);
            Check(IsDelaunayByBruteForce(all, LiveVertices(triangulation), triangulation.GetTriangles()) == true, "CG11 remove result is Delaunay");
            Check(triangulation.GetStatistics().m_RebuildFallbacks == 0u, "CG11 remove without rebuild fallback");
            // 移動: ランダムな位置へ移動し、不変条件と Delaunay 性を確認します。
            std::uniform_real_distribution<double> uniform(-1.5, 1.5);
            bool isMoveValid = true;
            const std::vector<std::uint32_t> live = LiveVertices(triangulation);
            for (std::size_t i = 0; i < 40u && i < live.size(); ++i)
            {
                const auto moved = triangulation.MoveVertex(VertexIndex{live[i]}, DVec2{uniform(random), uniform(random)});
                isMoveValid = isMoveValid && moved.HasValue() == true && triangulation.IsVertexAlive(VertexIndex{live[i]}) == true;
                isMoveValid = isMoveValid && triangulation.Validate().HasValue() == true;
            }
            Check(isMoveValid == true, "CG11 move keeps invariants");
            Check(IsDelaunayByBruteForce(CollectPoints(triangulation), LiveVertices(triangulation), triangulation.GetTriangles()) == true, "CG11 move result is Delaunay");
        }
    }

    // 全再構築との比較（一般位置では Delaunay 三角形分割が一意なので、三角形の集合が一致します）。
    {
        std::vector<DVec2> points;
        std::uniform_int_distribution<int> coordinate(-1000000, 1000000);
        for (int i = 0; i < 400; ++i)
        {
            points.push_back(DVec2{coordinate(random) / 1024.0, coordinate(random) / 1024.0});
        }
        auto built = BuildDelaunayTriangulation2D<double>(points);
        auto& triangulation = built->m_Triangulation;
        for (std::uint32_t v = 0; v < 400; v += 3)
        {
            (void)triangulation.RemoveVertex(VertexIndex{v});
        }
        for (std::uint32_t v = 1; v < 400; v += 7)
        {
            (void)triangulation.MoveVertex(VertexIndex{v}, DVec2{coordinate(random) / 1024.0, coordinate(random) / 1024.0});
        }
        const std::vector<std::uint32_t> live = LiveVertices(triangulation);
        std::vector<DVec2> remaining;
        for (const std::uint32_t v : live)
        {
            remaining.push_back(triangulation.GetPoint(VertexIndex{v}));
        }
        const auto rebuilt = BuildDelaunayTriangulation2D<double>(remaining);
        std::vector<TriangleVertices> mapped;
        for (const TriangleVertices& triangle : rebuilt->m_Triangulation.GetTriangles())
        {
            mapped.push_back(TriangleVertices{live[rebuilt->m_VertexToInput[triangle[0]]], live[rebuilt->m_VertexToInput[triangle[1]]], live[rebuilt->m_VertexToInput[triangle[2]]]});
        }
        Check(Canonicalize(triangulation.GetTriangles()) == Canonicalize(mapped), "CG11 dynamic result equals full rebuild");
    }

    // 退化への遷移: 削除で共線・1 点・空へ戻り、再び三角形分割へ戻れること。
    {
        DelaunayTriangulation2D<double> triangulation;
        const VertexIndex a = *triangulation.InsertPoint(DVec2{0.0, 0.0});
        const VertexIndex b = *triangulation.InsertPoint(DVec2{1.0, 0.0});
        const VertexIndex c = *triangulation.InsertPoint(DVec2{2.0, 0.0});
        const VertexIndex d = *triangulation.InsertPoint(DVec2{1.0, 1.0});
        Check(triangulation.GetDimension() == DelaunayDimension::Triangulated, "CG11 triangulated before removal");
        Check(triangulation.RemoveVertex(d).HasValue() == true && triangulation.GetDimension() == DelaunayDimension::Collinear, "CG11 removal back to collinear");
        Check(triangulation.Validate().HasValue() == true, "CG11 collinear after removal validates");
        Check(FailsWith(triangulation.RemoveVertex(d), GeometryStatus::InvalidHandle), "CG11 remove dead vertex");
        Check(triangulation.MoveVertex(b, DVec2{1.0, -1.0}).HasValue() == true && triangulation.GetDimension() == DelaunayDimension::Triangulated, "CG11 move out of line triangulates");
        Check(FailsWithElement(triangulation.MoveVertex(b, DVec2{0.0, 0.0}), GeometryStatus::DuplicateElement, a.m_Value), "CG11 move onto existing vertex rejected");
        Check(triangulation.GetPoint(b)[1] == -1.0 && triangulation.Validate().HasValue() == true, "CG11 rejected move leaves state unchanged");
        Check(triangulation.RemoveVertex(a).HasValue() == true && triangulation.RemoveVertex(c).HasValue() == true && triangulation.GetDimension() == DelaunayDimension::Point, "CG11 removal to single point");
        Check(triangulation.RemoveVertex(b).HasValue() == true && triangulation.GetDimension() == DelaunayDimension::Empty, "CG11 removal to empty");
        Check(triangulation.Validate().HasValue() == true && triangulation.GetVertexSlotCount() == 4u, "CG11 vertex indices are not reused");
    }

    // 格子（共円の多い配置）での削除: 内部頂点の穴は正方形状になり、耳の切り取りと Lawson flip で埋めます。
    {
        auto built = BuildDelaunayTriangulation2D<double>(MakeGrid(10));
        auto& triangulation = built->m_Triangulation;
        bool isValid = true;
        for (std::uint32_t v = 0; v < 100; v += 2)
        {
            isValid = isValid && triangulation.RemoveVertex(VertexIndex{v}).HasValue() == true && triangulation.Validate().HasValue() == true;
        }
        Check(isValid == true, "CG11 grid removal keeps invariants");
        Check(IsDelaunayByBruteForce(CollectPoints(triangulation), LiveVertices(triangulation), triangulation.GetTriangles()) == true, "CG11 grid removal is Delaunay");
        Check(triangulation.GetStatistics().m_RebuildFallbacks == 0u, "CG11 grid removal without rebuild fallback");
    }
}
}

int main()
{
    TestTriangleConnectivity();
    TestIncrementalDelaunay();
    TestConstrainedLawson();
    TestDivideConquer();
    TestDynamicDelaunay();
    if (g_FailureCount != 0)
    {
        std::printf("%d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("GeometryDelaunay tests passed\n");
    return 0;
}
