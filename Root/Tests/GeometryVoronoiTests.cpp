// Computational Geometry ロードマップ Stage 3（CG12–CG15）のテストです。
// ビルド: Raven/Geometry/Core/*.cpp、Raven/Geometry/Topology/*.cpp、Raven/Geometry/Delaunay/*.cpp、Raven/Geometry/Voronoi/*.cpp、
// Raven/Math/Precision/RobustPredicate.cpp を一緒にリンクします。
// Voronoi の座標は構成値（近似）なので、座標・面積の比較には相対許容誤差を使います。位相（隣接・統合）は厳密に比較します。
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
#include "Raven/Geometry/Voronoi/BoundedVoronoi2D.h"
#include "Raven/Geometry/Voronoi/FortuneVoronoi2D.h"
#include "Raven/Geometry/Voronoi/VoronoiDiagram2D.h"
#include "Raven/Geometry/Voronoi/VoronoiQueries2D.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numbers>
#include <random>
#include <set>
#include <utility>
#include <vector>
using namespace Raven::geometry;
using Raven::math::DVec2;

namespace
{
int g_FailureCount = 0;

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

bool Near(double a, double b, double tolerance)
{
    return std::abs(a - b) <= tolerance * std::max(1.0, std::max(std::abs(a), std::abs(b)));
}

double Distance(const DVec2& a, const DVec2& b)
{
    return std::hypot(a[0] - b[0], a[1] - b[1]);
}

// 一般位置になりやすい入力（2^-10 刻みの整数座標）です。
std::vector<DVec2> MakeGeneralPosition(std::size_t count, std::mt19937_64& random)
{
    std::uniform_int_distribution<int> coordinate(-1000000, 1000000);
    std::vector<DVec2> points;
    for (std::size_t i = 0; i < count; ++i)
    {
        points.push_back(DVec2{coordinate(random) / 1048576.0, coordinate(random) / 1048576.0});
    }
    return points;
}

std::vector<DVec2> MakeGrid(int size, double spacing)
{
    std::vector<DVec2> points;
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            points.push_back(DVec2{x * spacing, y * spacing});
        }
    }
    return points;
}

std::vector<DVec2> MakeCircle(std::size_t count)
{
    std::vector<DVec2> points;
    for (std::size_t i = 0; i < count; ++i)
    {
        const double angle = 2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(count);
        points.push_back(DVec2{std::cos(angle), std::sin(angle)});
    }
    return points;
}

// x² + y² = 25 を満たす整数点 12 個（厳密に共円）です。
const std::vector<DVec2> g_ExactCircle = {DVec2{5.0, 0.0}, DVec2{4.0, 3.0}, DVec2{3.0, 4.0}, DVec2{0.0, 5.0}, DVec2{-3.0, 4.0}, DVec2{-4.0, 3.0}, DVec2{-5.0, 0.0}, DVec2{-4.0, -3.0}, DVec2{-3.0, -4.0}, DVec2{0.0, -5.0}, DVec2{3.0, -4.0}, DVec2{4.0, -3.0}};

const std::vector<DVec2> g_Region = {DVec2{-2.0, -2.0}, DVec2{2.0, -2.0}, DVec2{2.0, 2.0}, DVec2{-2.0, 2.0}};

std::set<std::pair<std::uint32_t, std::uint32_t>> DelaunayEdges(const DelaunayTriangulation2D<double>& triangulation)
{
    std::set<std::pair<std::uint32_t, std::uint32_t>> edges;
    for (const TriangleVertices& triangle : triangulation.GetTriangles())
    {
        for (int i = 0; i < 3; ++i)
        {
            const std::uint32_t a = triangle[static_cast<std::size_t>(i)];
            const std::uint32_t b = triangle[static_cast<std::size_t>((i + 1) % 3)];
            edges.insert({std::min(a, b), std::max(a, b)});
        }
    }
    return edges;
}

