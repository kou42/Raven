#include "Raven/Geometry/Weighted/RegularTriangulation3D.h"
#include "Raven/Geometry/Voronoi/Voronoi3D.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>

namespace
{
using namespace Raven::geometry;
using V = Raven::math::DVec3;

void Measure(const char* pLabel, auto run)
{
    std::vector<double> times;
    for (int i = 0; i <= 11; ++i)
    {
        const auto begin = std::chrono::steady_clock::now();
        const auto result = run();
        const auto end = std::chrono::steady_clock::now();
        if (result.HasValue() == false)
        {
            std::fprintf(stderr, "failed: %s\n", pLabel);
            std::exit(1);
        }
        if (i > 0)
        {
            times.push_back(std::chrono::duration<double, std::micro>(end - begin).count());
        }
    }
    std::sort(times.begin(), times.end());
    std::printf("%s us %.1f %.1f %.1f\n", pLabel, times[1], times[5], times[9]);
}
}

int main()
{
    ConvexPolyhedron<double> box;
    for (int i = 0; i < 8; ++i)
    {
        box.m_Vertices.emplace_back(double(i & 1), double((i >> 1) & 1), double((i >> 2) & 1));
    }
    for (auto f : std::vector<std::array<std::uint32_t, 4>>{
             {0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}})
    {
        box.m_Faces.AddFace(f);
    }
    const auto cell = MakeRegionCell3D(box);
    Measure("CG39", [&]() { return ClipCell3D(*cell, V{0.5, 0, 0}, V{0.5, 1, 0}, V{0.5, 0, 1}, 1); });
    std::vector<V> sites;
    std::vector<double> weights;
    std::mt19937 engine(40);
    std::uniform_real_distribution<double> sample(0, 1);
    for (int n : {32, 128})
    {
        while (sites.size() < static_cast<std::size_t>(n))
        {
            sites.emplace_back(sample(engine), sample(engine), sample(engine));
            weights.push_back(sample(engine) * 0.05);
        }
        auto base = BuildDelaunay3D(sites);
        if (base.HasValue() == false)
        {
            return 1;
        }
        std::printf("sites %d tets %zu\n", n, base->m_Mesh.m_Cells.size());
        Measure("CG38", [&]() { return ComputeVoronoi3D(*base); });
        Measure("CG41 regular", [&]() { return BuildRegular3D(sites, weights); });
        for (auto method : {CellSearch3D::AllPairs, CellSearch3D::KDTree})
        {
            std::printf("%s\n", method == CellSearch3D::KDTree ? "KDTree" : "AllPairs");
            auto ordinary = [&]() { return ComputeBoundedVoronoi3D(sites, box, method); };
            auto power = [&]() { return ComputePowerDiagram3D(sites, weights, box, method); };
            Measure("CG40", ordinary);
            Measure("CG41 bounded", power);
            std::printf("clips %zu %zu\n", ordinary()->m_ClipCount, power()->m_ClipCount);
        }
    }
}
