// Computational Geometry ロードマップ Stage 1（CG04–CG06）のテストです。
// ビルド: Raven/Geometry/Core/*.cpp、Raven/Geometry/Topology/*.cpp、Raven/Math/Precision/RobustPredicate.cpp を一緒にリンクします。
#include "Raven/Geometry/ConvexHull/ConvexClipping.h"
#include "Raven/Geometry/ConvexHull/ConvexHull2D.h"
#include "Raven/Geometry/ConvexHull/ConvexHull3D.h"
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Topology/HalfEdgeMesh.h"
#include "Raven/Geometry/Topology/TopologyValidation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numbers>
#include <random>
#include <set>
#include <tuple>
#include <vector>
using namespace Raven::geometry;
using Raven::math::DVec2;
using Raven::math::DVec3;
using Raven::math::Vec2;
using Raven::math::Vec3;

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

bool Near(double a, double b, double tolerance)
{
    return std::abs(a - b) <= tolerance * std::max(1.0, std::max(std::abs(a), std::abs(b)));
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

// 2D の入力点群です。IntegerGrid は共線・重複を大量に含み、NearDegenerate は 0.5 付近を 1 ULP 刻みにした格子です
// （近似述語では回転判定が誤る典型的な入力: Kettner ら, "Classroom examples of robustness problems in geometric computations", 2008）。
std::vector<DVec2> MakePoints2D(Distribution distribution, std::size_t count, std::mt19937_64& random)
{
    std::vector<DVec2> points;
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    std::uniform_int_distribution<int> integer(0, 6);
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

std::vector<DVec3> MakePoints3D(Distribution distribution, std::size_t count, std::mt19937_64& random)
{
    std::vector<DVec3> points;
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    std::normal_distribution<double> normal(0.0, 1.0);
    std::uniform_int_distribution<int> integer(0, 3);
    for (std::size_t i = 0; i < count; ++i)
    {
        switch (distribution)
        {
        case Distribution::Uniform:
            points.push_back(DVec3{uniform(random), uniform(random), uniform(random)});
            break;
        case Distribution::Circle:
        {
            const DVec3 p{normal(random), normal(random), normal(random)};
            const double length = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            points.push_back(DVec3{p.x / length, p.y / length, p.z / length});
            break;
        }
        case Distribution::IntegerGrid:
            points.push_back(DVec3{static_cast<double>(integer(random)), static_cast<double>(integer(random)), static_cast<double>(integer(random))});
            break;
        case Distribution::Cluster:
            points.push_back(DVec3{1e6 + uniform(random) * 1e-6, -3.0 + uniform(random) * 1e-6, 7.0 + uniform(random) * 1e-6});
            break;
        case Distribution::NearDegenerate:
        {
            const double ulp = std::ldexp(1.0, -53);
            points.push_back(DVec3{0.5 + ulp * integer(random), 0.5 + ulp * integer(random), 0.5 + ulp * integer(random)});
            break;
        }
        }
    }
    return points;
}

// ---------------------------------------------------------------------------------------------------------------------
// CG04: 2D Convex Hull
// ---------------------------------------------------------------------------------------------------------------------

// 総当たりの参照: 重複を除いた点集合のうち、凸包の角（他の 3 点の閉三角形にも、他の 2 点の閉線分にも含まれない点）です。
// 境界の共線点を含める場合は、全点を片側に持つ直線上にある点です。
std::set<std::pair<double, double>> BruteForceHull2D(const std::vector<DVec2>& input, bool includeCollinear)
{
    std::vector<DVec2> points;
    for (const DVec2& p : input)
    {
        if (std::find(points.begin(), points.end(), p) == points.end())
        {
            points.push_back(p);
        }
    }
    std::set<std::pair<double, double>> result;
    const std::size_t n = points.size();
    const auto onSegment = [](const DVec2& p, const DVec2& a, const DVec2& b)
    {
        return ExactOrient2D<double>(a, b, p) == 0 && std::min(a.x, b.x) <= p.x && p.x <= std::max(a.x, b.x) && std::min(a.y, b.y) <= p.y && p.y <= std::max(a.y, b.y);
    };
    for (std::size_t i = 0; i < n; ++i)
    {
        const DVec2& p = points[i];
        if (includeCollinear == true)
        {
            bool isOnBoundary = false;
            for (std::size_t j = 0; j < n && isOnBoundary == false; ++j)
            {
                for (std::size_t k = 0; k < n && isOnBoundary == false; ++k)
                {
                    if (j == k || ExactOrient2D<double>(points[j], points[k], p) != 0)
                    {
                        continue;
                    }
                    bool isSupporting = true;
                    for (std::size_t m = 0; m < n && isSupporting == true; ++m)
                    {
                        isSupporting = ExactOrient2D<double>(points[j], points[k], points[m]) >= 0;
                    }
                    isOnBoundary = isSupporting;
                }
            }
            if (isOnBoundary == true || n <= 2)
            {
                result.insert({p.x, p.y});
            }
            continue;
        }
        bool isCorner = true;
        for (std::size_t j = 0; j < n && isCorner == true; ++j)
        {
            for (std::size_t k = j + 1; k < n && isCorner == true; ++k)
            {
                if (j == i || k == i)
                {
                    continue;
                }
                if (onSegment(p, points[j], points[k]) == true)
                {
                    isCorner = false;
                }
                for (std::size_t m = k + 1; m < n && isCorner == true; ++m)
                {
                    if (m == i)
                    {
                        continue;
                    }
                    const int o1 = ExactOrient2D<double>(points[j], points[k], p);
                    const int o2 = ExactOrient2D<double>(points[k], points[m], p);
                    const int o3 = ExactOrient2D<double>(points[m], points[j], p);
                    const int area = ExactOrient2D<double>(points[j], points[k], points[m]);
                    if (area != 0 && o1 * area >= 0 && o2 * area >= 0 && o3 * area >= 0)
                    {
                        isCorner = false;
                    }
                }
            }
        }
        if (isCorner == true)
        {
            result.insert({p.x, p.y});
        }
    }
    return result;
}

// 2D 凸包の性質: 反時計回りの凸多角形で、全入力点が各辺の左側か辺上にあり、辞書式最小点から始まる。
bool CheckHull2DProperties(const std::vector<DVec2>& points, const ConvexHull2DResult& hull, bool includeCollinear)
{
    if (hull.m_Dimension != HullDimension::Polygon)
    {
        return true;
    }
    const auto& v = hull.m_Vertices;
    const std::size_t h = v.size();
    if (h < 3)
    {
        return false;
    }
    for (std::size_t i = 0; i < h; ++i)
    {
        const int turn = ExactOrient2D<double>(points[v[i]], points[v[(i + 1) % h]], points[v[(i + 2) % h]]);
        if ((includeCollinear == false && turn <= 0) || turn < 0)
        {
            return false;
        }
        for (const DVec2& p : points)
        {
            if (ExactOrient2D<double>(points[v[i]], points[v[(i + 1) % h]], p) < 0)
            {
                return false;
            }
        }
    }
    const std::set<std::uint32_t> distinct(v.begin(), v.end());
    if (distinct.size() != h)
    {
        return false;
    }
    for (const DVec2& p : points)
    {
        if (std::tie(p.x, p.y) < std::tie(points[v[0]].x, points[v[0]].y))
        {
            return false;
        }
    }
    return true;
}

std::set<std::pair<double, double>> CoordinateSet(const std::vector<DVec2>& points, const std::vector<std::uint32_t>& indices)
{
    std::set<std::pair<double, double>> result;
    for (const std::uint32_t index : indices)
    {
        result.insert({points[index].x, points[index].y});
    }
    return result;
}

void TestConvexHull2D()
{
    // 正方形の角・辺上・内部・重複の点。
    const std::vector<DVec2> square{DVec2{0, 0}, DVec2{2, 0}, DVec2{2, 2}, DVec2{0, 2}, DVec2{1, 0}, DVec2{1, 1}, DVec2{2, 1}, DVec2{0, 0}, DVec2{1, 2}, DVec2{0, 1}};
    const auto corners = ComputeConvexHull2D<double>(square);
    Check(corners.HasValue() == true && corners->m_Dimension == HullDimension::Polygon && corners->m_Vertices == std::vector<std::uint32_t>{0, 1, 2, 3}, "Square corners");
    ConvexHull2DOptions withCollinear;
    withCollinear.m_IncludeCollinearBoundaryPoints = true;
    const auto boundary = ComputeConvexHull2D<double>(square, withCollinear);
    Check(boundary.HasValue() == true && boundary->m_Vertices == std::vector<std::uint32_t>{0, 4, 1, 6, 2, 8, 3, 9}, "Square boundary points in order");

    // 低次元。
    const std::vector<DVec2> empty;
    const auto emptyHull = ComputeConvexHull2D<double>(empty);
    Check(emptyHull.HasValue() == true && emptyHull->m_Dimension == HullDimension::Empty && emptyHull->m_Vertices.empty() == true, "Empty hull");
    const std::vector<DVec2> same{DVec2{3, 4}, DVec2{3, 4}, DVec2{3, 4}};
    const auto pointHull = ComputeConvexHull2D<double>(same);
    Check(pointHull.HasValue() == true && pointHull->m_Dimension == HullDimension::Point && pointHull->m_Vertices == std::vector<std::uint32_t>{0}, "All duplicates give a point");
    const std::vector<DVec2> line{DVec2{2, 2}, DVec2{0, 0}, DVec2{3, 3}, DVec2{1, 1}, DVec2{0, 0}};
    const auto segment = ComputeConvexHull2D<double>(line);
    Check(segment.HasValue() == true && segment->m_Dimension == HullDimension::Segment && segment->m_Vertices == std::vector<std::uint32_t>{1, 2}, "Collinear gives segment endpoints");
    const auto segmentAll = ComputeConvexHull2D<double>(line, withCollinear);
    Check(segmentAll.HasValue() == true && segmentAll->m_Vertices == std::vector<std::uint32_t>{1, 3, 0, 2}, "Collinear points in order");

    // 失敗。
    const std::vector<DVec2> invalid{DVec2{0, 0}, DVec2{std::numeric_limits<double>::quiet_NaN(), 1}};
    const auto invalidHull = ComputeConvexHull2D<double>(invalid);
    Check(FailsWith(invalidHull, GeometryStatus::NonFiniteInput) && invalidHull.GetError().m_Element == 1, "Hull rejects NaN");

    // 性質と総当たり参照、入力順序の不変性。
    std::mt19937_64 random(20261212);
    const std::array<Distribution, 5> distributions{Distribution::Uniform, Distribution::Circle, Distribution::IntegerGrid, Distribution::Cluster, Distribution::NearDegenerate};
    bool isPropertyValid = true;
    bool isMatchingBruteForce = true;
    bool isOrderInvariant = true;
    for (const Distribution distribution : distributions)
    {
        for (int trial = 0; trial < 6; ++trial)
        {
            const std::size_t count = 5 + static_cast<std::size_t>(trial) * 9;
            std::vector<DVec2> points = MakePoints2D(distribution, count, random);
            for (const bool includeCollinear : {false, true})
            {
                ConvexHull2DOptions options;
                options.m_IncludeCollinearBoundaryPoints = includeCollinear;
                const auto hull = ComputeConvexHull2D<double>(points, options);
                if (hull.HasValue() == false)
                {
                    isPropertyValid = false;
                    continue;
                }
                isPropertyValid = isPropertyValid && CheckHull2DProperties(points, *hull, includeCollinear);
                if (hull->m_Dimension == HullDimension::Polygon || includeCollinear == false)
                {
                    isMatchingBruteForce = isMatchingBruteForce && CoordinateSet(points, hull->m_Vertices) == BruteForceHull2D(points, includeCollinear);
                }
                std::vector<DVec2> shuffled = points;
                std::shuffle(shuffled.begin(), shuffled.end(), random);
                const auto shuffledHull = ComputeConvexHull2D<double>(shuffled, options);
                isOrderInvariant = isOrderInvariant && shuffledHull.HasValue() == true && shuffledHull->m_Dimension == hull->m_Dimension && CoordinateSet(shuffled, shuffledHull->m_Vertices) == CoordinateSet(points, hull->m_Vertices);
            }
        }
    }
    Check(isPropertyValid == true, "2D hull properties");
    Check(isMatchingBruteForce == true, "2D hull matches brute force");
    Check(isOrderInvariant == true, "2D hull is order invariant");

    // 平行移動・符号反転（厳密に表せる変換）で頂点の対応が変わらない。
    std::vector<DVec2> base = MakePoints2D(Distribution::IntegerGrid, 40, random);
    std::vector<DVec2> moved;
    for (const DVec2& p : base)
    {
        moved.push_back(DVec2{p.x + 1024.0, -p.y});
    }
    const auto baseHull = ComputeConvexHull2D<double>(base);
    const auto movedHull = ComputeConvexHull2D<double>(moved);
    std::vector<std::uint32_t> baseSorted = baseHull->m_Vertices;
    std::vector<std::uint32_t> movedSorted = movedHull->m_Vertices;
    std::sort(baseSorted.begin(), baseSorted.end());
    std::sort(movedSorted.begin(), movedSorted.end());
    Check(baseSorted == movedSorted, "2D hull invariant under exact transform");

    // float 版。
    const std::vector<Vec2> floatPoints{Vec2{0, 0}, Vec2{1, 0}, Vec2{0.25f, 0.25f}, Vec2{0, 1}};
    const auto floatHull = ComputeConvexHull2D<float>(floatPoints);
    Check(floatHull.HasValue() == true && floatHull->m_Vertices == std::vector<std::uint32_t>{0, 1, 3}, "Float 2D hull");
}

// ---------------------------------------------------------------------------------------------------------------------
// CG05: 3D Convex Hull
// ---------------------------------------------------------------------------------------------------------------------

// 3D 凸包の性質: 全入力点が全面の裏側か面上、各三角形が非退化、閉じた向き付き多様体で Euler 標数 2。
bool CheckHull3DProperties(const std::vector<DVec3>& points, const ConvexHull3DResult& hull)
{
    if (hull.m_Dimension != HullDimension::Polyhedron)
    {
        return true;
    }
    const PolygonList& triangles = hull.m_Triangles;
    for (std::uint32_t f = 0; f < triangles.GetFaceCount(); ++f)
    {
        const auto face = triangles.GetFace(f);
        if (AreCollinear3D<double>(points[face[0]], points[face[1]], points[face[2]]) == true)
        {
            return false;
        }
        for (const DVec3& p : points)
        {
            if (ExactOrient3D<double>(points[face[0]], points[face[1]], points[face[2]], p) > 0)
            {
                return false;
            }
        }
    }
    const auto report = AnalyzeTopology(static_cast<std::uint32_t>(points.size()), triangles);
    if (report.HasValue() == false || report->m_Class != SurfaceClass::ClosedManifold || report->m_EulerCharacteristic != 2 || report->m_Components.size() != 1)
    {
        return false;
    }
    if (HalfEdgeMesh::Build(static_cast<std::uint32_t>(points.size()), triangles).HasValue() == false)
    {
        return false;
    }
    // 頂点リストが三角形の頂点と一致する。
    std::set<std::uint32_t> used(triangles.m_Indices.begin(), triangles.m_Indices.end());
    return std::vector<std::uint32_t>(used.begin(), used.end()) == hull.m_Vertices;
}

// 一般位置の点群の総当たり参照: 他の 4 点の非退化な閉四面体に含まれない点が凸包の頂点です。
std::set<std::tuple<double, double, double>> BruteForceExtremePoints3D(const std::vector<DVec3>& points)
{
    std::set<std::tuple<double, double, double>> result;
    const std::size_t n = points.size();
    for (std::size_t i = 0; i < n; ++i)
    {
        bool isExtreme = true;
        for (std::size_t a = 0; a < n && isExtreme == true; ++a)
        {
            for (std::size_t b = a + 1; b < n && isExtreme == true; ++b)
            {
                for (std::size_t c = b + 1; c < n && isExtreme == true; ++c)
                {
                    for (std::size_t d = c + 1; d < n && isExtreme == true; ++d)
                    {
                        if (a == i || b == i || c == i || d == i)
                        {
                            continue;
                        }
                        const int volume = ExactOrient3D<double>(points[a], points[b], points[c], points[d]);
                        if (volume == 0)
                        {
                            continue;
                        }
                        const int s0 = ExactOrient3D<double>(points[i], points[b], points[c], points[d]);
                        const int s1 = ExactOrient3D<double>(points[a], points[i], points[c], points[d]);
                        const int s2 = ExactOrient3D<double>(points[a], points[b], points[i], points[d]);
                        const int s3 = ExactOrient3D<double>(points[a], points[b], points[c], points[i]);
                        if (s0 * volume >= 0 && s1 * volume >= 0 && s2 * volume >= 0 && s3 * volume >= 0)
                        {
                            isExtreme = false;
                        }
                    }
                }
            }
        }
        if (isExtreme == true)
        {
            result.insert({points[i].x, points[i].y, points[i].z});
        }
    }
    return result;
}

std::set<std::tuple<double, double, double>> CoordinateSet3D(const std::vector<DVec3>& points, const std::vector<std::uint32_t>& indices)
{
    std::set<std::tuple<double, double, double>> result;
    for (const auto index : indices)
    {
        result.insert({points[index].x, points[index].y, points[index].z});
    }
    return result;
}

void TestConvexHull3D()
{
    // 立方体の格子 {0, 1, 2}^3（角・辺の中点・面の中心・内部点、多数の共面・共線点）: 頂点は角の 8 点、面は 12 枚。
    std::vector<DVec3> grid;
    for (int x = 0; x <= 2; ++x)
    {
        for (int y = 0; y <= 2; ++y)
        {
            for (int z = 0; z <= 2; ++z)
            {
                grid.push_back(DVec3{static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)});
            }
        }
    }
    grid.push_back(DVec3{2, 2, 2});
    const auto cube = ComputeConvexHull3D<double>(grid);
    Check(cube.HasValue() == true && cube->m_Dimension == HullDimension::Polyhedron, "Cube grid builds");
    if (cube.HasValue() == true)
    {
        Check(cube->m_Vertices == std::vector<std::uint32_t>{0, 2, 6, 8, 18, 20, 24, 26} && cube->m_Triangles.GetFaceCount() == 12, "Cube grid has 8 corners and 12 triangles");
        Check(CheckHull3DProperties(grid, *cube) == true, "Cube grid properties");
    }

    // 低次元。
    const std::vector<DVec3> empty;
    Check(ComputeConvexHull3D<double>(empty)->m_Dimension == HullDimension::Empty, "3D empty");
    const std::vector<DVec3> single{DVec3{1, 2, 3}, DVec3{1, 2, 3}};
    const auto point = ComputeConvexHull3D<double>(single);
    Check(point->m_Dimension == HullDimension::Point && point->m_Vertices == std::vector<std::uint32_t>{0}, "3D point");
    const std::vector<DVec3> line{DVec3{1, 1, 1}, DVec3{0, 0, 0}, DVec3{3, 3, 3}, DVec3{2, 2, 2}};
    const auto segment = ComputeConvexHull3D<double>(line);
    Check(segment->m_Dimension == HullDimension::Segment && segment->m_Vertices == std::vector<std::uint32_t>{1, 2}, "3D segment");
    const std::vector<DVec3> planar{DVec3{0, 0, 5}, DVec3{2, 0, 5}, DVec3{2, 2, 5}, DVec3{0, 2, 5}, DVec3{1, 1, 5}, DVec3{1, 0, 5}};
    const auto polygon = ComputeConvexHull3D<double>(planar);
    Check(polygon->m_Dimension == HullDimension::Polygon && std::set<std::uint32_t>(polygon->m_Vertices.begin(), polygon->m_Vertices.end()) == std::set<std::uint32_t>{0, 1, 2, 3} && polygon->m_Vertices.size() == 4, "3D coplanar polygon");
    // 傾いた平面上の共面点（x + y + z = 1）。
    const std::vector<DVec3> tilted{DVec3{1, 0, 0}, DVec3{0, 1, 0}, DVec3{0, 0, 1}, DVec3{0.25, 0.25, 0.5}, DVec3{0.5, 0.5, 0}};
    const auto tiltedHull = ComputeConvexHull3D<double>(tilted);
    Check(tiltedHull->m_Dimension == HullDimension::Polygon && std::set<std::uint32_t>(tiltedHull->m_Vertices.begin(), tiltedHull->m_Vertices.end()) == std::set<std::uint32_t>{0, 1, 2}, "3D tilted coplanar polygon");
    const std::vector<DVec3> invalid{DVec3{0, 0, 0}, DVec3{0, std::numeric_limits<double>::infinity(), 0}};
    Check(FailsWith(ComputeConvexHull3D<double>(invalid), GeometryStatus::NonFiniteInput), "3D hull rejects infinity");

    // 性質、総当たり参照（一般位置の入力のみ）、入力順序の不変性。
    std::mt19937_64 random(4242);
    const std::array<Distribution, 5> distributions{Distribution::Uniform, Distribution::Circle, Distribution::IntegerGrid, Distribution::Cluster, Distribution::NearDegenerate};
    bool isPropertyValid = true;
    bool isMatchingBruteForce = true;
    bool isOrderInvariant = true;
    for (const Distribution distribution : distributions)
    {
        for (int trial = 0; trial < 6; ++trial)
        {
            const std::size_t count = 6 + static_cast<std::size_t>(trial) * 40;
            const std::vector<DVec3> points = MakePoints3D(distribution, count, random);
            const auto hull = ComputeConvexHull3D<double>(points);
            if (hull.HasValue() == false)
            {
                isPropertyValid = false;
                continue;
            }
            isPropertyValid = isPropertyValid && CheckHull3DProperties(points, *hull);
            if ((distribution == Distribution::Uniform || distribution == Distribution::Circle) && count <= 30)
            {
                isMatchingBruteForce = isMatchingBruteForce && CoordinateSet3D(points, hull->m_Vertices) == BruteForceExtremePoints3D(points);
            }
            std::vector<DVec3> shuffled = points;
            std::shuffle(shuffled.begin(), shuffled.end(), random);
            const auto shuffledHull = ComputeConvexHull3D<double>(shuffled);
            isOrderInvariant = isOrderInvariant && shuffledHull.HasValue() == true && shuffledHull->m_Dimension == hull->m_Dimension && CoordinateSet3D(shuffled, shuffledHull->m_Vertices) == CoordinateSet3D(points, hull->m_Vertices);
        }
    }
    Check(isPropertyValid == true, "3D hull properties");
    Check(isMatchingBruteForce == true, "3D hull matches brute force");
    Check(isOrderInvariant == true, "3D hull is order invariant");

    // 球面上の多数の点（ほぼすべてが頂点）と float 版。
    const std::vector<DVec3> sphere = MakePoints3D(Distribution::Circle, 2000, random);
    const auto sphereHull = ComputeConvexHull3D<double>(sphere);
    Check(sphereHull.HasValue() == true && CheckHull3DProperties(sphere, *sphereHull) == true && sphereHull->m_Vertices.size() > 1900, "Sphere hull");
    std::vector<Vec3> floatPoints;
    for (const DVec3& p : MakePoints3D(Distribution::Uniform, 200, random))
    {
        floatPoints.push_back(Vec3{static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)});
    }
    const auto floatHull = ComputeConvexHull3D<float>(floatPoints);
    bool isFloatValid = floatHull.HasValue() == true && floatHull->m_Dimension == HullDimension::Polyhedron;
    if (isFloatValid == true)
    {
        for (std::uint32_t f = 0; f < floatHull->m_Triangles.GetFaceCount(); ++f)
        {
            const auto face = floatHull->m_Triangles.GetFace(f);
            for (const Vec3& p : floatPoints)
            {
                isFloatValid = isFloatValid && ExactOrient3D<float>(floatPoints[face[0]], floatPoints[face[1]], floatPoints[face[2]], p) <= 0;
            }
        }
    }
    Check(isFloatValid == true, "Float 3D hull");
}

