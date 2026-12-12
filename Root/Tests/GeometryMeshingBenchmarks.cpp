#include "Raven/Geometry/Meshing/Meshing2D.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace
{
using namespace Raven::geometry;
using Raven::math::DVec2;

// 初回の初期化を除外し、同じ入力で 11 回計測する。
void Measure(const char* pName, auto run)
{
    std::vector<double> elapsed;
    std::size_t size = 0;
    for (int i = 0; i <= 11; ++i)
    {
        auto begin = std::chrono::steady_clock::now();
        size = run();
        auto end = std::chrono::steady_clock::now();
        if (size == 0)
        {
            std::fprintf(stderr, "failed: %s\n", pName);
            std::exit(1);
        }
        if (i > 0)
        {
            elapsed.push_back(std::chrono::duration<double, std::micro>(end - begin).count());
        }
    }
    std::sort(elapsed.begin(), elapsed.end());
    std::printf("%s count=%zu p10/50/90(us) %.1f %.1f %.1f\n", pName, size, elapsed[1], elapsed[5], elapsed[9]);
}

void Quality(const ConstrainedMesh2D& mesh)
{
    const auto& p = mesh.m_Arrangement.m_Graph.m_Points;
    std::vector<double> angles;
    for (auto t : mesh.m_Triangles)
    {
        double minimum = 180;
        for (int i = 0; i < 3; ++i)
        {
            auto u = p[t[(i + 1) % 3]] - p[t[i]];
            auto v = p[t[(i + 2) % 3]] - p[t[i]];
            minimum = std::min(minimum,
                               std::atan2(std::abs(u[0] * v[1] - u[1] * v[0]), u[0] * v[0] + u[1] * v[1]) * 180 / std::numbers::pi);
        }
        angles.push_back(minimum);
    }
    std::sort(angles.begin(), angles.end());
    std::printf("vertices=%zu minimum angle min/median %.2f %.2f\n", p.size(), angles.front(), angles[angles.size() / 2]);
}
}

int main()
{
    PlanarGraph2D grid;
    for (std::uint32_t i = 0; i < 32; ++i)
    {
        const double x = i + 1;
        grid.m_Points.insert(grid.m_Points.end(), {DVec2{x, 0}, DVec2{x, 33}, DVec2{0, x}, DVec2{33, x}});
        grid.m_Segments.push_back({4 * i, 4 * i + 1});
        grid.m_Segments.push_back({4 * i + 2, 4 * i + 3});
    }
    Measure("CG19 grid", [&] {
        auto result = ArrangeSegments2D(grid);
        return result.HasValue() ? result->m_Graph.m_Segments.size() : 0;
    });
    std::vector<DVec2> polygon;
    for (int i = 0; i < 256; ++i)
    {
        const double angle = 2 * std::numbers::pi * i / 256;
        polygon.emplace_back(std::cos(angle), std::sin(angle));
    }
    for (auto method : {PolygonMethod::EarClipping, PolygonMethod::Monotone})
    {
        Measure(method == PolygonMethod::EarClipping ? "CG20 ear" : "CG20 monotone", [&] {
            auto result = TriangulatePolygon2D(polygon, method);
            return result.HasValue() ? result->size() : 0;
        });
    }
    PlanarGraph2D box{{DVec2{0, 0}, DVec2{12, 0}, DVec2{12, 4}, DVec2{0, 4}}, {{0, 1}, {1, 2}, {2, 3}, {3, 0}}};
    auto domain = box;
    for (int i = 0; i < 100; ++i)
    {
        domain.m_Points.emplace_back(i % 10 + 0.5, i / 10 * 0.375 + 0.125);
    }
    domain.m_Segments.push_back({0, 2, 0});
    for (auto rule : {DomainRule::ConvexHull, DomainRule::NonZero})
    {
        Measure(rule == DomainRule::ConvexHull ? "CG21 CDT" : "CG22 CDT+domain", [&] {
            auto result = BuildConstrainedDelaunay2D(domain, rule);
            return result.HasValue() ? result->m_Triangles.size() : 0;
        });
    }
    auto original = BuildConstrainedDelaunay2D(box);
    if (original.HasValue() == false)
    {
        return 1;
    }
    Quality(*original);
    for (auto method : {RefinementMethod::Ruppert, RefinementMethod::Chew})
    {
        RefinementOptions2D options;
        options.m_Method = method;
        options.m_MaxEdgeLength = 3;
        options.m_Domain = DomainRule::NonZero;
        Measure(method == RefinementMethod::Ruppert ? "CG23 Ruppert" : "CG23 Chew", [&] {
            auto result = RefineDelaunay2D(box, options);
            return result.HasValue() ? result->m_Triangles.size() : 0;
        });
        Quality(*RefineDelaunay2D(box, options));
    }
}
