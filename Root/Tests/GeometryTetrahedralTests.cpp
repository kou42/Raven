#include "Raven/Geometry/Tetrahedral/Tetrahedral3D.h"
#include "Raven/Geometry/ConvexHull/ConvexHull3D.h"
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Math/Geometry/TetrahedronQuality.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <set>

namespace
{
using namespace Raven::geometry;
using V = Raven::math::DVec3;
using Id = std::uint32_t;
using Points = std::vector<V>;
using Faces = std::vector<TetFace>;

void Check(bool ok, const char* pLabel)
{
    if (ok == false)
    {
        std::fprintf(stderr, "FAIL %s\n", pLabel);
        std::exit(1);
    }
}

void Verify(const Points& input)
{
    auto result = BuildDelaunay3D(input);
    Check(result.HasValue(), "Delaunay");
    const auto& mesh = result->m_Mesh;
    const auto& p = mesh.m_Points;
    std::set<Id> used;
    std::size_t exterior = 0;
    for (Id i = 0; i < mesh.m_Cells.size(); ++i)
    {
        const auto t = mesh.m_Cells[i];
        used.insert(t.begin(), t.end());
        auto [a, b, c, d] = t;
        Check(ExactOrient3D(p[a], p[b], p[c], p[d]) > 0, "positive");
        for (const auto& x : p)
        {
            Check(ExactPowerTest3D(p[a], 0., p[b], 0., p[c], 0., p[d], 0., x, 0.) <= 0, "empty sphere");
        }
        for (Id j : mesh.m_Neighbors[i])
        {
            if (j == UINT32_MAX)
            {
                ++exterior;
            }
            else
            {
                const auto& n = mesh.m_Neighbors[j];
                Check(std::count(n.begin(), n.end(), i) == 1, "reciprocal");
            }
        }
    }
    Check(used.size() == p.size() && exterior == mesh.m_Boundary.size(), "coverage");
    const auto hull = ComputeConvexHull3D<double>(p);
    Check(hull.HasValue(), "convex hull");
    double volume = 0;
    for (Id i = 0; i < hull->m_Triangles.GetFaceCount(); ++i)
    {
        const auto f = hull->m_Triangles.GetFace(i);
        volume += V::Dot(p[f[0]], V::Cross(p[f[1]], p[f[2]])) / 6;
    }
    Check(std::abs(volume - mesh.m_Volume) < 1e-9, "hull volume");
}

void Cube(Points& p, Faces& faces, double lo, double hi)
{
    const auto offset = static_cast<Id>(p.size());
    for (int i = 0; i < 8; ++i)
    {
        p.emplace_back(i & 1 ? hi : lo, i & 2 ? hi : lo, i & 4 ? hi : lo);
    }
    for (auto f : Faces{{0, 2, 1},
                        {1, 2, 3},
                        {4, 5, 6},
                        {5, 7, 6},
                        {0, 1, 4},
                        {1, 5, 4},
                        {2, 6, 3},
                        {3, 6, 7},
                        {0, 4, 2},
                        {2, 4, 6},
                        {1, 3, 5},
                        {3, 7, 5}})
    {
        for (auto& i : f)
        {
            i += offset;
        }
        faces.push_back(f);
    }
}

void TestVolume()
{
    Points p;
    Faces faces;
    Cube(p, faces, 0, 4);
    Verify(p);
    const auto duplicate = p.front();
    p.push_back(duplicate);
    auto merged = BuildDelaunay3D(p);
    Check(merged.HasValue() && merged->m_DuplicateCount == 1 && merged->m_InputToVertex.back().m_Value == 0, "duplicate");
    p.pop_back();
    Check(BuildDelaunay3D(std::span<const V>(p).first(4)).HasValue() == false, "coplanar");
    Check(*LocateTet(merged->m_Mesh, V{2, 2, 2}) != UINT32_MAX && *LocateTet(merged->m_Mesh, V{6, 2, 2}) == UINT32_MAX, "location");
    std::mt19937 rng(33);
    std::uniform_real_distribution<double> d(-1, 1);
    for (int run = 0; run < 8; ++run)
    {
        Points cloud;
        for (int i = 0; i < 26; ++i)
        {
            cloud.emplace_back(d(rng), d(rng), d(rng));
        }
        Verify(cloud);
    }
    p.push_back(V{2, 2, 0});
    p.push_back(V{0, 2, 0});
    p.push_back(V{2, 2, 2});
    Verify(p);
}

void TestPlc()
{
    Points p;
    Faces faces;
    Cube(p, faces, 0, 4);
    Cube(p, faces, 1, 3);
    auto location = [&](V x, SolidLocation expected) {
        auto actual = ClassifyClosedSurface(p, faces, x);
        Check(actual.HasValue() && *actual == expected, "CG53 parity");
    };
    location(V{0, 0, 0}, SolidLocation::Boundary);
    location(V{1, 2, 2}, SolidLocation::Boundary);
    location(V{2, 2, 2}, SolidLocation::Outside);
    location(V{0.5, 2, 2}, SolidLocation::Inside);
    location(V{6, 2, 2}, SolidLocation::Outside);
    auto hollow = RecoverPlc(p, faces, 32);
    Check(hollow.HasValue() && std::abs(hollow->m_Volume - 56) < 1e-10, "hole");
    Check(*LocateTet(*hollow, V{2, 2, 2}) == UINT32_MAX, "no tetrahedron in hole");
    auto invalid = faces;
    invalid[0][0] = UINT32_MAX;
    Check(ClassifyClosedSurface(p, invalid, V{0, 0, 0}).HasValue() == false, "bad face");
    faces.pop_back();
    Check(RecoverPlc(p, faces).HasValue() == false, "open");
    p = {V{0, 0, 0}, V{2, 0, 0}, V{2, 2, 0}, V{0, 2, 0}, V{0, 0, 2}, V{2, 0, 2}, V{2, 2, 2}, V{0, 2, 2}, V{1, 1, 1}};
    faces = {{0, 2, 1}, {0, 3, 2}, {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7},
             {2, 7, 6}, {3, 0, 4}, {3, 4, 7}, {4, 5, 8}, {5, 6, 8}, {6, 7, 8}, {7, 4, 8}};
    Check(RecoverPlc(p, faces, 0).HasValue() == false, "recovery budget");
    auto dent = RecoverPlc(p, faces, 32);
    Check(dent.HasValue() && std::abs(dent->m_Volume - 20.0 / 3) < 1e-10, "concave");
    Check(*LocateTet(*dent, V{1, 1, 1.5}) == UINT32_MAX, "outside dent");
}

void TestFlips()
{
    Points p{V{0, 0, 0}, V{3, 0, 0}, V{0, 3, 0}, V{1, 1, 1}, V{1, 1, -1}};
    auto mesh = BuildTetMesh(p, std::vector<TetVertices>{{0, 1, 2, 3}, {0, 2, 1, 4}});
    Check(mesh.HasValue(), "pair");
    auto three = FlipTets(*mesh, std::array{0u, 1u});
    Check(three.HasValue() && three->m_Cells.size() == 3 && three->m_Volume == mesh->m_Volume, "2-3");
    auto two = FlipTets(*three, std::array{0u, 1u, 2u});
    Check(two.HasValue() && two->m_Boundary.size() == 6, "3-2");
    Check(FlipTets(*mesh, std::array{0u, 0u}).HasValue() == false, "invalid cavity");
    p[4] = V{9, 9, -1};
    const auto nonconvex = BuildTetMesh(p, std::vector<TetVertices>{{0, 1, 2, 3}, {0, 2, 1, 4}});
    Check(nonconvex.HasValue() && FlipTets(*nonconvex, std::array{0u, 1u}).HasValue() == false, "blocked flip");
    Check(BuildTetMesh(p, std::vector<TetVertices>{{0, 2, 1, 3}}).HasValue() == false, "inverted");
    p = {V{0, 0, -1}, V{0, 0, 1}, V{1, 0, 0}, V{0, 1, 0}, V{-1, 0, 0}, V{0, -1, 0}};
    auto oct = BuildTetMesh(p, std::vector<TetVertices>{{0, 1, 2, 3}, {0, 1, 3, 4}, {0, 1, 4, 5}, {0, 1, 5, 2}});
    Check(oct.HasValue() && FlipTets(*oct, std::array{0u, 1u, 2u, 3u}).HasValue(), "4-4");
}

void TestQuality()
{
    Points p{V{0, 0, 0}, V{1, 0, 0}, V{0, 1, 0}, V{0, 0, 1}};
    auto input = BuildDelaunay3D(p);
    TetRefinement options;
    Check(RefineTets(TetMesh{}).HasValue() == false, "empty refinement");
    options.m_MaxSteiner = 0;
    options.m_MaxRadiusEdge = 0.8;
    Check(RefineTets(input->m_Mesh, options)->m_Stop == TetStop::PointLimit, "radius edge limit");
    options.m_MaxRadiusEdge = 2;
    options.m_MinAngleRadians = 1;
    Check(RefineTets(input->m_Mesh, options)->m_Stop == TetStop::PointLimit, "dihedral limit");
    options.m_MinAngleRadians = 0;
    options.m_MaxEdgeLength = [](const V&) { return 0.0; };
    Check(RefineTets(input->m_Mesh, options).HasValue() == false, "invalid size field");
    options.m_MaxEdgeLength = [](const V&) { return 1.01; };
    Check(RefineTets(input->m_Mesh, options)->m_Stop == TetStop::PointLimit, "point limit");
    options.m_MaxSteiner = 20;
    auto fine = RefineTets(input->m_Mesh, options);
    Check(fine.HasValue() && fine->m_Stop == TetStop::TargetReached && fine->m_Updates > 0 &&
              std::abs(fine->m_Mesh.m_Volume - 1.0 / 6) < 1e-12,
          "refinement");
    for (auto t : fine->m_Mesh.m_Cells)
    {
        for (Id a : t)
        {
            for (Id b : t)
            {
                Check((fine->m_Mesh.m_Points[a] - fine->m_Mesh.m_Points[b]).Length() <= 1.01, "size field");
            }
        }
    }
    Check(ImproveSlivers(input->m_Mesh, 2, 1)->m_Stop == TetStop::Stalled, "unreachable quality");
    p.emplace_back(0.25, 0.25, 0.001);
    auto flat = BuildDelaunay3D(p);
    Check(ImproveSlivers(flat->m_Mesh, 0.1, 0.01, 0)->m_Stop == TetStop::IterationLimit, "iteration cap");
    auto better = ImproveSlivers(flat->m_Mesh, 0.1, 0.01);
    Check(better.HasValue() && better->m_Stop == TetStop::TargetReached && better->m_Updates > 0, "sliver");
    for (auto t : better->m_Mesh.m_Cells)
    {
        const auto& v = better->m_Mesh.m_Points;
        const auto metric = Raven::math::geometry::EvaluateTetrahedronQuality(v[t[0]], v[t[1]], v[t[2]], v[t[3]]);
        Check(metric.has_value() && metric->m_MinDihedralAngle >= 0.1 && metric->m_MinScaledJacobian >= 0.01, "quality reached");
    }
    Check(std::equal(p.begin(), p.begin() + 4, better->m_Mesh.m_Points.begin()), "boundary fixed");
}
}

int main()
{
    TestVolume();
    TestFlips();
    TestPlc();
    TestQuality();
    std::puts("GeometryTetrahedralTests passed");
}
