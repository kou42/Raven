#include "Raven/Geometry/Tetrahedral/Tetrahedral3D.h"
#include "Raven/Math/Geometry/TetrahedronQuality.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <random>

namespace
{
using namespace Raven::geometry;
using V = Raven::math::DVec3;
using Points = std::vector<V>;

void Measure(const char* pName, auto run)
{
    std::vector<double> times;
    for (int i = 0; i <= 11; ++i)
    {
        const auto begin = std::chrono::steady_clock::now();
        auto result = run();
        const auto end = std::chrono::steady_clock::now();
        if (result.HasValue() == false)
        {
            std::fprintf(stderr, "FAIL %s\n", pName);
            std::exit(1);
        }
        if (i > 0)
        {
            times.push_back(std::chrono::duration<double, std::micro>(end - begin).count());
        }
    }
    std::sort(times.begin(), times.end());
    std::printf("%s p10/50/90 us %.1f %.1f %.1f\n", pName, times[1], times[5], times[9]);
}

// 基準四面体は原点と各単位軸。各境界頂点の元の四面体の最近接面までの距離を測る。
void Quality(const TetMesh& mesh)
{
    const auto& p = mesh.m_Points;
    std::vector<double> angles;
    std::vector<double> jacobians;
    double error = 0;
    for (auto f : mesh.m_Boundary)
    {
        for (auto i : f)
        {
            const auto& x = p[i];
            const double distance =
                std::min({std::abs(x[0]), std::abs(x[1]), std::abs(x[2]), std::abs(x[0] + x[1] + x[2] - 1) / std::sqrt(3.0)});
            error = std::max(error, distance);
        }
    }
    for (auto t : mesh.m_Cells)
    {
        auto q = Raven::math::geometry::EvaluateTetrahedronQuality(p[t[0]], p[t[1]], p[t[2]], p[t[3]]);
        if (q.has_value() == false)
        {
            std::exit(1);
        }
        angles.push_back(q->m_MinDihedralAngle * 180 / std::numbers::pi);
        jacobians.push_back(q->m_MinScaledJacobian);
    }
    std::sort(angles.begin(), angles.end());
    std::sort(jacobians.begin(), jacobians.end());
    const auto mid = angles.size() / 2;
    std::printf("cells=%zu angle min/median %.4f %.4f J min/median %.6f %.6f volume %.10f boundary %.3g\n", angles.size(),
                angles.front(), angles[mid], jacobians.front(), jacobians[mid], mesh.m_Volume, error);
}
}

int main()
{
    std::mt19937 rng(33);
    std::uniform_real_distribution<double> d(-1, 1);
    Points cloud;
    for (int i = 0; i < 128; ++i)
    {
        cloud.emplace_back(d(rng), d(rng), d(rng));
    }
    Measure("CG33-128", [&]() { return BuildDelaunay3D(cloud); });
    auto volume = BuildDelaunay3D(cloud);
    const auto& mesh = volume->m_Mesh;
    std::printf("cells=%zu boundary=%zu\n", mesh.m_Cells.size(), mesh.m_Boundary.size());
    Measure("CG32", [&]() { return BuildTetMesh(mesh.m_Points, mesh.m_Cells); });
    Measure("Locate", [&]() { return LocateTet(mesh, V{0, 0, 0}); });
    while (cloud.size() < 1000)
    {
        cloud.emplace_back(d(rng), d(rng), d(rng));
    }
    Measure("CG33-1000", [&]() { return BuildDelaunay3D(cloud); });
    const Points pair{V{0, 0, 0}, V{3, 0, 0}, V{0, 3, 0}, V{1, 1, 1}, V{1, 1, -1}};
    const auto local = BuildTetMesh(pair, std::vector<TetVertices>{{0, 1, 2, 3}, {0, 2, 1, 4}});
    Measure("CG34", [&]() { return FlipTets(*local, std::array{0u, 1u}); });
    const Points dent{V{0, 0, 0}, V{2, 0, 0}, V{2, 2, 0}, V{0, 2, 0}, V{0, 0, 2}, V{2, 0, 2}, V{2, 2, 2}, V{0, 2, 2}, V{1, 1, 1}};
    const std::vector<TetFace> faces{{0, 2, 1}, {0, 3, 2}, {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7},
                                     {2, 7, 6}, {3, 0, 4}, {3, 4, 7}, {4, 5, 8}, {5, 6, 8}, {6, 7, 8}, {7, 4, 8}};
    Measure("CG35", [&]() { return RecoverPlc(dent, faces); });
    Measure("CG53", [&]() { return ClassifyClosedSurface(dent, faces, V{1, 1, 0.5}); });
    Points p{V{0, 0, 0}, V{1, 0, 0}, V{0, 1, 0}, V{0, 0, 1}};
    const auto simple = BuildDelaunay3D(p);
    TetRefinement options;
    options.m_MaxEdgeLength = [](const V&) { return 1.01; };
    Quality(simple->m_Mesh);
    Measure("CG36", [&]() { return RefineTets(simple->m_Mesh, options); });
    auto fine = RefineTets(simple->m_Mesh, options);
    Quality(fine->m_Mesh);
    p.emplace_back(0.25, 0.25, 0.001);
    auto flat = BuildDelaunay3D(p);
    Quality(flat->m_Mesh);
    Measure("CG37", [&]() { return ImproveSlivers(flat->m_Mesh, 0.1, 0.01); });
    auto better = ImproveSlivers(flat->m_Mesh, 0.1, 0.01);
    Quality(better->m_Mesh);
    if (fine->m_Stop != TetStop::TargetReached || better->m_Stop != TetStop::TargetReached)
    {
        return 1;
    }
}
