#include "Raven/Geometry/Weighted/RegularTriangulation3D.h"
#include "Raven/Geometry/Voronoi/Voronoi3D.h"
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Topology/TopologyValidation.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <set>

namespace
{
using namespace Raven::geometry;
using V = Raven::math::DVec3;
using Id = std::uint32_t;
using Points = std::vector<V>;
using Weights = std::vector<double>;

void Check(bool value, const char* pLabel)
{
    if (value == false)
    {
        std::fprintf(stderr, "FAIL %s\n", pLabel);
        std::exit(1);
    }
}

ConvexPolyhedron<double> Cube()
{
    ConvexPolyhedron<double> region;
    for (int i = 0; i < 8; ++i)
    {
        region.m_Vertices.emplace_back(double(i & 1), double((i >> 1) & 1), double((i >> 2) & 1));
    }
    for (auto f :
         std::vector<std::array<Id, 4>>{{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}})
    {
        region.m_Faces.AddFace(f);
    }
    return region;
}

void Dual(const Points& p, bool cube)
{
    auto mesh = BuildDelaunay3D(p);
    Check(mesh.HasValue(), "CG38 tetrahedra");
    auto dual = ComputeVoronoi3D(*mesh);
    Check(dual.HasValue(), "CG38 dual");
    if (cube)
    {
        Check(dual->m_Vertices.size() == 1 && dual->m_Edges.size() == 6 && dual->m_Faces.size() == 12, "cospherical collapse");
        for (const auto& cell : dual->m_Cells)
        {
            Check(cell.m_IsUnbounded && cell.m_Faces.size() == 3, "cube dual cell");
        }
    }
    for (Id i = 0; i < mesh->m_Mesh.m_Cells.size(); ++i)
    {
        auto t = mesh->m_Mesh.m_Cells[i];
        auto center = dual->m_Vertices[dual->m_TetToVertex[i]];
        for (Id j : t)
        {
            Check(std::abs((p[t[0]] - center).Length() - (p[j] - center).Length()) < 1e-9, "circumcenter");
        }
    }
    for (Id i = 0; i < dual->m_Faces.size(); ++i)
    {
        const auto& f = dual->m_Faces[i];
        for (Id j : f.m_Sites)
        {
            const auto& faces = dual->m_Cells[j].m_Faces;
            Check(std::count(faces.begin(), faces.end(), i) == 1, "dual incidence");
        }
        for (std::size_t j = 0; j < f.m_Edges.size(); ++j)
        {
            const auto& a = dual->m_Edges[f.m_Edges[j]];
            const auto& b = dual->m_Edges[f.m_Edges[(j + 1) % f.m_Edges.size()]];
            Check(a.m_Start != a.m_End &&
                      (a.m_Start == b.m_Start || a.m_Start == b.m_End || a.m_End == b.m_Start || a.m_End == b.m_End),
                  "dual chain");
            if (a.m_End == UINT32_MAX)
            {
                Check(std::abs(a.m_Direction.Length() - 1) < 1e-12, "ray");
            }
        }
    }
}

void CheckRegular(const Points& p, const Weights& w)
{
    auto regular = BuildRegular3D(p, w);
    Check(regular.HasValue(), "regular tetrahedra");
    for (auto [a, b, c, d] : regular->m_Mesh.m_Cells)
    {
        for (Id i = 0; i < p.size(); ++i)
        {
            Check(ExactPowerTest3D(p[a], w[a], p[b], w[b], p[c], w[c], p[d], w[d], p[i], w[i]) <= 0, "empty power sphere");
        }
    }
}

void Compare(const Points& p, const Weights& w)
{
    const auto region = Cube();
    auto fast = ComputePowerDiagram3D(p, w, region);
    auto slow = ComputePowerDiagram3D(p, w, region, CellSearch3D::AllPairs);
    for (const auto* pResult : {&fast, &slow})
    {
        if (pResult->HasValue() == false)
        {
            const auto& error = pResult->GetError();
            std::fprintf(stderr, "sites=%zu status=%u element=%llu\n", p.size(), static_cast<unsigned>(error.m_Status),
                         static_cast<unsigned long long>(error.m_Element));
        }
    }
    Check(fast.HasValue() && slow.HasValue(), "bounded diagrams");
    double sum = 0;
    for (Id i = 0; i < p.size(); ++i)
    {
        const auto& cell = fast->m_Cells[i];
        const auto& ref = slow->m_Cells[i];
        Check(std::abs(cell.m_Volume - ref.m_Volume) < 1e-10 && (cell.m_Centroid - ref.m_Centroid).Length() < 1e-9, "KD reference");
        sum += cell.m_Volume;
        if (cell.m_Volume == 0)
        {
            continue;
        }
        const auto& poly = cell.m_Shape;
        const auto topo = AnalyzeTopology(static_cast<Id>(poly.m_Vertices.size()), poly.m_Faces);
        Check(topo.HasValue() && topo->m_IsClosed && topo->m_IsManifold && topo->m_IsConsistentlyOriented, "closed cell");
        // 凸セルの全頂点で線形な power 差を調べれば、内部全体が最近傍半空間に含まれる。
        for (const auto& v : poly.m_Vertices)
        {
            auto power = [&](Id j) {
                const auto d = v - p[j];
                return V::Dot(d, d) - w[j];
            };
            for (Id j = 0; j < p.size(); ++j)
            {
                Check(power(i) <= power(j) + 1e-10, "power halfspace");
            }
        }
        for (Id k = 0; k < cell.m_Sources.size(); ++k)
        {
            const auto& source = cell.m_Sources[k];
            const auto j = source.m_Neighbor;
            if (j == UINT32_MAX)
            {
                Check(source.m_RegionFace < 6, "region source");
                continue;
            }
            const auto& other = fast->m_Cells[j];
            Check(std::any_of(other.m_Sources.begin(), other.m_Sources.end(), [&](auto s) { return s.m_Neighbor == i; }),
                  "reciprocal cap");
            for (Id v : poly.m_Faces.GetFace(k))
            {
                auto u = poly.m_Vertices[v] - p[i];
                auto d = poly.m_Vertices[v] - p[j];
                Check(std::abs(V::Dot(u, u) - w[i] - V::Dot(d, d) + w[j]) < 1e-10, "cap plane");
            }
        }
    }
    Check(std::abs(sum - 1) < 1e-10, "partition volume");
}

void TestClip()
{
    auto cube = Cube();
    auto full = MakeRegionCell3D(cube);
    Check(full.HasValue() && std::abs(full->m_Volume - 1) < 1e-12, "cube");
    auto half = ClipCell3D(*full, V{0.5, 0, 0}, V{0.5, 1, 0}, V{0.5, 0, 1}, 17);
    Check(half.HasValue() && std::abs(half->m_Volume - 0.5) < 1e-12 && (half->m_Centroid - V{0.25, 0.5, 0.5}).Length() < 1e-12,
          "half");
    auto quarter = ClipCell3D(*half, V{0, 0.5, 0}, V{0, 0.5, 1}, V{1, 0.5, 0}, 18);
    Check(quarter.HasValue() && std::abs(quarter->m_Volume - 0.25) < 1e-12, "quarter");
    std::set<Id> neighbors;
    for (auto s : quarter->m_Sources)
    {
        neighbors.insert(s.m_Neighbor);
    }
    Check(neighbors.contains(17) && neighbors.contains(18), "inherited caps");
    auto tangent = ClipCell3D(*full, V{0, 0, 0}, V{0, 1, 0}, V{0, 0, 1}, 1);
    Check(tangent.HasValue() && tangent->m_Volume == 0, "touch");
    cube.m_Vertices[7] = V{0.5, 0.5, 0.5};
    Check(MakeRegionCell3D(cube).HasValue() == false, "nonconvex");
}

void TestPower()
{
    auto region = Cube();
    auto p = region.m_Vertices;
    Dual(p, true);
    Compare(p, Weights(8, 0));
    auto diagram = ComputeBoundedVoronoi3D(p, region);
    for (const auto& c : diagram->m_Cells)
    {
        Check(std::abs(c.m_Volume - 0.125) < 1e-12, "octant");
    }
    p.emplace_back(0.5, 0.5, 0.5);
    Dual(p, false);
    Weights w(p.size(), 0);
    w.back() = -10;
    auto hidden = BuildRegular3D(p, w);
    Check(hidden.HasValue() && hidden->m_IsHidden.back(), "hidden");
    Check(ComputePowerDiagram3D(p, w, region)->m_Cells.back().m_Volume == 0, "empty cell");
    CheckRegular(p, w);
    std::swap(p[0], p.back());
    std::swap(w[0], w.back());
    Check(BuildRegular3D(p, w)->m_IsHidden.front(), "early site removed");
    p.push_back(p[1]);
    w.push_back(1);
    auto duplicate = BuildRegular3D(p, w);
    Check(duplicate.HasValue() && duplicate->m_IsHidden[1] && duplicate->m_IsHidden.back() == false, "duplicate weight");
    Check(ComputePowerDiagram3D(p, w, region)->m_Cells[1].m_Volume == 0, "duplicate empty");
    Check(BuildRegular3D(p, Weights{}).HasValue() == false, "weight size");
    w[0] = std::numeric_limits<double>::infinity();
    Check(ComputePowerDiagram3D(p, w, region).HasValue() == false, "infinite weight");
    const Points pair{V{0, 0, 0}, V{1, 0, 0}};
    const auto split = ComputePowerDiagram3D(pair, Weights{0.5, 0}, region);
    Check(split.HasValue() && std::abs(split->m_Cells[0].m_Volume - 0.75) < 1e-12, "weight sign");
    Points lattice;
    for (int i = 0; i < 27; ++i)
    {
        lattice.emplace_back((i % 3) * 0.5, ((i / 3) % 3) * 0.5, (i / 9) * 0.5);
    }
    Dual(lattice, false);
    Compare(lattice, Weights(lattice.size(), 0));
    auto volume = BuildDelaunay3D(lattice);
    auto dual = ComputeVoronoi3D(*volume);
    Check(dual->m_Cells[13].m_IsUnbounded == false && dual->m_Cells[13].m_Faces.size() == 6, "bounded dual");
    auto same = BuildRegular3D(lattice, Weights(lattice.size(), 3));
    Check(same.HasValue() && same->m_Mesh.m_Cells == volume->m_Mesh.m_Cells, "equal tetrahedra");
    lattice.emplace_back(10, 0, 0);
    Weights heavy(lattice.size(), 0);
    heavy.back() = 101;
    Compare(lattice, heavy);
    heavy.back() = 104;
    Compare(lattice, heavy);
    const auto dominated = ComputePowerDiagram3D(lattice, heavy, region);
    Check(dominated.HasValue() && std::abs(dominated->m_Cells.back().m_Volume - 1) < 1e-12, "distant heavy site");
}
}

int main()
{
    TestClip();
    TestPower();
    std::mt19937 engine(41);
    std::uniform_real_distribution<double> sample(0, 1);
    for (int trial = 0; trial < 5; ++trial)
    {
        Points p;
        Weights w;
        for (int i = 0; i < 40; ++i)
        {
            p.emplace_back(sample(engine), sample(engine), sample(engine));
            w.push_back(sample(engine) * 0.15);
        }
        Dual(p, false);
        CheckRegular(p, w);
        Compare(p, w);
        Compare(p, Weights(p.size(), 0));
        auto ordinary = ComputeBoundedVoronoi3D(p, Cube());
        auto equal = ComputePowerDiagram3D(p, Weights(p.size(), 2), Cube());
        Check(ordinary.HasValue() && equal.HasValue(), "equal construction");
        for (Id i = 0; i < p.size(); ++i)
        {
            Check(ordinary->m_Cells[i].m_Volume == equal->m_Cells[i].m_Volume, "equal weights");
        }
    }
    std::puts("GeometryVoronoi3DTests passed");
}