// 凸多角形（反時計回り）に点が含まれるか（margin だけ内側に余裕を持たせる）。
bool IsInsideConvex(const std::vector<DVec2>& polygon, const DVec2& point, double margin)
{
    if (polygon.size() < 3u)
    {
        return false;
    }
    for (std::size_t i = 0; i < polygon.size(); ++i)
    {
        const DVec2& a = polygon[i];
        const DVec2& b = polygon[(i + 1u) % polygon.size()];
        const double cross = (b[0] - a[0]) * (point[1] - a[1]) - (b[1] - a[1]) * (point[0] - a[0]);
        if (cross < -margin * Distance(a, b))
        {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// CG12: Delaunay Dual
// ---------------------------------------------------------------------------------------------------------------------

void TestDelaunayDual()
{
    std::mt19937_64 random(12);
    const std::vector<DVec2> points = MakeGeneralPosition(300, random);
    const auto built = BuildDelaunayTriangulation2D<double>(points);
    const auto& triangulation = built->m_Triangulation;
    const auto diagram = BuildVoronoiDiagram2D(triangulation);
    Check(diagram.HasValue() == true, "CG12 build diagram");
    if (diagram.HasValue() == false)
    {
        return;
    }
    const std::vector<TriangleVertices> triangles = triangulation.GetTriangles();
    const std::size_t hullCount = triangulation.GetHullVertices().size();
    Check(diagram->m_MergedTriangleCount == 0u && diagram->m_Vertices.size() == triangles.size(), "CG12 one vertex per triangle in general position");
    // Delaunay 辺数 3n - 3 - h と双対辺数が一致し、ray は凸包の辺数 h と一致します。
    std::size_t rayCount = 0;
    for (const VoronoiEdge2D& edge : diagram->m_Edges)
    {
        rayCount += edge.m_Kind == VoronoiEdgeKind::Ray ? 1u : 0u;
    }
    Check(diagram->m_Edges.size() == 3u * points.size() - 3u - hullCount, "CG12 dual edge count");
    Check(rayCount == hullCount, "CG12 ray count equals hull edges");
    // 双対の隣接: 双対辺の site の組は Delaunay 辺の集合と一致します。
    std::set<std::pair<std::uint32_t, std::uint32_t>> dualPairs;
    for (const VoronoiEdge2D& edge : diagram->m_Edges)
    {
        dualPairs.insert({edge.m_SiteA, edge.m_SiteB});
    }
    Check(dualPairs == DelaunayEdges(triangulation), "CG12 dual adjacency equals Delaunay edges");
    // 等距離性: 線分の両端は 2 site から等距離、ray は 2 site の垂直二等分線の方向で凸包の外向きです。
    bool isEquidistant = true;
    bool isRayDirectionValid = true;
    for (const VoronoiEdge2D& edge : diagram->m_Edges)
    {
        const DVec2& a = points[edge.m_SiteA];
        const DVec2& b = points[edge.m_SiteB];
        for (const std::uint32_t vertex : {edge.m_VertexA, edge.m_VertexB})
        {
            if (vertex == VoronoiEdge2D::NoVertex)
            {
                continue;
            }
            const DVec2& position = diagram->m_Vertices[vertex];
            isEquidistant = isEquidistant && Near(Distance(position, a), Distance(position, b), 1e-9);
        }
        if (edge.m_Kind == VoronoiEdgeKind::Ray)
        {
            const double dot = edge.m_Direction[0] * (b[0] - a[0]) + edge.m_Direction[1] * (b[1] - a[1]);
            isRayDirectionValid = isRayDirectionValid && std::abs(dot) <= 1e-12 * (std::hypot(edge.m_Direction[0], edge.m_Direction[1]) * Distance(a, b));
            // ray 上を遠くへ進んだ点は、他のすべての site より a, b に近くなければなりません（凸包の外向き）。
            const DVec2& start = diagram->m_Vertices[edge.m_VertexA];
            const double length = std::hypot(edge.m_Direction[0], edge.m_Direction[1]);
            const DVec2 far{start[0] + edge.m_Direction[0] / length * 100.0, start[1] + edge.m_Direction[1] / length * 100.0};
            const double nearest = Distance(far, a);
            for (const DVec2& other : points)
            {
                isRayDirectionValid = isRayDirectionValid && Distance(far, other) >= nearest * (1.0 - 1e-9);
            }
        }
    }
    Check(isEquidistant == true, "CG12 segment endpoints are equidistant");
    Check(isRayDirectionValid == true, "CG12 ray direction is perpendicular and outward");
    // セル: 凸包上の site は無限セル、内部の site は反時計回りの有界セルで、頂点数は次数と一致します。
    std::set<std::uint32_t> hull;
    for (const std::uint32_t v : triangulation.GetHullVertices())
    {
        hull.insert(v);
    }
    bool isCellValid = true;
    for (std::uint32_t v = 0; v < points.size(); ++v)
    {
        const VoronoiCell2D& cell = diagram->m_Cells[v];
        isCellValid = isCellValid && cell.m_IsAlive == true && cell.m_IsUnbounded == hull.contains(v);
        for (const std::uint32_t edgeIndex : cell.m_Edges)
        {
            isCellValid = isCellValid && (diagram->m_Edges[edgeIndex].m_SiteA == v || diagram->m_Edges[edgeIndex].m_SiteB == v);
        }
        if (cell.m_IsUnbounded == false)
        {
            std::vector<DVec2> polygon;
            for (const std::uint32_t vertex : cell.m_Vertices)
            {
                polygon.push_back(diagram->m_Vertices[vertex]);
            }
            isCellValid = isCellValid && cell.m_Vertices.size() == cell.m_Edges.size() && ComputePolygonArea2D(polygon) > 0.0 && IsInsideConvex(polygon, points[v], 0.0);
        }
        else
        {
            isCellValid = isCellValid && cell.m_Edges.size() == cell.m_Vertices.size() + 1u;
            isCellValid = isCellValid && diagram->m_Edges[cell.m_Edges.front()].m_Kind == VoronoiEdgeKind::Ray && diagram->m_Edges[cell.m_Edges.back()].m_Kind == VoronoiEdgeKind::Ray;
        }
    }
    Check(isCellValid == true, "CG12 cells are consistent");
    Check(GetVoronoiNeighbors2D(*diagram, 5).size() == diagram->m_Cells[5].m_Edges.size(), "CG15 neighbors from cell edges");

    // 共円: 正方格子では 4 点が共円の正方形ごとに 2 三角形が 1 頂点にまとまり、長さ 0 の辺はできません。
    const auto grid = BuildDelaunayTriangulation2D<double>(MakeGrid(10, 1.0));
    const auto gridDiagram = BuildVoronoiDiagram2D(grid->m_Triangulation);
    Check(gridDiagram->m_Vertices.size() == 81u && gridDiagram->m_MergedTriangleCount == 81u, "CG12 cocircular triangles merged");
    bool hasCountTwo = true;
    for (const std::uint32_t count : gridDiagram->m_VertexTriangleCounts)
    {
        hasCountTwo = hasCountTwo && count == 2u;
    }
    Check(hasCountTwo == true, "CG12 each grid vertex merges two triangles");
    bool hasNoZeroLength = true;
    for (const VoronoiEdge2D& edge : gridDiagram->m_Edges)
    {
        hasNoZeroLength = hasNoZeroLength && (edge.m_Kind != VoronoiEdgeKind::Segment || edge.m_VertexA != edge.m_VertexB);
    }
    Check(hasNoZeroLength == true && gridDiagram->m_Edges.size() == 2u * 9u * 10u, "CG12 grid dual edges (diagonals removed)");
    // 円周上の点: 全三角形が 1 つの頂点（円の中心）にまとまります。cos / sin で作った点は丸めで厳密には共円にならないため、
    // x² + y² = 25 を満たす整数点 12 個を使います。
    const auto circle = BuildDelaunayTriangulation2D<double>(g_ExactCircle);
    const auto circleDiagram = BuildVoronoiDiagram2D(circle->m_Triangulation);
    Check(circleDiagram->m_Vertices.size() == 1u && circleDiagram->m_Edges.size() == 12u, "CG12 cocircular polygon has a single vertex");
    Check(circleDiagram->m_Vertices.size() == 1u && std::abs(circleDiagram->m_Vertices[0][0]) <= 1e-12 && std::abs(circleDiagram->m_Vertices[0][1]) <= 1e-12, "CG12 cocircular vertex at circle center");

    // 低次元: 共線は直線の列、1 点・空は辺なしです。
    const std::vector<DVec2> collinear = {DVec2{0.0, 0.0}, DVec2{2.0, 1.0}, DVec2{1.0, 0.5}, DVec2{-2.0, -1.0}};
    const auto line = BuildDelaunayTriangulation2D<double>(collinear);
    const auto lineDiagram = BuildVoronoiDiagram2D(line->m_Triangulation);
    bool areLines = lineDiagram->m_Edges.size() == 3u;
    for (const VoronoiEdge2D& edge : lineDiagram->m_Edges)
    {
        const DVec2& a = collinear[edge.m_SiteA];
        const DVec2& b = collinear[edge.m_SiteB];
        areLines = areLines && edge.m_Kind == VoronoiEdgeKind::Line && Near(Distance(edge.m_Origin, a), Distance(edge.m_Origin, b), 1e-12);
    }
    Check(areLines == true, "CG12 collinear sites give bisector lines");
    Check(lineDiagram->m_Cells[0].m_IsUnbounded == true && lineDiagram->m_Cells[0].m_Edges.size() == 2u, "CG12 collinear middle cell has two lines");
    DelaunayTriangulation2D<double> single;
    (void)single.InsertPoint(DVec2{1.0, 1.0});
    const auto singleDiagram = BuildVoronoiDiagram2D(single);
    Check(singleDiagram->m_Edges.empty() == true && singleDiagram->m_Cells.size() == 1u && singleDiagram->m_Cells[0].m_IsUnbounded == true, "CG12 single site");
    const auto emptyDiagram = BuildVoronoiDiagram2D(DelaunayTriangulation2D<double>{});
    Check(emptyDiagram.HasValue() == true && emptyDiagram->m_Cells.empty() == true, "CG12 empty");
    // 削除済みの site のセルは空です。
    auto dynamic = BuildDelaunayTriangulation2D<double>(points);
    (void)dynamic->m_Triangulation.RemoveVertex(VertexIndex{3});
    const auto dynamicDiagram = BuildVoronoiDiagram2D(dynamic->m_Triangulation);
    Check(dynamicDiagram->m_Cells[3].m_IsAlive == false && dynamicDiagram->m_Cells[3].m_Edges.empty() == true, "CG12 removed site has empty cell");
    Check(GetVoronoiNeighbors2D(*dynamicDiagram, 3).empty() == true, "CG15 neighbors of removed site");
}

// ---------------------------------------------------------------------------------------------------------------------
// CG13: Bounded Voronoi
// ---------------------------------------------------------------------------------------------------------------------

void CheckBoundedAgainstBruteForce(const std::vector<DVec2>& points, const char* name)
{
    const auto built = BuildDelaunayTriangulation2D<double>(points);
    const auto bounded = ComputeBoundedVoronoi2D(built->m_Triangulation, g_Region);
    Check(bounded.HasValue() == true, name);
    if (bounded.HasValue() == false)
    {
        return;
    }
    // 参照実装は重複を除いた点（三角形分割の頂点番号と同じ並び）で比較します。
    std::vector<DVec2> unique;
    for (std::uint32_t v = 0; v < built->m_Triangulation.GetVertexSlotCount(); ++v)
    {
        unique.push_back(built->m_Triangulation.GetPoint(VertexIndex{v}));
    }
    const auto reference = ComputeBoundedVoronoiBruteForce2D<double>(unique, g_Region);
    double areaSum = 0.0;
    bool isSameAsReference = true;
    for (std::size_t i = 0; i < unique.size(); ++i)
    {
        const BoundedVoronoiCell2D& cell = bounded->m_Cells[i];
        const BoundedVoronoiCell2D& expected = reference->m_Cells[i];
        areaSum += cell.m_Area;
        isSameAsReference = isSameAsReference && cell.m_IsEmpty == expected.m_IsEmpty && Near(cell.m_Area, expected.m_Area, 1e-9);
        if (cell.m_IsEmpty == false)
        {
            isSameAsReference = isSameAsReference && Near(cell.m_Centroid[0], expected.m_Centroid[0], 1e-8) && Near(cell.m_Centroid[1], expected.m_Centroid[1], 1e-8);
        }
    }
    Check(isSameAsReference == true, name);
    Check(Near(areaSum, bounded->m_RegionArea, 1e-9), name);
    // 最近傍条件と非重複: 領域内の標本点は、最も近い site のセルに入り、他のセルには（境界の余裕を除いて）入りません。
    std::mt19937_64 random(99);
    std::uniform_real_distribution<double> uniform(-2.0, 2.0);
    bool isNearestInside = true;
    for (int sample = 0; sample < 500; ++sample)
    {
        const DVec2 query{uniform(random), uniform(random)};
        std::size_t nearest = 0;
        double best = std::numeric_limits<double>::infinity();
        double second = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < unique.size(); ++i)
        {
            const double distance = Distance(query, unique[i]);
            if (distance < best)
            {
                second = best;
                best = distance;
                nearest = i;
            }
            else if (distance < second)
            {
                second = distance;
            }
        }
        if (second - best < 1e-6)
        {
            continue;
        }
        isNearestInside = isNearestInside && IsInsideConvex(bounded->m_Cells[nearest].m_Polygon, query, 1e-9);
        for (std::size_t i = 0; i < unique.size(); ++i)
        {
            if (i != nearest && bounded->m_Cells[i].m_IsEmpty == false)
            {
                isNearestInside = isNearestInside && IsInsideConvex(bounded->m_Cells[i].m_Polygon, query, -1e-7) == false;
            }
        }
    }
    Check(isNearestInside == true, name);
}

void TestBoundedVoronoi()
{
    std::mt19937_64 random(13);
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    std::vector<DVec2> uniformPoints;
    for (int i = 0; i < 200; ++i)
    {
        uniformPoints.push_back(DVec2{uniform(random), uniform(random)});
    }
    CheckBoundedAgainstBruteForce(uniformPoints, "CG13 uniform sites");
    CheckBoundedAgainstBruteForce(MakeGrid(8, 0.5), "CG13 grid sites");
    CheckBoundedAgainstBruteForce(MakeCircle(16), "CG13 cocircular sites");
    CheckBoundedAgainstBruteForce({DVec2{-1.0, -1.0}, DVec2{0.0, 0.0}, DVec2{1.0, 1.0}, DVec2{0.5, 0.5}}, "CG13 collinear sites");
    CheckBoundedAgainstBruteForce({DVec2{0.3, -0.2}}, "CG13 single site");
    // 領域外の site と、他の site に覆われて領域と交わらないセルは空です。
    {
        const std::vector<DVec2> points = {DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{0.0, 1.0}, DVec2{10.0, 10.0}, DVec2{-10.0, 0.0}};
        const auto built = BuildDelaunayTriangulation2D<double>(points);
        const auto bounded = ComputeBoundedVoronoi2D(built->m_Triangulation, g_Region);
        Check(bounded->m_Cells[3].m_IsEmpty == true && bounded->m_Cells[4].m_IsEmpty == true, "CG13 far sites have empty cells");
        double areaSum = 0.0;
        for (const BoundedVoronoiCell2D& cell : bounded->m_Cells)
        {
            areaSum += cell.m_Area;
        }
        Check(Near(areaSum, 16.0, 1e-12), "CG13 empty cells do not change total area");
        // 辺の出所: 領域の辺と隣接 site の辺が区別されます。
        const BoundedVoronoiCell2D& origin = bounded->m_Cells[0];
        bool hasRegionEdge = false;
        bool hasSiteEdge = false;
        for (const std::uint32_t source : origin.m_EdgeSources)
        {
            hasRegionEdge = hasRegionEdge || source >= BoundedVoronoiCell2D::RegionEdgeBase;
            hasSiteEdge = hasSiteEdge || source == 1u || source == 2u;
        }
        Check(hasRegionEdge == true && hasSiteEdge == true && origin.m_EdgeSources.size() == origin.m_Polygon.size(), "CG13 edge sources");
    }
    // 総面積と重心: 面積で重み付けしたセルの重心の平均は領域の重心です。
    {
        const auto built = BuildDelaunayTriangulation2D<double>(uniformPoints);
        const std::vector<DVec2> triangleRegion = {DVec2{-3.0, -2.0}, DVec2{3.0, -2.0}, DVec2{0.0, 3.0}};
        const auto bounded = ComputeBoundedVoronoi2D(built->m_Triangulation, triangleRegion);
        double area = 0.0;
        double x = 0.0;
        double y = 0.0;
        for (const BoundedVoronoiCell2D& cell : bounded->m_Cells)
        {
            area += cell.m_Area;
            x += cell.m_Area * cell.m_Centroid[0];
            y += cell.m_Area * cell.m_Centroid[1];
        }
        const DVec2 centroid = ComputePolygonCentroid2D(triangleRegion);
        Check(Near(area, 15.0, 1e-9) && Near(x / area, centroid[0], 1e-9) && Near(y / area, centroid[1], 1e-9), "CG15 total area and centroid");
    }
    // 領域の検証。
    const std::vector<DVec2> clockwise = {DVec2{0.0, 0.0}, DVec2{0.0, 1.0}, DVec2{1.0, 1.0}, DVec2{1.0, 0.0}};
    const std::vector<DVec2> concave = {DVec2{0.0, 0.0}, DVec2{2.0, 0.0}, DVec2{1.0, 0.5}, DVec2{2.0, 2.0}, DVec2{0.0, 2.0}};
    const std::vector<DVec2> flat = {DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{2.0, 0.0}};
    const std::vector<DVec2> twice = {DVec2{1.0, 0.0}, DVec2{0.0, 1.0}, DVec2{-1.0, 0.0}, DVec2{0.0, -1.0}, DVec2{1.0, 0.0}, DVec2{0.0, 1.0}, DVec2{-1.0, 0.0}, DVec2{0.0, -1.0}};
    const std::vector<DVec2> collinearEdge = {DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{2.0, 0.0}, DVec2{2.0, 2.0}};
    Check(FailsWith(ValidateVoronoiRegion2D(clockwise), GeometryStatus::InvalidArgument), "CG13 clockwise region rejected");
    Check(FailsWith(ValidateVoronoiRegion2D(concave), GeometryStatus::InvalidArgument), "CG13 concave region rejected");
    Check(FailsWith(ValidateVoronoiRegion2D(flat), GeometryStatus::InvalidArgument), "CG13 flat region rejected");
    Check(FailsWith(ValidateVoronoiRegion2D(twice), GeometryStatus::InvalidArgument), "CG13 doubly wound region rejected");
    Check(ValidateVoronoiRegion2D(collinearEdge).HasValue() == true, "CG13 region with collinear vertex accepted");
    const std::vector<DVec2> nonFinite = {DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{0.0, std::numeric_limits<double>::infinity()}};
    Check(FailsWith(ValidateVoronoiRegion2D(nonFinite), GeometryStatus::NonFiniteInput), "CG13 non-finite region rejected");
    const std::vector<DVec2> badSites = {DVec2{0.0, std::numeric_limits<double>::quiet_NaN()}};
    Check(FailsWith(ComputeBoundedVoronoiBruteForce2D<double>(badSites, g_Region), GeometryStatus::NonFiniteInput), "CG13 brute force rejects NaN");
}

// ---------------------------------------------------------------------------------------------------------------------
// CG14: Fortune Sweep Line
// ---------------------------------------------------------------------------------------------------------------------

void CheckFortuneCells(const std::vector<DVec2>& points, const char* name)
{
    const auto fortune = ComputeFortuneVoronoi2D<double>(points);
    Check(fortune.HasValue() == true, name);
    if (fortune.HasValue() == false)
    {
        return;
    }
    const auto neighbors = CollectFortuneNeighbors2D(*fortune);
    const auto fromFortune = ComputeBoundedVoronoiFromNeighbors2D(fortune->m_Sites, neighbors, g_Region);
    const auto reference = ComputeBoundedVoronoiBruteForce2D<double>(fortune->m_Sites, g_Region);
    bool isSame = fromFortune.HasValue() == true;
    for (std::size_t i = 0; i < fortune->m_Sites.size() && isSame == true; ++i)
    {
        isSame = fromFortune->m_Cells[i].m_IsEmpty == reference->m_Cells[i].m_IsEmpty && Near(fromFortune->m_Cells[i].m_Area, reference->m_Cells[i].m_Area, 1e-9);
    }
    Check(isSame == true, name);
    // 各 Voronoi 頂点は、それを端点に持つ辺の site から等距離です。
    bool isEquidistant = true;
    for (const FortuneVoronoiEdge2D& edge : fortune->m_Edges)
    {
        for (const std::uint32_t vertex : {edge.m_VertexA, edge.m_VertexB})
        {
            if (vertex != FortuneVoronoiEdge2D::NoVertex)
            {
                const DVec2& position = fortune->m_Vertices[vertex];
                isEquidistant = isEquidistant && Near(Distance(position, fortune->m_Sites[edge.m_SiteA]), Distance(position, fortune->m_Sites[edge.m_SiteB]), 1e-8);
            }
        }
    }
    Check(isEquidistant == true, name);
}

void TestFortune()
{
    std::mt19937_64 random(14);
    // 一般位置では、Fortune の隣接は Delaunay 辺と一致し、Voronoi 頂点は三角形の外心です。
    {
        const std::vector<DVec2> points = MakeGeneralPosition(400, random);
        const auto fortune = ComputeFortuneVoronoi2D<double>(points);
        const auto built = BuildDelaunayTriangulation2D<double>(points);
        std::set<std::pair<std::uint32_t, std::uint32_t>> pairs;
        for (const FortuneVoronoiEdge2D& edge : fortune->m_Edges)
        {
            pairs.insert({edge.m_SiteA, edge.m_SiteB});
        }
        Check(pairs == DelaunayEdges(built->m_Triangulation), "CG14 adjacency equals Delaunay edges");
        Check(fortune->m_Vertices.size() == built->m_Triangulation.GetTriangles().size(), "CG14 vertex count equals triangle count");
        const auto diagram = BuildVoronoiDiagram2D(built->m_Triangulation);
        std::vector<DVec2> expected = diagram->m_Vertices;
        bool isMatched = true;
        for (const DVec2& vertex : fortune->m_Vertices)
        {
            double nearest = std::numeric_limits<double>::infinity();
            for (const DVec2& candidate : expected)
            {
                nearest = std::min(nearest, Distance(vertex, candidate));
            }
            isMatched = isMatched && nearest <= 1e-9 * std::max(1.0, std::hypot(vertex[0], vertex[1]));
        }
        Check(isMatched == true, "CG14 vertices match circumcenters");
        Check(fortune->m_Statistics.m_SiteEvents == points.size() && fortune->m_Statistics.m_CircleEvents == fortune->m_Vertices.size(), "CG14 event statistics");
    }
    // CG13 とのセル比較（退化入力を含む）。
    CheckFortuneCells(MakeGeneralPosition(300, random), "CG14 cells match CG13 (general position)");
    CheckFortuneCells(MakeGrid(9, 0.4), "CG14 cells match CG13 (grid: same y and cocircular)");
    CheckFortuneCells(MakeCircle(24), "CG14 cells match CG13 (nearly cocircular)");
    {
        // 厳密に共円な 12 点（x² + y² = 25 の整数点を 1/4 倍。2 の冪倍なので誤差なし）です。
        std::vector<DVec2> cocircular;
        for (const DVec2& point : g_ExactCircle)
        {
            cocircular.push_back(DVec2{point[0] * 0.25, point[1] * 0.25});
        }
        CheckFortuneCells(cocircular, "CG14 cells match CG13 (exactly cocircular)");
    }
    {
        // 同じ y の行（最上段を含む）と、イベントが同じ y で競合する配置です。
        std::vector<DVec2> rows;
        for (int y = 0; y < 5; ++y)
        {
            for (int x = 0; x < 7; ++x)
            {
                rows.push_back(DVec2{x * 0.5 - 1.5 + (y % 2) * 0.25, y * 0.5 - 1.0});
            }
        }
        CheckFortuneCells(rows, "CG14 cells match CG13 (staggered rows)");
    }
    const std::vector<DVec2> topRow = {DVec2{-1.0, 1.0}, DVec2{0.0, 1.0}, DVec2{1.0, 1.0}, DVec2{0.0, -1.0}};
    CheckFortuneCells(topRow, "CG14 cells match CG13 (degenerate top row)");
    const std::vector<DVec2> horizontal = {DVec2{-1.0, 0.0}, DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{0.5, 0.0}};
    CheckFortuneCells(horizontal, "CG14 cells match CG13 (horizontal line)");
    const std::vector<DVec2> diagonal = {DVec2{-1.0, -1.0}, DVec2{0.0, 0.0}, DVec2{1.0, 1.0}, DVec2{0.3, 0.3}};
    CheckFortuneCells(diagonal, "CG14 cells match CG13 (diagonal line)");
    {
        std::vector<DVec2> clustered;
        std::uniform_real_distribution<double> uniform(-1.0, 1.0);
        for (int i = 0; i < 200; ++i)
        {
            clustered.push_back(DVec2{0.5 + uniform(random) * 1e-4, -0.3 + uniform(random) * 1e-4});
        }
        CheckFortuneCells(clustered, "CG14 cells match CG13 (cluster)");
    }
    // 重複・非有限値・空。
    const std::vector<DVec2> duplicates = {DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{0.0, 0.0}, DVec2{0.0, 1.0}};
    const auto merged = ComputeFortuneVoronoi2D<double>(duplicates);
    Check(merged.HasValue() == true && merged->m_Completeness == Completeness::Partial && merged->m_Sites.size() == 3u && merged->m_Vertices.size() == 1u, "CG14 duplicates merged");
    const std::vector<DVec2> invalid = {DVec2{0.0, 0.0}, DVec2{std::numeric_limits<double>::infinity(), 0.0}};
    Check(FailsWith(ComputeFortuneVoronoi2D<double>(invalid), GeometryStatus::NonFiniteInput), "CG14 rejects infinity");
    const auto empty = ComputeFortuneVoronoi2D<double>(std::span<const DVec2>{});
    Check(empty.HasValue() == true && empty->m_Edges.empty() == true, "CG14 empty");
}

// ---------------------------------------------------------------------------------------------------------------------
// CG15: Voronoi Queries
// ---------------------------------------------------------------------------------------------------------------------

void TestQueries()
{
    std::mt19937_64 random(15);
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    std::vector<DVec2> points;
    for (int i = 0; i < 300; ++i)
    {
        points.push_back(DVec2{uniform(random), uniform(random)});
    }
    auto built = BuildDelaunayTriangulation2D<double>(points);
    const auto& triangulation = built->m_Triangulation;
    // 最近傍: 総当たりと一致（最近と次点の差が十分ある標本だけ比較）。開始頂点を変えても同じです。
    bool isNearestCorrect = true;
    for (int sample = 0; sample < 300; ++sample)
    {
        const DVec2 query{uniform(random) * 1.5, uniform(random) * 1.5};
        std::uint32_t nearest = 0;
        double best = std::numeric_limits<double>::infinity();
        double second = std::numeric_limits<double>::infinity();
        for (std::uint32_t i = 0; i < points.size(); ++i)
        {
            const double distance = Distance(query, points[i]);
            if (distance < best)
            {
                second = best;
                best = distance;
                nearest = i;
            }
            else if (distance < second)
            {
                second = distance;
            }
        }
        if (second - best < 1e-12)
        {
            continue;
        }
        for (const std::uint32_t start : {0u, 17u, 299u})
        {
            const auto found = FindNearestSite2D(triangulation, query, VertexIndex{start});
            isNearestCorrect = isNearestCorrect && found.HasValue() == true && found->m_Value == nearest;
        }
    }
    Check(isNearestCorrect == true, "CG15 nearest site equals brute force");
    // 境界の tie: 2 site から等距離の点では、等距離の隣接 site のうち番号の小さい方へ進みます。
    {
        const std::vector<DVec2> pair = {DVec2{1.0, 0.0}, DVec2{-1.0, 0.0}, DVec2{0.0, 5.0}};
        const auto small = BuildDelaunayTriangulation2D<double>(pair);
        const auto tie = FindNearestSite2D(small->m_Triangulation, DVec2{0.0, 0.0}, VertexIndex{1});
        Check(tie.HasValue() == true && *tie == VertexIndex{0}, "CG15 tie resolved to smaller index");
    }
    // 三角形がない場合は総当たりです。
    {
        const std::vector<DVec2> collinear = {DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{2.0, 0.0}};
        const auto line = BuildDelaunayTriangulation2D<double>(collinear);
        const auto found = FindNearestSite2D(line->m_Triangulation, DVec2{1.9, 3.0});
        Check(found.HasValue() == true && *found == VertexIndex{2}, "CG15 nearest site on collinear sites");
        Check(FailsWith(FindNearestSite2D(DelaunayTriangulation2D<double>{}, DVec2{0.0, 0.0}), GeometryStatus::EmptyInput), "CG15 nearest site on empty");
        Check(FailsWith(FindNearestSite2D(triangulation, DVec2{std::numeric_limits<double>::quiet_NaN(), 0.0}), GeometryStatus::NonFiniteInput), "CG15 nearest site rejects NaN");
    }
    // Sibson 座標: 和が 1、奪った面積の和がセル面積と一致、問い合わせ点を再現（線形精度）、定数と 1 次関数を再現します。
    std::vector<double> constant(points.size(), 3.5);
    std::vector<double> linear(points.size());
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        linear[i] = 2.0 * points[i][0] - 3.0 * points[i][1] + 1.0;
    }
    bool isSibsonValid = true;
    int evaluated = 0;
    for (int sample = 0; sample < 100; ++sample)
    {
        const DVec2 query{uniform(random) * 0.8, uniform(random) * 0.8};
        const auto coordinates = ComputeSibsonCoordinates2D(triangulation, query);
        if (coordinates.HasValue() == false)
        {
            isSibsonValid = false;
            continue;
        }
        ++evaluated;
        double sum = 0.0;
        double x = 0.0;
        double y = 0.0;
        for (const NaturalNeighborWeight& weight : coordinates->m_Weights)
        {
            sum += weight.m_Weight;
            x += weight.m_Weight * points[weight.m_Site.m_Value][0];
            y += weight.m_Weight * points[weight.m_Site.m_Value][1];
            isSibsonValid = isSibsonValid && weight.m_Weight >= 0.0;
        }
        isSibsonValid = isSibsonValid && Near(sum, 1.0, 1e-12) && Near(coordinates->m_StolenAreaSum, coordinates->m_CellArea, 1e-9);
        isSibsonValid = isSibsonValid && std::abs(x - query[0]) <= 1e-9 && std::abs(y - query[1]) <= 1e-9;
        const auto constantValue = InterpolateNaturalNeighbor2D(*coordinates, constant);
        const auto linearValue = InterpolateNaturalNeighbor2D(*coordinates, linear);
        isSibsonValid = isSibsonValid && Near(*constantValue, 3.5, 1e-12) && std::abs(*linearValue - (2.0 * query[0] - 3.0 * query[1] + 1.0)) <= 1e-8;
    }
    Check(isSibsonValid == true && evaluated == 100, "CG15 Sibson coordinates reproduce constants and linear functions");
    const auto onSite = ComputeSibsonCoordinates2D(triangulation, points[7]);
    Check(onSite.HasValue() == true && onSite->m_Weights.size() == 1u && onSite->m_Weights[0].m_Site == VertexIndex{7} && onSite->m_Weights[0].m_Weight == 1.0, "CG15 Sibson at a site");
    Check(FailsWith(ComputeSibsonCoordinates2D(triangulation, DVec2{5.0, 5.0}), GeometryStatus::InvalidArgument), "CG15 Sibson outside hull rejected");
    {
        // 凸包の辺上の点もセルが有界にならないため拒否します。
        const std::vector<DVec2> square = {DVec2{0.0, 0.0}, DVec2{1.0, 0.0}, DVec2{1.0, 1.0}, DVec2{0.0, 1.0}};
        const auto small = BuildDelaunayTriangulation2D<double>(square);
        Check(FailsWith(ComputeSibsonCoordinates2D(small->m_Triangulation, DVec2{0.5, 0.0}), GeometryStatus::InvalidArgument), "CG15 Sibson on hull edge rejected");
        // 正方形の中心: 対称性から 4 頂点の重みは等しく 1/4 です。
        const auto center = ComputeSibsonCoordinates2D(small->m_Triangulation, DVec2{0.5, 0.5});
        bool isQuarter = center.HasValue() == true && center->m_Weights.size() == 4u;
        for (std::size_t i = 0; isQuarter == true && i < center->m_Weights.size(); ++i)
        {
            isQuarter = Near(center->m_Weights[i].m_Weight, 0.25, 1e-12);
        }
        Check(isQuarter == true, "CG15 Sibson at square center");
    }
    Check(FailsWith(ComputeSibsonCoordinates2D(DelaunayTriangulation2D<double>{}, DVec2{0.0, 0.0}), GeometryStatus::EmptyInput), "CG15 Sibson on empty");
    NaturalNeighborCoordinates outOfRange;
    outOfRange.m_Weights.push_back(NaturalNeighborWeight{VertexIndex{1000}, 1.0});
    Check(FailsWith(InterpolateNaturalNeighbor2D(outOfRange, constant), GeometryStatus::InvalidArgument), "CG15 interpolation rejects out-of-range site");
}
}

int main()
{
    TestDelaunayDual();
    TestBoundedVoronoi();
    TestFortune();
    TestQueries();
    if (g_FailureCount != 0)
    {
        std::printf("%d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("GeometryVoronoi tests passed\n");
    return 0;
}
