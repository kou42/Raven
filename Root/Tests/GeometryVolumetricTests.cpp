#include "Raven/Geometry/Volumetric/Volumetric.h"
#include "Raven/Math/Geometry/TetrahedronQuality.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <source_location>

using namespace Raven::geometry;
using V = Raven::math::DVec3;
namespace
{
void Check(bool condition, std::source_location line = std::source_location::current())
{
    if (condition == false)
    {
        std::fprintf(stderr, "Failed line %u\n", line.line());
        std::exit(1);
    }
}
void Verify(const TetMesh& mesh)
{
    Check(mesh.m_Volume > 0 && mesh.m_Boundary.empty() == false);
    for (auto t : mesh.m_Cells)
    {
        const auto& p = mesh.m_Points;
        auto q = Raven::math::geometry::EvaluateTetrahedronQuality(p[t[0]], p[t[1]], p[t[2]], p[t[3]]);
        Check(q.has_value() && q->m_SignedVolume > 0 && q->m_MinScaledJacobian > 0);
    }
}
void Primitives()
{
    for (auto shape : {SolidPrimitive::Box, SolidPrimitive::Sphere, SolidPrimitive::Cylinder})
    {
        PrimitiveDomain domain{shape, {1, 1, 1}};
        const double target = shape == SolidPrimitive::Box ? 8 : std::acos(-1.0) * (shape == SolidPrimitive::Sphere ? 4.0 / 3 : 2);
        double previous = 10;
        for (unsigned n : {2u, 4u, 8u})
        {
            auto mesh = MeshPrimitive(domain, n);
            Check(mesh.HasValue());
            Verify(*mesh);
            for (auto f : mesh->m_Boundary)
            {
                for (auto i : f)
                {
                    Check(std::abs(*PrimitiveDistance(domain, mesh->m_Points[i])) < 1e-12);
                }
            }
            double error = std::abs(mesh->m_Volume - target);
            Check(shape == SolidPrimitive::Box ? error < 1e-10 : error < previous);
            previous = error;
        }
        Check(previous < 0.2);
    }
    Check(MeshPrimitive({}, 0).HasValue() == false);
    Check(*PrimitiveDistance({SolidPrimitive::Cylinder, {1, 1, 2}}, V{0, 0, 0}) == -1);
}
void Stuff()
{
    double previous = 10;
    double previousDistance = 10;
    double previousGridError = 10;
    for (unsigned n : {8u, 16u})
    {
        auto field = [](V v) { return v.Length() - 1; };
        auto grid = SampleField(field, {-1.5, -1.5, -1.5}, 3.0 / n, n);
        Check(grid.HasValue());
        // 格子点での解析値と、原点近傍のセル中心における三線形補間誤差を別々に検査する。
        const unsigned mid = n / 2;
        double estimate = 0;
        for (unsigned z = mid; z <= mid + 1; ++z)
        {
            for (unsigned y = mid; y <= mid + 1; ++y)
            {
                for (unsigned x = mid; x <= mid + 1; ++x)
                {
                    const auto index = x + (n + 1) * (y + (n + 1) * z);
                    estimate += grid->m_Samples[index] / 8;
                }
            }
        }
        const double errorAtCenter = std::abs(estimate - grid->m_Samples[(n + 1) * (n + 1) * (n + 1) + mid * (1 + n + n * n)]);
        Check(errorAtCenter > 0 && errorAtCenter < previousGridError);
        previousGridError = errorAtCenter;
        auto mesh = StuffSurface(*grid);
        Check(mesh.HasValue());
        Verify(*mesh);
        double distance = 0;
        for (auto f : mesh->m_Boundary)
        {
            for (auto i : f)
            {
                distance = std::max(distance, std::abs(field(mesh->m_Points[i])));
            }
        }
        Check(distance < previousDistance && distance < grid->m_Step * 0.1);
        previousDistance = distance;
        double error = std::abs(mesh->m_Volume - 4 * std::acos(-1.0) / 3);
        Check(error < previous);
        previous = error;
    }
    auto thin = SampleField([](V v) { return std::abs(v[0] - 0.25) - 0.01; }, {0, 0, 0}, 1, 4);
    Check(StuffSurface(*thin).GetError().m_Status == GeometryStatus::EmptyInput);
    auto open = SampleField([](V v) { return v[0] - 1; }, {0, 0, 0}, 1, 4);
    Check(StuffSurface(*open).HasValue() == false);
    Check(SampleField([](V) { return NAN; }, {}, 1, 2).HasValue() == false);
}
void Front(const TetMesh& mesh)
{
    auto p = mesh.m_Points;
    auto f = mesh.m_Boundary;
    Check(std::abs(*SurfaceDistance(p, f, V{}) + 1) < 1e-10);
    Check(*SurfaceDistance(p, f, V{0, 1, 0}) == 0);
    Check(std::abs(*SurfaceDistance(p, f, V{3, 0, 0}) - 2) < 1e-10);
    FrontOptions options;
    options.m_Size = [](V v, double width) { return width > 1 ? 1.0 : (v[0] < 0 ? 2.5 : 3.0); };
    options.m_MaxSteiner = 0;
    auto stop = AdvanceFront(p, f, options);
    Check(stop.HasValue() && stop->m_Stop == TetStop::PointLimit);
    options.m_MaxSteiner = 32;
    auto front = AdvanceFront(p, f, options);
    Check(front.HasValue() && front->m_Stop == TetStop::TargetReached && front->m_Updates > 0);
    Verify(front->m_Mesh);
    Check(std::abs(front->m_Mesh.m_Volume - 8) < 1e-10);
    options.m_Seed = {2, 0, 0};
    Check(AdvanceFront(p, f, options).HasValue() == false);
    p.push_back(p[f[0][0]] + V{0.001, 0, 0});
    f[0][0] = static_cast<unsigned>(p.size() - 1);
    f.push_back(f.front());
    f.push_back({0, 0, 1});
    auto clean = MeshEnvelope(p, f, V{0.4, 0, 0}, 0.002);
    Check(clean.HasValue() && clean->m_Welded == 1 && clean->m_Removed == 2 && clean->m_Completeness == Completeness::Partial);
    Check(clean->m_Displacement <= 0.002 && clean->m_FinalEnergy < clean->m_InitialEnergy);
    Check(std::abs(clean->m_Mesh.m_Volume - 8) < 1e-10);
    f.erase(f.begin() + 1);
    Check(MeshEnvelope(p, f, V{}, 0.002).HasValue() == false);
}
void Asset(const TetMesh& mesh)
{
    VolumeAsset a{mesh, 0.01, {1000, 2000}, {}, {{0.25, -0.5, 0.1}}};
    a.m_CellRegions = {0, 1, 0, 1, 0, 1};
    auto bytes = EncodeVolume(a);
    Check(bytes.HasValue());
    auto restored = DecodeVolume(*bytes);
    Check(restored.HasValue() && restored->m_Mesh.m_Boundary.size() == 12);
    auto data = BuildVolumeRestData(*restored);
    Check(data.HasValue() && data->m_CellRegions == a.m_CellRegions);
    Check(std::abs(data->m_Rest.m_Volume - 8e-6) < 1e-14);
    Check(std::abs(std::accumulate(data->m_NodeMass.begin(), data->m_NodeMass.end(), 0.0) - 0.012) < 1e-12);
    auto binding = data->m_Bindings.at(0);
    V q{};
    for (int j = 0; j < 4; ++j)
    {
        q = q + data->m_Rest.m_Points[mesh.m_Cells[binding.m_Cell][j]] * binding.m_Weights[j];
    }
    Check((q - a.m_BindPoints[0] * 0.01).Length() < 1e-12);
    auto corrupt = *bytes;
    corrupt[4] = 255;
    Check(DecodeVolume(corrupt).HasValue() == false);
    corrupt = *bytes;
    corrupt[0] = 0;
    Check(DecodeVolume(corrupt).HasValue() == false);
    bytes->pop_back();
    Check(DecodeVolume(*bytes).HasValue() == false);
    a.m_CellRegions[1] = 2;
    Check(EncodeVolume(a).HasValue() == false);
    a.m_CellRegions[1] = 0;
    a.m_BindPoints[0] = {10, 0, 0};
    Check(EncodeVolume(a).HasValue() == false);
}
}
int main()
{
    Primitives();
    Stuff();
    auto mesh = MeshPrimitive({}, 1);
    Check(mesh.HasValue());
    Front(*mesh);
    Asset(*mesh);
    std::puts("GeometryVolumetricTests passed");
}