// ---------------------------------------------------------------------------------------------------------------------
// CG06: Convex Clipping
// ---------------------------------------------------------------------------------------------------------------------

double PolygonArea(const std::vector<DVec2>& polygon)
{
    double twiceArea = 0;
    for (std::size_t i = 0; i < polygon.size(); ++i)
    {
        const DVec2& a = polygon[i];
        const DVec2& b = polygon[(i + 1) % polygon.size()];
        twiceArea += a.x * b.y - a.y * b.x;
    }
    return twiceArea / 2;
}

void TestPolygonClipping()
{
    const std::vector<DVec2> square{DVec2{0, 0}, DVec2{1, 0}, DVec2{1, 1}, DVec2{0, 1}};
    // x <= 0.5 を残す（直線 (0.5, 0) → (0.5, 1) の左側）。
    const auto half = ClipConvexPolygonByHalfPlane<double>(square, DVec2{0.5, 0}, DVec2{0.5, 1});
    Check(half.HasValue() == true && *half == std::vector<DVec2>{DVec2{0, 0}, DVec2{0.5, 0}, DVec2{0.5, 1}, DVec2{0, 1}}, "Half-plane clip");
    // 対角線（頂点を通る）: 交点を作らず、頂点を重複させない。
    const auto diagonal = ClipConvexPolygonByHalfPlane<double>(square, DVec2{0, 0}, DVec2{1, 1});
    Check(diagonal.HasValue() == true && *diagonal == std::vector<DVec2>{DVec2{0, 0}, DVec2{1, 1}, DVec2{0, 1}}, "Clip through vertices");
    // 頂点で接する直線（外側）と、辺に沿う直線。
    const auto touching = ClipConvexPolygonByHalfPlane<double>(square, DVec2{0, 2}, DVec2{2, 0});
    Check(touching.HasValue() == true && touching->empty() == true, "Touching at vertex gives empty");
    const auto alongEdgeInside = ClipConvexPolygonByHalfPlane<double>(square, DVec2{0, 0}, DVec2{1, 0});
    Check(alongEdgeInside.HasValue() == true && *alongEdgeInside == square, "Edge-aligned clip keeps polygon");
    const auto alongEdgeOutside = ClipConvexPolygonByHalfPlane<double>(square, DVec2{1, 0}, DVec2{0, 0});
    Check(alongEdgeOutside.HasValue() == true && alongEdgeOutside->empty() == true, "Edge-aligned clip from outside is empty");

    // 面積の保存: 直線の両側で切った面積の和が元の面積に一致する。
    std::mt19937_64 random(99);
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    bool isAreaConserved = true;
    bool isConvex = true;
    for (int trial = 0; trial < 200; ++trial)
    {
        std::vector<DVec2> cloud = MakePoints2D(Distribution::Uniform, 30, random);
        const auto hull = ComputeConvexHull2D<double>(cloud);
        const std::vector<DVec2> polygon = [&]()
        {
            std::vector<DVec2> result;
            for (const auto index : hull->m_Vertices)
            {
                result.push_back(cloud[index]);
            }
            return result;
        }();
        // 試行の一部では直線を多角形の頂点に通します（頂点通過の退化）。
        const DVec2 start = trial % 4 == 0 ? polygon[0] : DVec2{uniform(random), uniform(random)};
        const DVec2 end = trial % 8 == 0 ? polygon[polygon.size() / 2] : DVec2{uniform(random), uniform(random)};
        const auto left = ClipConvexPolygonByHalfPlane<double>(polygon, start, end);
        const auto right = ClipConvexPolygonByHalfPlane<double>(polygon, end, start);
        if (left.HasValue() == false || right.HasValue() == false)
        {
            isAreaConserved = false;
            continue;
        }
        isAreaConserved = isAreaConserved && Near(PolygonArea(*left) + PolygonArea(*right), PolygonArea(polygon), 1e-12);
        for (const auto* pClipped : {&*left, &*right})
        {
            for (std::size_t i = 0; i < pClipped->size(); ++i)
            {
                // 交点は近似なので、凸性は外積の符号で許容値付きに確認します。
                const DVec2& a = (*pClipped)[i];
                const DVec2& b = (*pClipped)[(i + 1) % pClipped->size()];
                const DVec2& c = (*pClipped)[(i + 2) % pClipped->size()];
                isConvex = isConvex && (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x) >= -1e-14;
            }
        }
    }
    Check(isAreaConserved == true, "Clipped areas sum to original");
    Check(isConvex == true, "Clipped polygons stay convex");

    // 凸多角形同士の切り取り。
    const std::vector<DVec2> shifted{DVec2{0.5, 0.5}, DVec2{1.5, 0.5}, DVec2{1.5, 1.5}, DVec2{0.5, 1.5}};
    const auto overlap = ClipConvexPolygonByConvexPolygon<double>(square, shifted);
    Check(overlap.HasValue() == true && Near(PolygonArea(*overlap), 0.25, 1e-15), "Convex polygon intersection");
    const std::vector<DVec2> far{DVec2{5, 5}, DVec2{6, 5}, DVec2{6, 6}};
    const auto disjoint = ClipConvexPolygonByConvexPolygon<double>(square, far);
    Check(disjoint.HasValue() == true && disjoint->empty() == true, "Disjoint polygons");
    const std::vector<DVec2> flat{DVec2{0, 0}, DVec2{1, 1}, DVec2{2, 2}};
    Check(FailsWith(ClipConvexPolygonByConvexPolygon<double>(square, flat), GeometryStatus::DegenerateElement), "Degenerate clipper rejected");
    const std::vector<DVec2> tooShort{DVec2{0, 0}, DVec2{1, 0}};
    Check(FailsWith(ClipConvexPolygonByHalfPlane<double>(tooShort, DVec2{0, 0}, DVec2{1, 1}), GeometryStatus::DegenerateElement), "Short polygon rejected");
    Check(FailsWith(ClipConvexPolygonByHalfPlane<double>(square, DVec2{1, 1}, DVec2{1, 1}), GeometryStatus::InvalidArgument), "Degenerate line rejected");
    Check(FailsWith(ClipConvexPolygonByHalfPlane<double>(square, DVec2{0, 0}, DVec2{std::numeric_limits<double>::quiet_NaN(), 1}), GeometryStatus::NonFiniteInput), "Non-finite line rejected");

    const std::vector<Vec2> floatSquare{Vec2{0, 0}, Vec2{1, 0}, Vec2{1, 1}, Vec2{0, 1}};
    const auto floatClip = ClipConvexPolygonByHalfPlane<float>(floatSquare, Vec2{0.5f, 0}, Vec2{0.5f, 1});
    Check(floatClip.HasValue() == true && floatClip->size() == 4, "Float polygon clip");
}

