#include "Raven/Geometry/Volumetric/Volumetric.h"
#include "Raven/Math/Geometry/TetrahedronQuality.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
using namespace Raven::geometry;
using V = Raven::math::DVec3;
namespace
{
void Report(const char* label, unsigned n, const TetMesh& mesh, PrimitiveDomain domain, std::chrono::steady_clock::time_point start)
{
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const auto& p = mesh.m_Points;
    std::vector<double> scores;
    double error = 0;
    for (auto t : mesh.m_Cells)
    {
        auto q = Raven::math::geometry::EvaluateTetrahedronQuality(p[t[0]], p[t[1]], p[t[2]], p[t[3]]);
        if (q.has_value() == false)
        {
            std::exit(1);
        }
        scores.push_back(q->m_MinScaledJacobian);
    }
    for (auto f : mesh.m_Boundary)
    {
        for (auto i : f)
        {
            error = std::max(error, std::abs(*PrimitiveDistance(domain, p[i])));
        }
    }
    std::sort(scores.begin(), scores.end());
    std::printf("%s %u cells=%zu volume=%.7f error=%.7f J(min/p10/p50)=%.5f/%.5f/%.5f ms=%.3f\n", label, n, scores.size(),
                mesh.m_Volume, error, scores.front(), scores[scores.size() / 10], scores[scores.size() / 2], ms);
}
}
int main()
{
    using Clock = std::chrono::steady_clock;
    PrimitiveDomain sphere{SolidPrimitive::Sphere, {1, 1, 1}};
    for (unsigned n : {4u, 8u})
    {
        for (auto shape : {SolidPrimitive::Box, SolidPrimitive::Sphere, SolidPrimitive::Cylinder})
        {
            PrimitiveDomain domain{shape, {1, 1, 1}};
            auto start = Clock::now();
            auto mesh = MeshPrimitive(domain, n);
            if (mesh.HasValue() == false)
            {
                return 1;
            }
            Report(shape == SolidPrimitive::Box ? "Box" : (shape == SolidPrimitive::Sphere ? "Sphere" : "Cylinder"), n, *mesh,
                   domain, start);
        }
        auto start = Clock::now();
        auto grid = SampleField([](V p) { return p.Length() - 1; }, {-1.5, -1.5, -1.5}, 1.5 / n, 2 * n);
        if (grid.HasValue() == false)
        {
            return 1;
        }
        auto mesh = StuffSurface(*grid);
        if (mesh.HasValue() == false)
        {
            return 1;
        }
        Report("BCC", 2 * n, *mesh, sphere, start);
    }
    auto box = MeshPrimitive({}, 1);
    if (box.HasValue() == false)
    {
        return 1;
    }
    FrontOptions options;
    options.m_Size = [](V p, double width) { return width > 1 ? 1.0 : (p[0] < 0 ? 2.5 : 3.0); };
    auto start = Clock::now();
    auto front = AdvanceFront(box->m_Points, box->m_Boundary, options);
    if (front.HasValue() == false || front->m_Stop != TetStop::TargetReached)
    {
        return 1;
    }
    Report("Front", 1, front->m_Mesh, {}, start);
    int successes = 0;
    for (int i = 0; i < 4; ++i)
    {
        auto p = box->m_Points;
        auto f = box->m_Boundary;
        if (i == 0)
        {
            f.push_back(f.front());
        }
        if (i == 1)
        {
            f.push_back({0, 0, 1});
        }
        if (i == 2)
        {
            p.push_back(p[f[0][0]] + V{0.001, 0, 0});
            f[0][0] = static_cast<unsigned>(p.size() - 1);
        }
        if (i == 3)
        {
            f.pop_back();
        }
        auto result = MeshEnvelope(p, f, V{0.4, 0, 0}, 0.002);
        if (result.HasValue())
        {
            ++successes;
            std::printf("repair %d displacement=%.5f energy=%.4f -> %.4f\n", i, result->m_Displacement, result->m_InitialEnergy,
                        result->m_FinalEnergy);
        }
    }
    VolumeAsset asset{*box, 0.01, {1000, 2000}, {0, 1, 0, 1, 0, 1}, {{0.25, -0.5, 0.1}}};
    auto bytes = EncodeVolume(asset);
    if (bytes.HasValue() == false || DecodeVolume(*bytes).HasValue() == false)
    {
        return 1;
    }
    std::printf("repair %d/4 RVT1 %zu bytes\n", successes, bytes->size());
    return successes == 3 ? 0 : 1;
}
