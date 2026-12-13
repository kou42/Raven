#include "Raven/Geometry/Processing/SurfaceProcessing.h"
#include "Raven/Math/Geometry/ClosestPoint.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <source_location>
using namespace Raven::geometry;
namespace
{
using V = Raven::math::DVec3;
void Check(bool ok, std::source_location line = std::source_location::current())
{
    if (ok == false)
    {
        std::fprintf(stderr, "Failed line %u\n", line.line());
        std::exit(1);
    }
}
ProcessingMesh Octa()
{
    ProcessingMesh m;
    m.m_Points = {{1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (unsigned i = 0; i < 4; ++i)
    {
        m.m_Faces.push_back({i, (i + 1) % 4, 4});
        m.m_Faces.push_back({(i + 1) % 4, i, 5});
    }
    m.m_Values = {0, 2, 4, 6, 8, 10};
    m.m_Labels.assign(6, 7);
    return m;
}
ProcessingMesh Patch()
{
    ProcessingMesh m;
    m.m_Points = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}, {0, 0, 0.25}};
    m.m_Faces = {{0, 1, 4}, {1, 2, 4}, {2, 3, 4}, {3, 0, 4}};
    return m;
}
double Directed(const ProcessingMesh& a, const ProcessingMesh& b)
{
    auto& p = b.m_Points;
    double worst = 0;
    for (auto f : a.m_Faces)
    {
        auto x = a.m_Points[f[0]];
        auto y = a.m_Points[f[1]];
        auto z = a.m_Points[f[2]];
        for (auto q : {x, y, z, (x + y + z) * (1.0 / 3)})
        {
            double distance = 1e30;
            for (auto t : b.m_Faces)
            {
                auto hit = Raven::math::geometry::ClosestPointOnTriangle(q, p[t[0]], p[t[1]], p[t[2]]);
                distance = std::min(distance, (hit.m_Point - q).Length());
            }
            worst = std::max(worst, distance);
        }
    }
    return worst;
}
double Error(const ProcessingMesh& a, const ProcessingMesh& b)
{
    return std::max(Directed(a, b), Directed(b, a));
}
double Volume(const ProcessingMesh& m)
{
    double sum = 0;
    auto& p = m.m_Points;
    for (auto f : m.m_Faces)
    {
        sum += V::Dot(p[f[0]], V::Cross(p[f[1]], p[f[2]])) / 6;
    }
    return sum;
}
}
int main()
{
    auto m = Octa();
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i)
    {
        Check(EditSurface(m, {0, 1}, EdgeEdit::Split).HasValue());
    }
    std::printf("100 splits ms=%.4f\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    for (auto mode : {SmoothMode::Laplacian, SmoothMode::Taubin, SmoothMode::Cotangent})
    {
        auto patch = Patch();
        auto smooth = SmoothSurface(patch, mode);
        auto closed = SmoothSurface(m, mode);
        Check(smooth.HasValue() && closed.HasValue());
        double delta = 0;
        for (int i = 0; i < 4; ++i)
        {
            delta = std::max(delta, (smooth->m_Points[i] - patch.m_Points[i]).Length());
        }
        int flips = 0;
        for (auto f : m.m_Faces)
        {
            auto normal = [&](const ProcessingMesh& mesh) {
                auto& p = mesh.m_Points;
                return V::Cross(p[f[1]] - p[f[0]], p[f[2]] - p[f[0]]);
            };
            if (V::Dot(normal(m), normal(*closed)) <= 0)
            {
                ++flips;
            }
        }
        std::printf("smooth %d height=%.6f volume ratio=%.6f fixed=%.6g reversals=%d\n", static_cast<int>(mode),
                    smooth->m_Points[4][2], Volume(*closed) / Volume(m), delta, flips);
    }
    auto reduced = SimplifySurface(m, 6);
    Check(reduced.HasValue());
    std::printf("QEM faces=%zu sampled error=%.7g\n", reduced->m_Mesh.m_Faces.size(), Error(m, reduced->m_Mesh));
    auto uniform = RemeshSurface(m, 0.95, 32);
    Check(uniform.HasValue());
    std::vector<double> lengths;
    std::vector<double> angles;
    auto& mesh = uniform->m_Mesh;
    for (auto f : mesh.m_Faces)
    {
        for (int k = 0; k < 3; ++k)
        {
            auto a = mesh.m_Points[f[k]];
            auto x = mesh.m_Points[f[(k + 1) % 3]] - a;
            auto y = mesh.m_Points[f[(k + 2) % 3]] - a;
            lengths.push_back(x.Length());
            angles.push_back(std::atan2(V::Cross(x, y).Length(), V::Dot(x, y)) * 180 / std::acos(-1.0));
        }
    }
    std::sort(lengths.begin(), lengths.end());
    std::sort(angles.begin(), angles.end());
    std::printf("remesh updates=%zu reached=%d length=%.5f/%.5f/%.5f angle=%.4f/%.4f/%.4f error=%.7g\n", uniform->m_Updates,
                static_cast<int>(uniform->m_Reached), lengths.front(), lengths[lengths.size() / 2], lengths.back(), angles.front(),
                angles[angles.size() / 2], angles.back(), Error(m, mesh));
    std::vector<SurfacePin> pins;
    for (unsigned i = 0; i < 5; ++i)
    {
        pins.push_back({i, m.m_Points[i] + V{0.2, 0.1, 0.05}});
    }
    auto arap = DeformArap(m, pins, 20);
    Check(arap.HasValue());
    double pinError = 0;
    for (auto pin : pins)
    {
        pinError = std::max(pinError, (arap->m_Mesh.m_Points[pin.m_Vertex] - pin.m_Target).Length());
    }
    std::printf("ARAP energy=%.7g -> %.7g pin=%.7g reversals=%zu\n", arap->m_Energy.front(), arap->m_Energy.back(), pinError,
                arap->m_NormalReversals);
    std::vector<TetVertices> cells;
    for (auto f : m.m_Faces)
    {
        cells.push_back({6, f[0], f[1], f[2]});
    }
    auto p = m.m_Points;
    p.push_back(V{});
    auto tet = BuildTetMesh(p, cells);
    Check(tet.HasValue());
    V q{0.1, 0.2, 0.3};
    for (auto binding : {MeanValueBinding(m, q), HarmonicBinding(*tet, q)})
    {
        Check(binding.HasValue());
        auto& w = binding->m_Weights;
        auto value = ApplyBinding(*binding, std::span<const V>(p).first(w.size()));
        Check(value.HasValue());
        std::printf("cage n=%zu sum error=%.7g linear error=%.7g\n", w.size(),
                    std::abs(std::accumulate(w.begin(), w.end(), 0.0) - 1), (*value - q).Length());
    }
}
