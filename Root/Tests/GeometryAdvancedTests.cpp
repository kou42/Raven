#include "Raven/Geometry/Advanced/AdvancedGeometry.h"
#include "Raven/Debug/GeometryIntegration.h"
#include "Raven/Physics/SoftBody/SoftBodyCloth.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <source_location>
#include <set>
#include <numeric>
using namespace Raven::geometry;
namespace
{
using Id = std::uint32_t;
using V = Raven::math::DVec3;
using P = Raven::math::DVec2;
void Check(bool ok, std::source_location line = std::source_location::current())
{
    if (ok == false)
    {
        std::fprintf(stderr, "Failed line %u\n", line.line());
        std::exit(1);
    }
}
const std::vector<P> square{{0, 0}, {1, 0}, {1, 1}, {0, 1}};
const std::vector<P> sites{{0.2, 0.2}, {0.8, 0.2}, {0.5, 0.8}};
const std::vector<double> targets{0.1, 0.3, 0.6};
ConvexPolyhedron<double> Cube()
{
    ConvexPolyhedron<double> r;
    for (int i = 0; i < 8; ++i)
    {
        r.m_Vertices.emplace_back(double(i & 1), double((i >> 1) & 1), double((i >> 2) & 1));
    }
    for (auto f :
         std::vector<std::array<Id, 4>>{{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}})
    {
        r.m_Faces.AddFace(f);
    }
    return r;
}
void CheckChain(const Homology& h)
{
    for (auto& column : h.m_Boundary)
    {
        std::set<Id> twice;
        for (Id i : column)
        {
            for (Id j : h.m_Boundary[i])
            {
                if (twice.erase(j) == 0)
                {
                    twice.insert(j);
                }
            }
        }
        Check(twice.empty());
    }
}
void Alpha()
{
    std::vector<V> points{{1, 1, 1}, {1, -1, -1}, {-1, 1, -1}, {-1, -1, 1}, {1, 1, 1}};
    auto a = BuildAlphaShape(points);
    Check(a.HasValue() && a->m_DuplicateCount == 1 && a->m_Completeness == Completeness::Partial);
    Check(a->m_Filtration.size() == 15);
    auto zero = ComputeHomology(a->m_Filtration, 0);
    auto edges = ComputeHomology(a->m_Filtration, 1.5);
    auto sphere = ComputeHomology(a->m_Filtration, 1.7);
    auto ball = ComputeHomology(a->m_Filtration);
    Check(zero.HasValue() && zero->m_Betti[0] == 4);
    Check(edges.HasValue() && edges->m_Betti[1] == 3);
    Check(sphere.HasValue() && sphere->m_Betti == std::array<size_t, 4>{1, 0, 1, 0});
    Check(ball.HasValue() && ball->m_Betti == std::array<size_t, 4>{1, 0, 0, 0});
    CheckChain(*ball);
    Check(std::any_of(ball->m_Intervals.begin(), ball->m_Intervals.end(),
                      [](auto bar) { return bar.m_Dimension == 2 && std::abs(bar.m_Death - std::sqrt(3.0)) < 1e-10; }));
    for (auto part : {&*zero, &*edges, &*sphere})
    {
        for (size_t i = 0; i < part->m_Order.size(); ++i)
        {
            Check(part->m_Order[i].m_Vertices == ball->m_Order[i].m_Vertices);
        }
    }
    auto boundary = AlphaBoundary(*a, 2);
    Check(boundary.HasValue() && boundary->size() == 4);
    Check(AlphaBoundary(*a, -1).HasValue() == false);
    auto cube = BuildAlphaShape(Cube().m_Vertices);
    Check(cube.HasValue());
    auto shell = AlphaBoundary(*cube, 1);
    Check(shell.HasValue() && shell->size() == 12);
    std::vector<V> flat{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
    Check(BuildAlphaShape(flat).HasValue() == false);
}
void Torus()
{
    // 周期同一視した 4×4 格子。埋め込み座標に依存しない位相だけの試験。
    std::set<std::vector<Id>> keys;
    for (Id j = 0; j < 4; ++j)
    {
        for (Id i = 0; i < 4; ++i)
        {
            auto at = [](Id x, Id y) { return x % 4 + 4 * (y % 4); };
            Id a = at(i, j);
            Id b = at(i + 1, j);
            Id c = at(i, j + 1);
            Id d = at(i + 1, j + 1);
            for (auto face : {TetFace{a, b, d}, TetFace{a, c, d}})
            {
                std::sort(face.begin(), face.end());
                keys.emplace(face.begin(), face.end());
                for (int k = 0; k < 3; ++k)
                {
                    Id x = face[k];
                    Id y = face[(k + 1) % 3];
                    keys.insert(std::vector<Id>{x});
                    keys.insert({std::min(x, y), std::max(x, y)});
                }
            }
        }
    }
    std::vector<FilteredSimplex> cells;
    for (auto& key : keys)
    {
        cells.push_back({key, 0});
    }
    auto h = ComputeHomology(cells);
    Check(h.HasValue() && h->m_Betti == std::array<size_t, 4>{1, 2, 1, 0});
    CheckChain(*h);
    cells.erase(cells.begin());
    Check(ComputeHomology(cells).HasValue() == false);
}
void Transport()
{
    auto r = SolveTransport2D(sites, square, targets);
    Check(r.HasValue() && r->m_Stop == TransportStop::Converged && r->m_MaxResidual < 1e-9 && r->m_Weights[0] == 0);
    double sum = 0;
    for (auto& c : r->m_Diagram.m_Cells)
    {
        sum += c.m_Area;
    }
    Check(std::abs(sum - 1) < 1e-10);
    auto gradient = ComputePowerCellAreaGradient2D(r->m_Diagram, sites);
    Check(gradient.HasValue());
    for (size_t i = 0; i < 3; ++i)
    {
        auto w = r->m_Weights;
        w[i] += 1e-6;
        auto high = ComputeBoundedPowerDiagramBruteForce2D<double>(sites, w, square);
        w[i] -= 2e-6;
        auto low = ComputeBoundedPowerDiagramBruteForce2D<double>(sites, w, square);
        Check(high.HasValue() && low.HasValue());
        double fd = (high->m_Cells[i].m_Area - low->m_Cells[i].m_Area) / 2e-6;
        Check(std::abs(fd - gradient->m_Diagonal[i]) < 1e-6);
    }
    auto bad = targets;
    bad[0] = 0;
    Check(SolveTransport2D(sites, square, bad).HasValue() == false);
    bad[0] = 0.5;
    Check(SolveTransport2D(sites, square, bad).HasValue() == false);
    auto outside = sites;
    outside[1] = {10, 10};
    auto empty = SolveTransport2D(outside, square, targets);
    Check(empty.HasValue() && empty->m_Stop == TransportStop::EmptyCell);
    auto limited = SolveTransport2D(sites, square, targets, 1e-9, 0);
    Check(limited.HasValue() && limited->m_Stop == TransportStop::IterationLimit);
}
void Integration()
{
    Raven::ph::SoftBodyCloth cloth;
    cloth.Rows = 1;
    cloth.Columns = 1;
    cloth.ParticleIndices = {3, 2, 1, 0};
    std::vector<Raven::ph::SoftBodyParticle> particles(4);
    for (int i = 0; i < 4; ++i)
    {
        particles[i].Position = {float(i % 2), float(i / 2), 0};
    }
    auto fabric = InspectCloth(cloth, particles);
    Check(fabric.HasValue() && fabric->m_Faces.size() == 2 && fabric->m_Faces[0] == TetFace{0, 2, 1} &&
          fabric->m_Points[0][0] == 1);
    cloth.ParticleIndices[0] = 4;
    Check(InspectCloth(cloth, particles).HasValue() == false);
    std::vector<Raven::ph::FluidParticle> fluid(3);
    fluid[1].Position = {0.5f, 0, 0};
    fluid[2].Position = {2, 0, 0};
    auto pairs = InspectFluid(fluid, 1);
    Check(pairs.HasValue() && pairs->m_Links.size() == 1 && pairs->m_Links[0][1] == 1);
    Raven::PathElement path;
    path.Subpaths = {{{0, 0}, {4, 0}, {4, 4}, {0, 4}}, {{1, 1}, {3, 1}, {3, 3}, {1, 3}}, {{0, 0}, {1, 1}}};
    path.SubpathClosed = {true, true, false};
    auto svg = InspectSvg(path);
    Check(svg.HasValue() && svg->m_Links.size() == 8);
    double area = 0;
    auto& p = svg->m_Points;
    for (auto f : svg->m_Faces)
    {
        area += 0.5 * V::Cross(p[f[1]] - p[f[0]], p[f[2]] - p[f[0]]).Length();
    }
    Check(std::abs(area - 12) < 1e-10);
    auto box = MeshPrimitive({}, 1);
    Check(box.HasValue());
    auto flesh = PrepareFlesh(VolumeAsset{*box, 1, {2}, std::vector<Id>(6), {V{}}});
    Check(flesh.HasValue() && flesh->m_Rest.m_Bindings.size() == 1);
    auto& mass = flesh->m_Rest.m_NodeMass;
    Check(std::abs(std::accumulate(mass.begin(), mass.end(), 0.0) - 16) < 1e-10);
    std::vector<V> seeds{{0.25, 0.5, 0.5}, {0.75, 0.5, 0.5}};
    auto fracture = PrepareFracture(seeds, Cube());
    Check(fracture.HasValue() && fracture->m_Diagram.m_Cells.size() == 2);
    for (auto& c : fracture->m_Diagram.m_Cells)
    {
        Check(std::abs(c.m_Volume - 0.5) < 1e-10);
    }
    for (auto data : {&*fabric, &*pairs, &*svg, &flesh->m_Debug, &fracture->m_Debug})
    {
        auto image = GeometryDebugSvg(*data);
        Check(image.HasValue() && image->starts_with("<svg") && image->ends_with("</svg>"));
    }
}
}
int main()
{
    Alpha();
    Torus();
    Transport();
    Integration();
    std::puts("GeometryAdvancedTests passed");
}
