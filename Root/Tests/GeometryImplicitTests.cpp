#include "Raven/Geometry/Implicit/ImplicitGeometry.h"
#include "Raven/Geometry/Topology/TopologyValidation.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <source_location>
#include <chrono>

using namespace Raven::geometry;
namespace
{
using V = Raven::math::DVec3;
using Mesh = ProcessingMesh;
void Check(bool ok, std::source_location line = std::source_location::current())
{
    if (ok == false)
    {
        std::fprintf(stderr, "Failed line %u\n", line.line());
        std::exit(1);
    }
}
Mesh Box(V shift = {})
{
    auto tet = MeshPrimitive({}, 1);
    Check(tet.HasValue());
    Mesh m;
    m.m_Points = tet->m_Points;
    m.m_Faces = tet->m_Boundary;
    for (auto& p : m.m_Points)
    {
        p = p + shift;
    }
    return m;
}
double Volume(const Mesh& m)
{
    auto& p = m.m_Points;
    double volume = 0;
    for (auto f : m.m_Faces)
    {
        volume += V::Dot(p[f[0]], V::Cross(p[f[1]], p[f[2]])) / 6;
    }
    return volume;
}
void Closed(const Mesh& m)
{
    auto report = AnalyzeTopology(static_cast<unsigned>(m.m_Points.size()), PolygonList::FromTriangles(m.m_Faces));
    Check(report.HasValue() && report->m_IsClosed && report->m_IsManifold && report->m_IsConsistentlyOriented && Volume(m) > 0);
}
std::vector<OrientedSample> SphereCloud(bool noisy)
{
    std::vector<OrientedSample> points;
    for (int i = 0; i < 800; ++i)
    {
        double z = (i + 0.5) / 400 - 1;
        double r = std::sqrt(1 - z * z);
        V normal{r * std::cos(i * 2.39996323), r * std::sin(i * 2.39996323), z};
        if (noisy && z > 0.88)
        {
            continue;
        }
        points.push_back({normal * (noisy ? 1 + 0.02 * std::sin(5.7 * i) : 1.0), normal});
    }
    return points;
}
DistanceGrid Seeds(unsigned n)
{
    unsigned w = n + 1;
    DistanceGrid g{n, 1.0 / n, std::vector<double>(w * w * w, std::numeric_limits<double>::infinity())};
    g.m_Distance[0] = 0;
    return g;
}
double SphereError(const Mesh& m)
{
    double error = 0;
    for (auto x : m.m_Points)
    {
        error = std::max(error, std::abs(x.Length() - 1));
    }
    return error;
}
void Regions()
{
    auto a = Box();
    auto inside = QueryRegion(a, V{});
    Check(inside.HasValue() && inside->m_Region == Region::Inside && std::abs(inside->m_Winding - 1) < 1e-10);
    Check(QueryRegion(a, V{1, 0, 0})->m_Region == Region::Boundary);
    Check(QueryRegion(a, V{2, 0, 0})->m_Region == Region::Outside);
    Check(std::abs(*SurfaceDistance(a.m_Points, a.m_Faces, V{}) + 1) < 1e-10);
    for (auto& f : a.m_Faces)
    {
        std::swap(f[0], f[1]);
    }
    auto reversed = QueryRegion(a, V{});
    Check(reversed.HasValue() && reversed->m_Region == Region::Inside && reversed->m_Winding < 0);
    a.m_Faces.pop_back();
    Check(QueryRegion(a, V{})->m_Region == Region::Ambiguous);
}
void Distance()
{
    double prev = 10;
    for (unsigned n : {8u, 16u})
    {
        auto seeds = Seeds(n);
        auto a = PropagateDistance(seeds, DistanceMethod::Marching);
        auto b = PropagateDistance(seeds, DistanceMethod::Sweeping);
        Check(a.HasValue() && b.HasValue());
        for (size_t i = 0; i < a->m_Distance.size(); ++i)
        {
            Check(std::abs(a->m_Distance[i] - b->m_Distance[i]) < 1e-10);
        }
        double error = std::abs(a->m_Distance.back() - std::sqrt(3.0));
        Check(error < prev);
        prev = error;
        for (size_t i = 0; i < seeds.m_Distance.size(); i += n + 1)
        {
            seeds.m_Distance[i] = 0;
        }
        auto plane = PropagateDistance(seeds, DistanceMethod::Sweeping);
        Check(plane.HasValue());
        for (size_t i = 0; i < plane->m_Distance.size(); ++i)
        {
            Check(std::abs(plane->m_Distance[i] - double(i % (n + 1)) / n) < 1e-10);
            if (i % (n + 1) > 0)
            {
                Check(std::abs(n * (plane->m_Distance[i] - plane->m_Distance[i - 1]) - 1) < 1e-10);
            }
        }
    }
    auto bad = Seeds(3);
    bad.m_Distance[0] = -1;
    Check(PropagateDistance(bad, DistanceMethod::Marching).HasValue() == false);
}
void Boolean()
{
    auto a = Box();
    for (auto op : {SolidOperation::Union, SolidOperation::Intersection, SolidOperation::Difference})
    {
        auto result = MeshBoolean(a, Box(V{1, 0, 0}), op);
        Check(result.HasValue());
        Closed(*result);
        Check(std::abs(Volume(*result) - (op == SolidOperation::Union ? 12 : 4)) < 1e-8);
    }
    // 45 度回転した箱との積は、正方形の四隅を落とした八角柱。
    auto rotated = Box();
    for (auto& p : rotated.m_Points)
    {
        p = V{(p[0] - p[1]) / std::sqrt(2.0), (p[0] + p[1]) / std::sqrt(2.0), p[2]};
    }
    auto prism = MeshBoolean(a, rotated, SolidOperation::Intersection);
    Check(prism.HasValue());
    Closed(*prism);
    Check(std::abs(Volume(*prism) - 16 * (std::sqrt(2.0) - 1)) < 1e-8);
    auto touch = MeshBoolean(a, Box(V{2, 0, 0}), SolidOperation::Union);
    Check(touch.HasValue() && std::abs(Volume(*touch) - 16) < 1e-8);
    auto empty = MeshBoolean(a, a, SolidOperation::Difference);
    Check(empty.HasValue() && empty->m_Faces.empty());
    Check(MeshBoolean(a, Box(V{2, 2, 0}), SolidOperation::Union).HasValue() == false);
}
void Extraction()
{
    // 共有面の対角に負値が並ぶ。鞍点の符号が切り替わっても両側から同じ辺を接続する。
    for (double value : {-0.5, -2.0})
    {
        auto saddle = SampleField([](V) { return 1.0; }, V{}, 1, 4);
        Check(saddle.HasValue());
        saddle->m_Samples[1 + 5 + 2 * 25] = value;
        saddle->m_Samples[2 + 10 + 2 * 25] = value;
        auto surface = MarchingCubes(*saddle);
        Check(surface.HasValue());
        Closed(surface->m_Mesh);
    }
    double previous = 10;
    for (unsigned n : {8u, 16u})
    {
        auto grid = SampleField([](V p) { return p.Length() - 1; }, {-1.5, -1.5, -1.5}, 3.0 / n, n);
        Check(grid.HasValue());
        auto sphere = MarchingCubes(*grid);
        Check(sphere.HasValue());
        Closed(sphere->m_Mesh);
        double error = SphereError(sphere->m_Mesh);
        Check(error < previous);
        previous = error;
        for (size_t i = 0; i < sphere->m_Normals.size(); ++i)
        {
            Check(V::Dot(sphere->m_Normals[i], sphere->m_Mesh.m_Points[i]) > 0);
        }
        auto dense = DualContouring(*grid);
        auto dual = DualContouring(*grid, {}, true);
        Check(dense.HasValue() && dual.HasValue() && dense->m_Mesh.m_Faces.size() == dual->m_Mesh.m_Faces.size());
        Check(std::abs(Volume(dense->m_Mesh) - Volume(dual->m_Mesh)) < 1e-9);
        Check(dual.HasValue());
        Closed(dual->m_Mesh);
    }
    auto torus =
        SampleField([](V p) { return std::hypot(std::hypot(p[0], p[1]) - 0.85, p[2]) - 0.32; }, {-1.5, -1.5, -1.5}, 0.125, 24);
    Check(torus.HasValue());
    auto ring = MarchingCubes(*torus);
    Check(ring.HasValue());
    Closed(ring->m_Mesh);
    auto report =
        AnalyzeTopology(static_cast<unsigned>(ring->m_Mesh.m_Points.size()), PolygonList::FromTriangles(ring->m_Mesh.m_Faces));
    Check(report.HasValue() && report->m_EulerCharacteristic == 0);
    auto cube = SampleField([](V p) { return *PrimitiveDistance({}, p); }, {-1.5, -1.5, -1.5}, 0.1875, 16);
    Check(cube.HasValue());
    auto sharp = DualContouring(
        *cube,
        [](V x) {
            int j = 0;
            for (int k = 1; k < 3; ++k)
            {
                if (std::abs(x[k]) > std::abs(x[j]))
                {
                    j = k;
                }
            }
            V n{};
            n[j] = std::copysign(1.0, x[j]);
            return n;
        },
        true);
    Check(sharp.HasValue() && sharp->m_MaxQefResidual < 1e-6);
    Closed(sharp->m_Mesh);
    Check(std::abs(Volume(sharp->m_Mesh) - 8) < 1e-5);
    cube->m_Samples[0] = -1;
    Check(MarchingCubes(*cube).HasValue() == false);
}
void Poisson()
{
    for (bool noisy : {false, true})
    {
        auto surface = ReconstructPoisson(SphereCloud(noisy), {-1.5, -1.5, -1.5}, 0.1875, 16);
        Check(surface.HasValue());
        Closed(surface->m_Mesh);
        Check(SphereError(surface->m_Mesh) < 0.4);
    }
    Check(ReconstructPoisson({}, V{}, 1, 8).HasValue() == false);
}
}
int main()
{
    Regions();
    Distance();
    Boolean();
    Extraction();
    Poisson();
    std::puts("GeometryImplicitTests passed");
}
