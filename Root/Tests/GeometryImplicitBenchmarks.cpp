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
using Clock = std::chrono::steady_clock;
double Milliseconds(Clock::time_point t)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}
}
int main()
{
    auto a = Box();
    auto start = Clock::now();
    for (int i = 0; i < 100; ++i)
    {
        auto query = QueryRegion(a, V{});
        Check(query.HasValue() && query->m_Region == Region::Inside);
    }
    std::printf("100 regions ms=%.4f\n", Milliseconds(start));
    for (auto op : {SolidOperation::Union, SolidOperation::Intersection, SolidOperation::Difference})
    {
        start = Clock::now();
        auto m = MeshBoolean(a, Box(V{1, 0, 0}), op);
        Check(m.HasValue());
        Closed(*m);
        std::printf("boolean %d volume=%.5f faces=%zu ms=%.4f\n", static_cast<int>(op), Volume(*m), m->m_Faces.size(),
                    Milliseconds(start));
    }
    for (unsigned n : {8u, 16u, 24u})
    {
        auto seeds = Seeds(n);
        for (auto method : {DistanceMethod::Marching, DistanceMethod::Sweeping})
        {
            start = Clock::now();
            auto distance = PropagateDistance(seeds, method);
            Check(distance.HasValue());
            std::printf("distance %u %d error=%.6g ms=%.4f\n", n, static_cast<int>(method),
                        distance->m_Distance.back() - std::sqrt(3.0), Milliseconds(start));
        }
        auto grid = SampleField([](V p) { return p.Length() - 1; }, {-1.5, -1.5, -1.5}, 3.0 / n, n);
        Check(grid.HasValue());
        start = Clock::now();
        auto sphere = MarchingCubes(*grid);
        Check(sphere.HasValue());
        std::printf("MC %u error=%.7g faces=%zu ms=%.4f\n", n, SphereError(sphere->m_Mesh), sphere->m_Mesh.m_Faces.size(),
                    Milliseconds(start));
        start = Clock::now();
        auto dual = DualContouring(*grid, {}, n != 24);
        Check(dual.HasValue());
        std::printf("DC %u error=%.7g residual=%.7g nodes=%zu ms=%.4f\n", n, SphereError(dual->m_Mesh), dual->m_MaxQefResidual,
                    dual->m_VisitedNodes, Milliseconds(start));
        if (n == 8)
        {
            continue;
        }
        for (bool noisy : {false, true})
        {
            auto cloud = SphereCloud(noisy);
            start = Clock::now();
            auto reconstruction = ReconstructPoisson(cloud, {-1.5, -1.5, -1.5}, 3.0 / n, n);
            Check(reconstruction.HasValue());
            std::printf("Poisson %u samples=%zu error=%.7g faces=%zu ms=%.4f\n", n, cloud.size(),
                        SphereError(reconstruction->m_Mesh), reconstruction->m_Mesh.m_Faces.size(), Milliseconds(start));
        }
    }
}
