#include "Raven/Geometry/Advanced/AdvancedGeometry.h"
#include "Raven/Debug/GeometryIntegration.h"
#include "Raven/Physics/SoftBody/SoftBodyCloth.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <source_location>
#include <chrono>
#include <fstream>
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
using Clock = std::chrono::steady_clock;
double Time(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
}
int main()
{
    auto region = Cube();
    auto start = Clock::now();
    auto alpha = BuildAlphaShape(region.m_Vertices);
    Check(alpha.HasValue());
    double filtrationMs = Time(start);
    start = Clock::now();
    auto h = ComputeHomology(alpha->m_Filtration);
    Check(h.HasValue());
    std::printf("cube simplices=%zu bars=%zu alpha_ms=%.5f homology_ms=%.5f\n", h->m_Order.size(), h->m_Intervals.size(),
                filtrationMs, Time(start));
    start = Clock::now();
    auto ot = SolveTransport2D(sites, square, targets);
    Check(ot.HasValue() && ot->m_Stop == TransportStop::Converged);
    std::printf("transport sites=%zu steps=%zu max_residual=%.9g ms=%.5f\n", sites.size(), ot->m_Iterations, ot->m_MaxResidual,
                Time(start));
    std::vector<V> seeds{{0.25, 0.25, 0.5}, {0.75, 0.25, 0.5}, {0.25, 0.75, 0.5}, {0.75, 0.75, 0.5}};
    start = Clock::now();
    auto fracture = PrepareFracture(seeds, region);
    Check(fracture.HasValue());
    auto svg = GeometryDebugSvg(fracture->m_Debug);
    Check(svg.HasValue());
    std::printf("fracture cells=%zu debug_faces=%zu svg_bytes=%zu ms=%.5f\n", fracture->m_Diagram.m_Cells.size(),
                fracture->m_Debug.m_Faces.size(), svg->size(), Time(start));
    std::ofstream file("GeometryAdvancedFracture.svg");
    file << *svg;
    file.close();
    Check(file.good());
    for (unsigned n : {8u, 12u})
    {
        std::vector<Raven::ph::FluidParticle> particles(n * n * n);
        for (unsigned i = 0; i < particles.size(); ++i)
        {
            particles[i].Position = {float(i % n), float(i / n % n), float(i / n / n)};
        }
        constexpr double radius = 1.01;
        start = Clock::now();
        auto pairs = InspectFluid(particles, radius);
        Check(pairs.HasValue());
        double treeMs = Time(start);
        start = Clock::now();
        size_t count = 0;
        for (size_t i = 0; i < particles.size(); ++i)
        {
            for (size_t j = 0; j < i; ++j)
            {
                if ((particles[i].Position - particles[j].Position).Length() <= radius)
                {
                    ++count;
                }
            }
        }
        double bruteMs = Time(start);
        Check(count == pairs->m_Links.size() && count == 3 * n * n * (n - 1));
        std::printf("fluid n=%zu pairs=%zu tree_ms=%.5f brute_ms=%.5f\n", particles.size(), count, treeMs, bruteMs);
    }
}