ConvexPolyhedron<double> MakeCube()
{
    ConvexPolyhedron<double> cube;
    for (int i = 0; i < 8; ++i)
    {
        cube.m_Vertices.push_back(DVec3{static_cast<double>(i & 1), static_cast<double>((i >> 1) & 1), static_cast<double>((i >> 2) & 1)});
    }
    const std::array<std::array<std::uint32_t, 4>, 6> quads{{{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}};
    for (const auto& quad : quads)
    {
        cube.m_Faces.AddFace(quad);
    }
    return cube;
}

// 発散定理による体積です（各面を扇形に分割し、原点との符号付き四面体体積を足します）。
template<class T>
double PolyhedronVolume(const ConvexPolyhedron<T>& polyhedron)
{
    double volume = 0;
    for (std::uint32_t f = 0; f < polyhedron.m_Faces.GetFaceCount(); ++f)
    {
        const auto face = polyhedron.m_Faces.GetFace(f);
        for (std::size_t i = 1; i + 1 < face.size(); ++i)
        {
            const auto& a = polyhedron.m_Vertices[face[0]];
            const auto& b = polyhedron.m_Vertices[face[i]];
            const auto& c = polyhedron.m_Vertices[face[i + 1]];
            volume += (static_cast<double>(a[0]) * (static_cast<double>(b[1]) * c[2] - static_cast<double>(b[2]) * c[1]) - static_cast<double>(a[1]) * (static_cast<double>(b[0]) * c[2] - static_cast<double>(b[2]) * c[0]) + static_cast<double>(a[2]) * (static_cast<double>(b[0]) * c[1] - static_cast<double>(b[1]) * c[0])) / 6.0;
        }
    }
    return volume;
}

// 切断結果の位相: 空でなければ閉じた向き付き多様体（Euler 標数 2）で、出所の配列の長さが一致する。
bool CheckClosedPolyhedron(const ConvexPolyhedronClipResult<double>& result)
{
    const auto& polyhedron = result.m_Polyhedron;
    if (polyhedron.m_Faces.GetFaceCount() == 0)
    {
        return polyhedron.m_Vertices.empty() == true;
    }
    const auto report = AnalyzeTopology(static_cast<std::uint32_t>(polyhedron.m_Vertices.size()), polyhedron.m_Faces);
    return report.HasValue() == true && report->m_Class == SurfaceClass::ClosedManifold && report->m_EulerCharacteristic == 2 && report->m_IsolatedVertexCount == 0 && result.m_FaceSource.size() == polyhedron.m_Faces.GetFaceCount() && result.m_VertexSource.size() == polyhedron.m_Vertices.size();
}

void TestPolyhedronClipping()
{
    const ConvexPolyhedron<double> cube = MakeCube();
    Check(Near(PolyhedronVolume(cube), 1.0, 1e-15), "Cube volume");

    // z <= 0.5 を残す（平面の法線 +z 側を切り落とす）。
    const auto lower = ClipConvexPolyhedron<double>(cube, DVec3{0, 0, 0.5}, DVec3{1, 0, 0.5}, DVec3{0, 1, 0.5});
    Check(lower.HasValue() == true && CheckClosedPolyhedron(*lower) == true && Near(PolyhedronVolume(lower->m_Polyhedron), 0.5, 1e-15), "Cube cut in half");
    if (lower.HasValue() == true)
    {
        const auto& sources = lower->m_FaceSource;
        Check(lower->m_HasCap == true && lower->m_Polyhedron.m_Faces.GetFaceCount() == 6 && std::count(sources.begin(), sources.end(), CapFaceSource) == 1 && std::find(sources.begin(), sources.end(), 1u) == sources.end(), "Cut face sources");
        Check(std::count(lower->m_VertexSource.begin(), lower->m_VertexSource.end(), VertexIndex::InvalidValue) == 4 && lower->m_Polyhedron.m_Vertices.size() == 8, "Cut vertex sources");
    }

    // 4 頂点を通る対角面 x = y（交点なし、cap は元の頂点だけ）。
    const auto diagonal = ClipConvexPolyhedron<double>(cube, DVec3{0, 0, 0}, DVec3{1, 1, 0}, DVec3{0, 0, 1});
    Check(diagonal.HasValue() == true && CheckClosedPolyhedron(*diagonal) == true && Near(PolyhedronVolume(diagonal->m_Polyhedron), 0.5, 1e-15) && diagonal->m_Polyhedron.m_Vertices.size() == 6 && diagonal->m_Polyhedron.m_Faces.GetFaceCount() == 5, "Cut through four vertices");
    Check(diagonal.HasValue() == true && std::count(diagonal->m_VertexSource.begin(), diagonal->m_VertexSource.end(), VertexIndex::InvalidValue) == 0, "Vertex-passing cut creates no new vertices");

    // 1 頂点を通り反対側の 3 頂点を残す斜めの面（頂点 1 だけ通る）: x + y + z <= 1 の側。
    const auto corner = ClipConvexPolyhedron<double>(cube, DVec3{1, 0, 0}, DVec3{0, 1, 0}, DVec3{0, 0, 1});
    Check(corner.HasValue() == true && CheckClosedPolyhedron(*corner) == true && Near(PolyhedronVolume(corner->m_Polyhedron), 1.0 / 6.0, 1e-15) && corner->m_Polyhedron.m_Vertices.size() == 4, "Cut through three vertices leaves a tetrahedron");

    // 接するだけ（角で外側に接する平面）、面と一致する平面、全体が切り落とされる平面。
    const auto touching = ClipConvexPolyhedron<double>(cube, DVec3{3, 0, 0}, DVec3{0, 3, 0}, DVec3{0, 0, 3});
    Check(touching.HasValue() == true && touching->m_HasCap == false && touching->m_Polyhedron.m_Faces.GetFaceCount() == 6, "Plane touching corner keeps cube");
    const auto outside = ClipConvexPolyhedron<double>(cube, DVec3{2, 1, 1}, DVec3{1, 2, 1}, DVec3{1, 1, 2});
    Check(outside.HasValue() == true && outside->m_HasCap == false && Near(PolyhedronVolume(outside->m_Polyhedron), 1.0, 1e-15), "Plane outside keeps cube");
    const auto topFace = ClipConvexPolyhedron<double>(cube, DVec3{0, 0, 1}, DVec3{1, 0, 1}, DVec3{0, 1, 1});
    Check(topFace.HasValue() == true && topFace->m_HasCap == false && Near(PolyhedronVolume(topFace->m_Polyhedron), 1.0, 1e-15), "Plane on top face keeps cube");
    const auto removeAll = ClipConvexPolyhedron<double>(cube, DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0, 1, 0});
    Check(removeAll.HasValue() == true && removeAll->m_Polyhedron.m_Faces.GetFaceCount() == 0 && removeAll->m_Polyhedron.m_Vertices.empty() == true, "Plane on bottom face removes everything");
    const auto edgeTouch = ClipConvexPolyhedron<double>(cube, DVec3{1, 0, 1}, DVec3{2, 0, 0}, DVec3{1, 1, 1});
    Check(edgeTouch.HasValue() == true && edgeTouch->m_HasCap == false && Near(PolyhedronVolume(edgeTouch->m_Polyhedron), 1.0, 1e-15), "Plane touching edge keeps cube");

    // 体積の保存（平面の両側）と位相: 乱数の凸多面体（凸包）を乱数の平面で切ります。一部は頂点を通る平面です。
    std::mt19937_64 random(7);
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    bool isVolumeConserved = true;
    bool isClosed = true;
    bool isSourceValid = true;
    for (int trial = 0; trial < 150; ++trial)
    {
        const std::vector<DVec3> cloud = MakePoints3D(trial % 3 == 0 ? Distribution::IntegerGrid : Distribution::Uniform, 40, random);
        const auto hull = ComputeConvexHull3D<double>(cloud);
        if (hull.HasValue() == false || hull->m_Dimension != HullDimension::Polyhedron)
        {
            continue;
        }
        // 凸包の頂点だけに詰めた凸多面体にします（内部点を孤立頂点として残さないため）。
        ConvexPolyhedron<double> polyhedron;
        std::vector<std::uint32_t> remap(cloud.size(), 0);
        for (const auto index : hull->m_Vertices)
        {
            remap[index] = static_cast<std::uint32_t>(polyhedron.m_Vertices.size());
            polyhedron.m_Vertices.push_back(cloud[index]);
        }
        polyhedron.m_Faces = hull->m_Triangles;
        for (auto& index : polyhedron.m_Faces.m_Indices)
        {
            index = remap[index];
        }
        const double volume = PolyhedronVolume(polyhedron);
        DVec3 a{uniform(random), uniform(random), uniform(random)};
        DVec3 b{uniform(random), uniform(random), uniform(random)};
        DVec3 c{uniform(random), uniform(random), uniform(random)};
        if (trial % 3 == 0)
        {
            // 格子点の入力では整数座標の平面にして、頂点・辺を通る退化を多く起こします。
            a = DVec3{std::round(a.x * 3), std::round(a.y * 3), std::round(a.z * 3)};
            b = DVec3{std::round(b.x * 3), std::round(b.y * 3), std::round(b.z * 3)};
            c = DVec3{std::round(c.x * 3), std::round(c.y * 3), std::round(c.z * 3)};
        }
        if (AreCollinear3D<double>(a, b, c) == true)
        {
            continue;
        }
        const auto below = ClipConvexPolyhedron<double>(polyhedron, a, b, c);
        const auto above = ClipConvexPolyhedron<double>(polyhedron, a, c, b);
        if (below.HasValue() == false || above.HasValue() == false)
        {
            std::printf("  clip failed trial %d status %d/%d\n", trial, below.HasValue() ? -1 : static_cast<int>(below.GetError().m_Status), above.HasValue() ? -1 : static_cast<int>(above.GetError().m_Status));
            isClosed = false;
            continue;
        }
        isVolumeConserved = isVolumeConserved && Near(PolyhedronVolume(below->m_Polyhedron) + PolyhedronVolume(above->m_Polyhedron), volume, 1e-12);
        if (CheckClosedPolyhedron(*below) == false || CheckClosedPolyhedron(*above) == false)
        {
            std::printf("  not closed trial %d (%d %d)\n", trial, CheckClosedPolyhedron(*below) ? 1 : 0, CheckClosedPolyhedron(*above) ? 1 : 0);
            isClosed = false;
        }
        for (const auto* pResult : {&*below, &*above})
        {
            for (const std::uint32_t source : pResult->m_FaceSource)
            {
                isSourceValid = isSourceValid && (source == CapFaceSource || source < polyhedron.m_Faces.GetFaceCount());
            }
        }
    }
    Check(isVolumeConserved == true, "Polyhedron volumes sum to original");
    Check(isClosed == true, "Clipped polyhedra are closed manifolds");
    Check(isSourceValid == true, "Face sources are valid");

    // 連続した切断（立方体の 8 つの角を落とす）でも閉じたままで、体積が既知解に一致する。
    ConvexPolyhedron<double> current = cube;
    bool isSequenceClosed = true;
    for (int cornerIndex = 0; cornerIndex < 8; ++cornerIndex)
    {
        const DVec3 p{static_cast<double>(cornerIndex & 1), static_cast<double>((cornerIndex >> 1) & 1), static_cast<double>((cornerIndex >> 2) & 1)};
        // 角 p から各軸方向に 0.25 の 3 点を通る平面で、角を含む側を切り落とします。
        const double sx = p.x == 0 ? 0.25 : 0.75;
        const double sy = p.y == 0 ? 0.25 : 0.75;
        const double sz = p.z == 0 ? 0.25 : 0.75;
        const DVec3 a{sx, p.y, p.z};
        DVec3 b{p.x, sy, p.z};
        DVec3 c{p.x, p.y, sz};
        if (ExactOrient3D<double>(a, b, c, p) < 0)
        {
            std::swap(b, c);
        }
        const auto clipped = ClipConvexPolyhedron<double>(current, a, b, c);
        if (clipped.HasValue() == false)
        {
            isSequenceClosed = false;
            break;
        }
        isSequenceClosed = isSequenceClosed && CheckClosedPolyhedron(*clipped) == true;
        current = clipped->m_Polyhedron;
    }
    // 各角で 1 辺 0.25 の直角四面体（体積 0.25^3 / 6）を 8 個取り除きます。
    Check(isSequenceClosed == true && Near(PolyhedronVolume(current), 1.0 - 8.0 * 0.25 * 0.25 * 0.25 / 6.0, 1e-14) && current.m_Faces.GetFaceCount() == 14, "Sequential corner cuts");

    // 失敗。
    Check(FailsWith(ClipConvexPolyhedron<double>(cube, DVec3{0, 0, 0}, DVec3{1, 1, 1}, DVec3{2, 2, 2}), GeometryStatus::DegenerateElement), "Collinear plane points rejected");
    ConvexPolyhedron<double> broken = cube;
    broken.m_Faces.m_Indices[0] = 99;
    Check(FailsWith(ClipConvexPolyhedron<double>(broken, DVec3{0, 0, 0.5}, DVec3{1, 0, 0.5}, DVec3{0, 1, 0.5}), GeometryStatus::IndexOutOfRange), "Bad face index rejected");
    ConvexPolyhedron<double> nonFinite = cube;
    nonFinite.m_Vertices[3].y = std::numeric_limits<double>::quiet_NaN();
    Check(FailsWith(ClipConvexPolyhedron<double>(nonFinite, DVec3{0, 0, 0.5}, DVec3{1, 0, 0.5}, DVec3{0, 1, 0.5}), GeometryStatus::NonFiniteInput), "Non-finite vertex rejected");

    // float 版。
    ConvexPolyhedron<float> floatCube;
    for (const DVec3& v : cube.m_Vertices)
    {
        floatCube.m_Vertices.push_back(Vec3{static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)});
    }
    floatCube.m_Faces = cube.m_Faces;
    const auto floatCut = ClipConvexPolyhedron<float>(floatCube, Vec3{0, 0, 0.25f}, Vec3{1, 0, 0.25f}, Vec3{0, 1, 0.25f});
    Check(floatCut.HasValue() == true && Near(PolyhedronVolume(floatCut->m_Polyhedron), 0.25, 1e-7), "Float polyhedron cut");
}
}

int main()
{
    TestConvexHull2D();
    TestConvexHull3D();
    TestPolygonClipping();
    TestPolyhedronClipping();
    if (g_FailureCount != 0)
    {
        std::printf("%d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("GeometryConvexHull tests passed\n");
    return 0;
}
