#include "Raven/Geometry/Processing/SurfaceProcessing.h"
#include "Raven/Math/Geometry/ClosestPoint.h"
#include <algorithm>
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
void Local()
{
    auto m = Octa();
    auto split = EditSurface(m, {0, 1}, EdgeEdit::Split);
    Check(split.HasValue() && split->m_Faces.size() == 10 && split->m_Values.back() == 1 && split->m_Labels.back() == 7);
    auto collapse = EditSurface(*split, {0, 6}, EdgeEdit::Collapse);
    Check(collapse.HasValue() && collapse->m_Faces.size() == 8 && collapse->m_Values[0] == 0.5);
    auto simple = SimplifySurface(m, 6);
    Check(simple.HasValue() && simple->m_Reached && simple->m_Mesh.m_Faces.size() == 6 && simple->m_Mesh.m_Values.size() == 5);
    auto tetra = SimplifySurface(m, 2);
    Check(tetra.HasValue() && tetra->m_Reached == false && tetra->m_Mesh.m_Faces.size() == 4);
    m.m_Labels[0] = 3;
    Check(EditSurface(m, {0, 1}, EdgeEdit::Collapse).HasValue() == false);
    Check(m.m_Faces.size() == 8 && m.m_Values[0] == 0);
    auto broken = m;
    broken.m_Faces.push_back(broken.m_Faces[0]);
    Check(SmoothSurface(broken, SmoothMode::Laplacian).HasValue() == false);
    Check(EditSurface(m, {1, 99}, EdgeEdit::Flip).HasValue() == false);
    auto square = Patch();
    square.m_Points.pop_back();
    square.m_Faces = {{0, 1, 2}, {0, 2, 3}};
    auto flip = EditSurface(square, {2, 0}, EdgeEdit::Flip);
    Check(flip.HasValue() && flip->m_Faces.size() == 2);
    square.m_Features = {{0, 2}};
    Check(EditSurface(square, {0, 2}, EdgeEdit::Flip).HasValue() == false);
    Check(EditSurface(square, {0, 1}, EdgeEdit::Collapse).HasValue() == false);
    auto remesh = RemeshSurface(square, 1.6, 10);
    Check(remesh.HasValue() && remesh->m_Updates > 0 && remesh->m_Reached && remesh->m_Mesh.m_Features.size() == 2);
    for (int j = 0; j < 4; ++j)
    {
        Check((remesh->m_Mesh.m_Points[j] - square.m_Points[j]).Length() < 1e-12);
    }
    for (auto mode : {SmoothMode::Laplacian, SmoothMode::Taubin, SmoothMode::Cotangent})
    {
        auto patch = Patch();
        auto smooth = SmoothSurface(patch, mode);
        Check(smooth.HasValue() && std::abs(smooth->m_Points[4][2]) < 0.25);
        for (int j = 0; j < 4; ++j)
        {
            Check((smooth->m_Points[j] - patch.m_Points[j]).Length() == 0);
        }
    }
}
V Rigid(V p)
{
    return V{-p[1] + 1, p[0] + 2, p[2] + 3};
}
void Deform()
{
    auto m = Octa();
    std::vector<SurfacePin> pins;
    for (unsigned i = 0; i < 6; ++i)
    {
        pins.push_back({i, Rigid(m.m_Points[i])});
    }
    auto rigid = DeformArap(m, pins, 2);
    Check(rigid.HasValue() && rigid->m_Energy.back() < 1e-16);
    pins.pop_back();
    auto solved = DeformArap(m, pins, 30);
    Check(solved.HasValue() && solved->m_Energy.back() <= solved->m_Energy.front());
    Check((solved->m_Mesh.m_Points.back() - Rigid(m.m_Points.back())).Length() < 1e-6);
    for (auto pin : pins)
    {
        Check((solved->m_Mesh.m_Points[pin.m_Vertex] - pin.m_Target).Length() == 0);
    }
    Check(DeformArap(m, {}, 2).HasValue() == false);
    pins.push_back(pins.front());
    Check(DeformArap(m, pins, 2).HasValue() == false);
}
void Coordinates()
{
    auto m = Octa();
    std::vector<TetVertices> cells;
    for (auto f : m.m_Faces)
    {
        cells.push_back({6, f[0], f[1], f[2]});
    }
    auto points = m.m_Points;
    points.push_back(V{});
    auto mesh = BuildTetMesh(points, cells);
    Check(mesh.HasValue());
    for (auto q : {V{}, V{0.1, 0.2, 0.3}, V{1, 0, 0}, V{0.5, 0.5, 0}})
    {
        auto mvc = MeanValueBinding(m, q);
        auto harmonic = HarmonicBinding(*mesh, q);
        Check(mvc.HasValue() && harmonic.HasValue());
        for (auto b : {*mvc, *harmonic})
        {
            auto transformed = points;
            transformed.resize(b.m_Weights.size());
            for (auto& p : transformed)
            {
                p = Rigid(p) * 2.0;
            }
            Check(std::abs(std::accumulate(b.m_Weights.begin(), b.m_Weights.end(), 0.0) - 1) < 1e-9);
            auto value = ApplyBinding(b, transformed);
            Check(value.HasValue() && (*value - Rigid(q) * 2.0).Length() < 1e-9);
        }
    }
    Check(HarmonicBinding(*mesh, V{2, 0, 0}).HasValue() == false);
    m.m_Points[0] = m.m_Points[1];
    Check(MeanValueBinding(m, V{}).HasValue() == false);
}
}
int main()
{
    Local();
    Deform();
    Coordinates();
    std::puts("GeometryProcessingTests passed");
}
