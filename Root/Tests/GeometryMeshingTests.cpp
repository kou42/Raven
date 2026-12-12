#include "Raven/Geometry/Meshing/Meshing2D.h"
#include "Raven/Geometry/Core/ExactPredicates.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>

namespace
{
using namespace Raven::geometry;
using Raven::math::DVec2;
using Id = std::uint32_t;

void Check(bool ok, const char* pName)
{
    if (ok == false)
    {
        std::fprintf(stderr, "FAIL %s\n", pName);
        std::exit(1);
    }
}

void Box(PlanarGraph2D& g, double lo, double hi)
{
    const auto start = static_cast<Id>(g.m_Points.size());
    g.m_Points.insert(g.m_Points.end(), {DVec2{lo, lo}, DVec2{hi, lo}, DVec2{hi, hi}, DVec2{lo, hi}});
    for (Id i = 0; i < 4; ++i)
    {
        g.m_Segments.push_back({start + i, start + (i + 1) % 4});
    }
}

double Area(const std::vector<DVec2>& p, const std::vector<TriangleVertices>& faces)
{
    double area = 0;
    for (auto [a, b, c] : faces)
    {
        Check(ExactOrient2D(p[a], p[b], p[c]) > 0, "CCW");
        const auto u = p[b] - p[a];
        const auto v = p[c] - p[a];
        area += (u[0] * v[1] - u[1] * v[0]) * 0.5;
    }
    return area;
}

bool Cross(const DVec2& a, const DVec2& b, const DVec2& c, const DVec2& d)
{
    return ExactOrient2D(a, b, c) * ExactOrient2D(a, b, d) < 0 && ExactOrient2D(c, d, a) * ExactOrient2D(c, d, b) < 0;
}

void Validate(const ConstrainedMesh2D& mesh)
{
    const auto& graph = mesh.m_Arrangement.m_Graph;
    const auto& p = graph.m_Points;
    std::map<std::array<Id, 2>, std::vector<Id>> adj;
    for (auto t : mesh.m_Triangles)
    {
        for (int j = 0; j < 3; ++j)
        {
            auto [a, b] = std::minmax(t[j], t[(j + 1) % 3]);
            adj[{a, b}].push_back(t[(j + 2) % 3]);
        }
    }
    for (auto s : graph.m_Segments)
    {
        auto [a, b] = std::minmax(s.m_From, s.m_To);
        Check(adj.contains({a, b}), "constraint");
    }
    for (const auto& [e, opposite] : adj)
    {
        const auto [a, b] = e;
        for (const auto& [other, unused] : adj)
        {
            Check(Cross(p[a], p[b], p[other[0]], p[other[1]]) == false, "no crossing");
        }
        if (opposite.size() == 2)
        {
            const Id c = opposite[0];
            const Id d = opposite[1];
            const bool visible = std::none_of(graph.m_Segments.begin(), graph.m_Segments.end(),
                                              [&](auto s) { return Cross(p[c], p[d], p[s.m_From], p[s.m_To]); });
            if (visible && Cross(p[a], p[b], p[c], p[d]))
            {
                Check(ExactOrient2D(p[a], p[b], p[c]) * ExactPowerTest2D(p[a], 0., p[b], 0., p[c], 0., p[d], 0.) <= 0,
                      "visible empty circle");
            }
        }
    }
}

void TestSweep()
{
    PlanarGraph2D g;
    g.m_Points = {DVec2{0, 0}, DVec2{4, 0}, DVec2{1, 0}, DVec2{3, 0}, DVec2{2, -1}, DVec2{2, 1}, DVec2{1, 1}, DVec2{0, 0}};
    g.m_Segments = {{0, 1}, {3, 2}, {4, 5}, {2, 6}, {7, 1}};
    auto a = ArrangeSegments2D(g);
    Check(a.HasValue() && a->m_Graph.m_Points.size() == 8 && a->m_Graph.m_Segments.size() == 7 && a->m_DuplicatePoints == 1 &&
              a->m_MergedSegments == 6,
          "T, overlap and duplicates");
    g.m_Segments.push_back({0, 7});
    Check(ArrangeSegments2D(g).GetError().m_Status == GeometryStatus::DegenerateElement, "collapsed segment");
    g.m_Segments.back().m_To = 99;
    Check(ArrangeSegments2D(g).GetError().m_Status == GeometryStatus::IndexOutOfRange, "index");
    g.m_Points[0][0] = std::numeric_limits<double>::infinity();
    Check(ArrangeSegments2D(g).GetError().m_Status == GeometryStatus::NonFiniteInput, "finite");

    g.m_Points = {DVec2{0, 0}, DVec2{1, 1}, DVec2{0, 1}, DVec2{1, -1}};
    g.m_Segments = {{0, 1}, {0, 1}, {2, 3}};
    auto fractional = ArrangeSegments2D(g);
    Check(fractional.HasValue() && fractional->m_Graph.m_Points.size() == 5 && fractional->m_Graph.m_Segments.size() == 4 &&
              fractional->m_MergedSegments == 2,
          "fractional crossing");
    std::mt19937 rng(19);
    std::uniform_real_distribution<double> dist(-1, 1);
    for (int trial = 0; trial < 30; ++trial)
    {
        g = {};
        std::size_t count = 0;
        for (Id i = 0; i < 24; i += 2)
        {
            g.m_Points.emplace_back(dist(rng), dist(rng));
            g.m_Points.emplace_back(dist(rng), dist(rng));
            const auto& p = g.m_Points;
            for (auto [u, v, w] : g.m_Segments)
            {
                if (Cross(p[i], p[i + 1], p[u], p[v]))
                {
                    ++count;
                }
            }
            g.m_Segments.push_back({i, i + 1});
        }
        auto result = ArrangeSegments2D(g);
        Check(result.HasValue() && result->m_Graph.m_Points.size() == 24 + count &&
                  result->m_Graph.m_Segments.size() == 12 + 2 * count,
              "all pairs");
        auto mesh = BuildConstrainedDelaunay2D(g);
        Check(mesh.HasValue(), "random CDT");
        Validate(*mesh);
    }
}

void TestPolygon()
{
    using Raven::math::Vec2;
    const std::array<Vec2, 3> triangle{Vec2{0, 0}, Vec2{1, 0}, Vec2{0, 1}};
    const auto promoted = PlanarGraph2D::FromFloat(triangle);
    Check(TriangulatePolygon2D(promoted.m_Points).HasValue(), "float");
    std::vector<DVec2> p{DVec2{0, 0}, DVec2{4, 0}, DVec2{4, 4}, DVec2{2, 2}, DVec2{0, 4}};
    for (auto method : {PolygonMethod::EarClipping, PolygonMethod::Monotone})
    {
        auto faces = TriangulatePolygon2D(p, method);
        Check(faces.HasValue() && faces->size() == 3 && Area(p, *faces) == 12, "concave polygon");
        for (auto [a, b, c] : *faces)
        {
            auto center = (p[a] + p[b] + p[c]) * (1.0 / 3);
            Check(center[1] <= 2 + std::abs(center[0] - 2), "inside");
        }
        std::reverse(p.begin(), p.end());
    }
    auto sideways = p;
    for (auto& x : sideways)
    {
        std::swap(x[0], x[1]);
    }
    Check(TriangulatePolygon2D(sideways, PolygonMethod::Monotone).HasValue() == false && TriangulatePolygon2D(sideways).HasValue(),
          "non-monotone");
    std::swap(p[0], p[1]);
    Check(TriangulatePolygon2D(p).HasValue() == false, "self intersection");
}

void TestDomain()
{
    PlanarGraph2D g;
    Box(g, 0, 10);
    Box(g, 2, 8);
    Box(g, 4, 6);
    auto checkArea = [&](DomainRule rule, double expected) {
        auto mesh = BuildConstrainedDelaunay2D(g, rule);
        Check(mesh.HasValue() && Area(g.m_Points, mesh->m_Triangles) == expected, "winding");
        Validate(*mesh);
    };
    checkArea(DomainRule::EvenOdd, 68);
    RefinementOptions2D options;
    options.m_Domain = DomainRule::EvenOdd;
    options.m_MaxEdgeLength = 4;
    for (auto method : {RefinementMethod::Ruppert, RefinementMethod::Chew})
    {
        options.m_Method = method;
        auto nested = RefineDelaunay2D(g, options);
        Check(nested.HasValue() && std::abs(Area(nested->m_Arrangement.m_Graph.m_Points, nested->m_Triangles) - 68) < 1e-10,
              "refined nested area");
        Validate(*nested);
    }
    checkArea(DomainRule::NonZero, 100);
    for (int i = 4; i < 8; ++i)
    {
        g.m_Segments[i].m_Winding = -1;
    }
    checkArea(DomainRule::NonZero, 68);
    g.m_Segments.pop_back();
    Check(BuildConstrainedDelaunay2D(g, DomainRule::NonZero).HasValue() == false, "open domain");
    g = {};
    Box(g, 0, 4);
    Box(g, 6, 8);
    checkArea(DomainRule::EvenOdd, 20);
    g = {};
    Box(g, 0, 4);
    Box(g, 0, 4);
    auto doubled = BuildConstrainedDelaunay2D(g, DomainRule::EvenOdd);
    Check(doubled.HasValue() && doubled->m_Triangles.empty(), "coincident parity");
    checkArea(DomainRule::NonZero, 16);
    g = {};
    Box(g, 0, 4);
    g.m_Points.emplace_back(2, 0);
    g.m_Points.emplace_back(2, 4);
    g.m_Segments.insert(g.m_Segments.end(), {{0, 2, 0}, {1, 3, 0}, {4, 5, 0}});
    auto mesh = BuildConstrainedDelaunay2D(g, DomainRule::EvenOdd);
    Check(mesh.HasValue() && mesh->m_Arrangement.m_Graph.m_Points.size() == 7, "simultaneous crossings");
    Validate(*mesh);
}

void TestRefinement()
{
    PlanarGraph2D g;
    Box(g, 0, 4);
    g.m_Points[1][0] = 12;
    g.m_Points[2][0] = 12;
    RefinementOptions2D options;
    options.m_Domain = DomainRule::NonZero;
    options.m_MaxEdgeLength = 4;
    for (auto method : {RefinementMethod::Ruppert, RefinementMethod::Chew})
    {
        options.m_Method = method;
        auto mesh = RefineDelaunay2D(g, options);
        Check(mesh.HasValue(), "refinement");
        const auto& p = mesh->m_Arrangement.m_Graph.m_Points;
        Check(p.size() > 4 && Area(p, mesh->m_Triangles) == 48, "preserve area");
        Validate(*mesh);
        for (auto t : mesh->m_Triangles)
        {
            for (int j = 0; j < 3; ++j)
            {
                const auto u = p[t[(j + 1) % 3]] - p[t[j]];
                const auto v = p[t[(j + 2) % 3]] - p[t[j]];
                Check(std::hypot(u[0], u[1]) <= 4, "size");
                Check((u[0] * v[0] + u[1] * v[1]) <=
                          std::cos(20.0 * std::acos(-1.0) / 180) * std::hypot(u[0], u[1]) * std::hypot(v[0], v[1]),
                      "angle");
            }
        }
    }
    options.m_MaxSteinerPoints = 0;
    Check(RefineDelaunay2D(g, options).GetError().m_Status == GeometryStatus::CapacityExceeded, "budget");
    g.m_Points[1][0] = 40;
    Check(RefineDelaunay2D(g, options).GetError().m_Status == GeometryStatus::InvalidArgument, "acute");
}
}

int main()
{
    TestSweep();
    TestPolygon();
    TestDomain();
    TestRefinement();
    std::puts("GeometryMeshingTests passed");
}
