#include "Raven/Geometry/Implicit/ImplicitGeometry.h"
#include "Raven/Geometry/Topology/TopologyValidation.h"
#include "Raven/Math/Geometry/ClosestPoint.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <numbers>

namespace Raven::geometry
{
namespace
{
using V = math::DVec3;
using Id = std::uint32_t;
using Mesh = ProcessingMesh;
using Edge = SurfaceEdge;
constexpr auto invalid = GeometryStatus::InvalidArgument;
constexpr auto broken = GeometryStatus::BrokenConnectivity;
constexpr double infinity = std::numeric_limits<double>::infinity();
bool Finite(V v)
{
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}
V Unit(V v)
{
    return v.Length() > 0 ? v * (1 / v.Length()) : V{};
}
unsigned Cube(unsigned n)
{
    return n * n * n;
}
bool GridSize(unsigned n, double h)
{
    return n > 0 && n <= 64 && h > 0 && std::isfinite(h);
}
GeometryResult<TopologyReport> Inspect(const Mesh& m)
{
    if (m.m_Points.size() >= UINT32_MAX || m.m_Faces.empty())
    {
        return MakeGeometryError(invalid);
    }
    auto report = AnalyzeTopology(static_cast<Id>(m.m_Points.size()), PolygonList::FromTriangles(m.m_Faces));
    if (report.HasValue() == false)
    {
        return MakeGeometryError(report.GetError());
    }
    if (report->m_IsManifold == false || report->m_IsConsistentlyOriented == false)
    {
        return MakeGeometryError(broken);
    }
    for (auto x : m.m_Points)
    {
        if (Finite(x) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput);
        }
    }
    for (auto f : m.m_Faces)
    {
        const auto& p = m.m_Points;
        auto normal = V::Cross(p[f[1]] - p[f[0]], p[f[2]] - p[f[0]]);
        if (Finite(normal) == false || normal.Length() == 0)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement);
        }
    }
    return report;
}
// 単位方向に正規化してから符号付き立体角の半角を求める。
double HalfAngle(const std::vector<V>& p, TetFace f, V q)
{
    auto a = Unit(p[f[0]] - q);
    auto b = Unit(p[f[1]] - q);
    auto c = Unit(p[f[2]] - q);
    return std::atan2(V::Dot(a, V::Cross(b, c)), 1 + V::Dot(a, b) + V::Dot(b, c) + V::Dot(c, a));
}
}
GeometryResult<RegionSample> QueryRegion(const Mesh& m, V q)
{
    auto r = Inspect(m);
    if (r.HasValue() == false)
    {
        return MakeGeometryError(r.GetError());
    }
    if (Finite(q) == false)
    {
        return MakeGeometryError(invalid);
    }
    Region region = Region::Ambiguous;
    if (r->m_IsClosed)
    {
        auto location = ClassifyClosedSurface(m.m_Points, m.m_Faces, q);
        if (location.HasValue() == false)
        {
            return MakeGeometryError(location.GetError());
        }
        if (*location == SolidLocation::Boundary)
        {
            return RegionSample{Region::Boundary, 0};
        }
        region = *location == SolidLocation::Inside ? Region::Inside : Region::Outside;
    }
    // 閉じていない面の立体角は整数にならない。符号付きの診断値と偶奇分類を分ける。
    double sum = 0;
    const auto& p = m.m_Points;
    for (auto f : m.m_Faces)
    {
        if (region == Region::Ambiguous &&
            (math::geometry::ClosestPointOnTriangle(q, p[f[0]], p[f[1]], p[f[2]]).m_Point - q).Length() <=
                32 * std::numeric_limits<double>::epsilon() * std::max((p[f[0]] - p[f[1]]).Length(), (p[f[0]] - p[f[2]]).Length()))
        {
            return RegionSample{Region::Boundary, 0};
        }
        sum += HalfAngle(p, f, q);
    }
    return RegionSample{region, sum / (2 * std::numbers::pi)};
}
GeometryResult<DistanceGrid> PropagateDistance(const DistanceGrid& seeds, DistanceMethod method)
{
    unsigned n = seeds.m_Divisions;
    double h = seeds.m_Step;
    if (GridSize(n, h) == false || seeds.m_Distance.size() != Cube(n + 1))
    {
        return MakeGeometryError(invalid);
    }
    DistanceGrid result = seeds;
    auto& d = result.m_Distance;
    const unsigned w = n + 1;
    const Id stride[] = {1, w, w * w};
    std::vector<bool> accepted(d.size());
    bool found = false;
    for (Id i = 0; i < d.size(); ++i)
    {
        if (std::isnan(d[i]) || d[i] < 0)
        {
            return MakeGeometryError(invalid, i);
        }
        if (d[i] < infinity)
        {
            found = true;
        }
    }
    if (found == false)
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    // 各軸の上流最小値から |grad T|=1 の因果的な根を選ぶ。領域外の近傍は使わない。
    auto update = [&](Id i) {
        double a[3] = {infinity, infinity, infinity};
        for (int k = 0; k < 3; ++k)
        {
            auto s = stride[k];
            auto x = i / s % w;
            auto read = [&](Id j) {
                if (method == DistanceMethod::Sweeping || accepted[j])
                {
                    a[k] = std::min(a[k], d[j]);
                }
            };
            if (x > 0)
            {
                read(i - s);
            }
            if (x < n)
            {
                read(i + s);
            }
        }
        std::sort(a, a + 3);
        if (a[0] == infinity)
        {
            return infinity;
        }
        double root = h;
        double sum = 0;
        double squares = 0;
        for (int k = 1; k < 3 && a[k] - a[0] < root; ++k)
        {
            double v = a[k] - a[0];
            sum += v;
            squares += v * v;
            root = (sum + std::sqrt(std::max(0.0, sum * sum + (k + 1) * (h * h - squares)))) / (k + 1);
        }
        return a[0] + root;
    };
    if (method == DistanceMethod::Marching)
    {
        using Item = std::pair<double, Id>;
        std::priority_queue<Item, std::vector<Item>, std::greater<>> heap;
        for (Id i = 0; i < d.size(); ++i)
        {
            if (d[i] < infinity)
            {
                heap.emplace(d[i], i);
            }
        }
        while (heap.empty() == false)
        {
            auto [value, i] = heap.top();
            heap.pop();
            if (accepted[i] || value != d[i])
            {
                continue;
            }
            accepted[i] = true;
            auto visit = [&](Id j) {
                if (accepted[j] || seeds.m_Distance[j] < infinity)
                {
                    return;
                }
                double next = update(j);
                if (next < d[j])
                {
                    d[j] = next;
                    heap.emplace(next, j);
                }
            };
            for (auto s : stride)
            {
                if (i / s % w > 0)
                {
                    visit(i - s);
                }
                if (i / s % w < n)
                {
                    visit(i + s);
                }
            }
        }
    }
    else if (method == DistanceMethod::Sweeping)
    {
        bool changed = true;
        for (unsigned pass = 0; pass <= n && changed; ++pass)
        {
            changed = false;
            for (int mask = 0; mask < 8; ++mask)
            {
                for (Id j = 0; j < d.size(); ++j)
                {
                    Id i = 0;
                    for (int k = 0; k < 3; ++k)
                    {
                        auto x = j / stride[k] % w;
                        i += ((mask >> k) & 1 ? n - x : x) * stride[k];
                    }
                    if (seeds.m_Distance[i] < infinity)
                    {
                        continue;
                    }
                    double next = update(i);
                    if (next < d[i])
                    {
                        changed = true;
                        d[i] = next;
                    }
                }
            }
        }
        if (changed)
        {
            return MakeGeometryError(GeometryStatus::CapacityExceeded);
        }
    }
    else
    {
        return MakeGeometryError(invalid);
    }
    if (std::find(d.begin(), d.end(), infinity) != d.end())
    {
        return MakeGeometryError(invalid);
    }
    return result;
}
namespace
{
Edge Key(Id a, Id b)
{
    return {std::min(a, b), std::max(a, b)};
}
struct Hermite
{
    V m_Point;
    V m_Normal;
    Id m_Index;
};
struct Extractor
{
    const FieldGrid& m_Grid;
    const NormalField& m_Gradient;
    bool m_Dual;
    unsigned m_W;
    std::array<Id, 3> m_Stride;
    IsoSurface m_Result;
    std::map<Edge, Hermite> m_Cuts;
    std::map<Id, Id> m_Cells;
    V Position(Id i) const
    {
        const auto w = m_W;
        return m_Grid.m_Origin + V{double(i % w), double(i / w % w), double(i / w / w)} * m_Grid.m_Step;
    }
    double Value(Id i) const
    {
        // 格子点を通る面でも交点を別辺で重ねないよう、ゼロだけ外側へ微小にずらす。
        return m_Grid.m_Samples[i] == 0 ? m_Grid.m_Step * 1e-7 : m_Grid.m_Samples[i];
    }
    V Gradient(Id i) const
    {
        V g{};
        for (int k = 0; k < 3; ++k)
        {
            auto s = m_Stride[k];
            auto x = i / s % m_W;
            auto a = x == 0 ? i : i - s;
            auto b = x == m_W - 1 ? i : i + s;
            g[k] = (Value(b) - Value(a)) / double((b - a) / s);
        }
        return g;
    }
    Id Vertex(V p, V normal)
    {
        auto& points = m_Result.m_Mesh.m_Points;
        points.push_back(p);
        m_Result.m_Normals.push_back(Unit(normal));
        return static_cast<Id>(points.size() - 1);
    }
    bool Cut(Edge e)
    {
        if (m_Cuts.contains(e))
        {
            return true;
        }
        auto [a, b] = e;
        double t = Value(a) / (Value(a) - Value(b));
        auto p = Position(a) * (1 - t) + Position(b) * t;
        auto normal = m_Gradient ? m_Gradient(p) : Gradient(a) * (1 - t) + Gradient(b) * t;
        if (Finite(p) == false || Finite(normal) == false || normal.Length() == 0)
        {
            return false;
        }
        m_Cuts.emplace(e, Hermite{p, Unit(normal), m_Dual ? 0 : Vertex(p, normal)});
        return true;
    }
    bool DualVertex(Id base, const std::map<Edge, Edge>& arcs)
    {
        V center{};
        V normal{};
        for (auto& [key, to] : arcs)
        {
            auto& hit = m_Cuts.at(key);
            center = center + hit.m_Point;
            normal = normal + hit.m_Normal;
        }
        center = center * (1.0 / static_cast<double>(arcs.size()));
        // 交点重心を原点にして QEF の正規方程式を解く。平面・稜線の自由方向だけが暴走しないよう正則化する。
        double a[3][4]{};
        for (int j = 0; j < 3; ++j)
        {
            a[j][j] = 1e-7;
        }
        for (auto& [key, to] : arcs)
        {
            auto& hit = m_Cuts.at(key);
            auto n = hit.m_Normal;
            for (int i = 0; i < 3; ++i)
            {
                for (int j = 0; j < 3; ++j)
                {
                    a[i][j] += n[i] * n[j];
                }
                a[i][3] += n[i] * V::Dot(n, hit.m_Point - center);
            }
        }
        for (int i = 0; i < 3; ++i)
        {
            double pivot = a[i][i];
            if (pivot <= 0)
            {
                return false;
            }
            for (int k = i; k < 4; ++k)
            {
                a[i][k] /= pivot;
            }
            for (int j = 0; j < 3; ++j)
            {
                if (j != i)
                {
                    double factor = a[j][i];
                    for (int k = i; k < 4; ++k)
                    {
                        a[j][k] -= factor * a[i][k];
                    }
                }
            }
        }
        auto low = Position(base);
        V point{};
        for (int i = 0; i < 3; ++i)
        {
            point[i] = std::clamp(center[i] + a[i][3], low[i], low[i] + m_Grid.m_Step);
        }
        for (auto& [key, to] : arcs)
        {
            auto& hit = m_Cuts.at(key);
            m_Result.m_MaxQefResidual = std::max(m_Result.m_MaxQefResidual, std::abs(V::Dot(hit.m_Normal, point - hit.m_Point)));
        }
        if (normal.Length() == 0)
        {
            return false;
        }
        m_Cells.emplace(base, Vertex(point, normal));
        return true;
    }
    bool Cell(Id base)
    {
        std::map<Edge, Edge> arcs;
        for (int k = 0; k < 3; ++k)
        {
            Id u = m_Stride[(k + 1) % 3];
            Id v = m_Stride[(k + 2) % 3];
            for (int side = 0; side < 2; ++side)
            {
                Id a = base + side * m_Stride[k];
                Id ring[] = {a, a + u, a + u + v, a + v};
                if (side == 0)
                {
                    std::swap(ring[1], ring[3]);
                }
                Edge cuts[4];
                int count = 0;
                for (int j = 0; j < 4; ++j)
                {
                    auto x = ring[j];
                    auto y = ring[(j + 1) % 4];
                    if ((Value(x) < 0) != (Value(y) < 0))
                    {
                        cuts[count] = Key(x, y);
                        if (Cut(cuts[count]) == false)
                        {
                            return false;
                        }
                        ++count;
                    }
                }
                if (count == 0)
                {
                    continue;
                }
                // 隣り合う立方体は同じ面の双線形補間の鞍点を使い、同じ対角線を選ぶ。
                bool start = Value(ring[0]) > 0;
                if (count == 2)
                {
                    for (int j = 0; j < 4; ++j)
                    {
                        if ((Value(ring[j]) < 0) != (Value(ring[(j + 1) % 4]) < 0))
                        {
                            start = Value(ring[j]) > 0;
                            break;
                        }
                    }
                }
                int offset = count == 4 && Value(ring[0]) * Value(ring[2]) < Value(ring[1]) * Value(ring[3]) ? 1 : 0;
                for (int j = 0; j < count; j += 2)
                {
                    auto x = cuts[(j + offset) % count];
                    auto y = cuts[(j + offset + 1) % count];
                    if (start == (offset == 0))
                    {
                        arcs[x] = y;
                    }
                    else
                    {
                        arcs[y] = x;
                    }
                }
            }
        }
        if (arcs.empty())
        {
            return true;
        }
        if (m_Dual && DualVertex(base, arcs) == false)
        {
            return false;
        }
        while (arcs.empty() == false)
        {
            Edge first = arcs.begin()->first;
            auto e = first;
            std::vector<Id> loop;
            do
            {
                auto it = arcs.find(e);
                if (it == arcs.end())
                {
                    return false;
                }
                loop.push_back(m_Cuts.at(e).m_Index);
                e = it->second;
                arcs.erase(it);
            } while (e != first);
            if (loop.size() < 3)
            {
                return false;
            }
            if (m_Dual)
            {
                return arcs.empty();
            }
            auto& faces = m_Result.m_Mesh.m_Faces;
            if (loop.size() == 3)
            {
                faces.push_back({loop[0], loop[1], loop[2]});
                continue;
            }
            V p{};
            V n{};
            for (auto i : loop)
            {
                p = p + m_Result.m_Mesh.m_Points[i];
                n = n + m_Result.m_Normals[i];
            }
            Id center = Vertex(p * (1.0 / static_cast<double>(loop.size())), n);
            for (size_t j = 0; j < loop.size(); ++j)
            {
                faces.push_back({center, loop[j], loop[(j + 1) % loop.size()]});
            }
        }
        return true;
    }
    bool Visit(Id base, Id width)
    {
        ++m_Result.m_VisitedNodes;
        if (width == 1)
        {
            return Cell(base);
        }
        // ブロック内部も検査し、隅だけでは見落とす小さな閉曲面を残す。交差葉は全て同じ深さに揃える。
        bool mixed = false;
        for (Id z = 0; z <= width && mixed == false; ++z)
        {
            for (Id y = 0; y <= width && mixed == false; ++y)
            {
                for (Id x = 0; x <= width; ++x)
                {
                    if ((Value(base + x + y * m_W + z * m_W * m_W) < 0) != (Value(base) < 0))
                    {
                        mixed = true;
                        break;
                    }
                }
            }
        }
        if (mixed == false)
        {
            return true;
        }
        for (Id j = 0; j < 8; ++j)
        {
            Id offset = (j % 2 + j / 2 % 2 * m_W + j / 4 * m_W * m_W) * (width / 2);
            if (Visit(base + offset, width / 2) == false)
            {
                return false;
            }
        }
        return true;
    }
    bool Connect()
    {
        for (auto& [e, hit] : m_Cuts)
        {
            auto [a, b] = e;
            int k = b - a == 1 ? 0 : (b - a == m_W ? 1 : 2);
            auto u = m_Stride[(k + 1) % 3];
            auto v = m_Stride[(k + 2) % 3];
            Id ring[] = {a - u - v, a - v, a, a - u};
            for (auto& i : ring)
            {
                if (m_Cells.contains(i) == false)
                {
                    return false;
                }
                i = m_Cells.at(i);
            }
            if (Value(a) > 0)
            {
                std::swap(ring[1], ring[3]);
            }
            auto& f = m_Result.m_Mesh.m_Faces;
            f.push_back({ring[0], ring[1], ring[2]});
            f.push_back({ring[0], ring[2], ring[3]});
        }
        return true;
    }
};
GeometryResult<IsoSurface> Extract(const FieldGrid& g, const NormalField& gradient, bool dual, bool tree)
{
    auto n = g.m_Divisions;
    auto w = n + 1;
    if (GridSize(n, g.m_Step) == false || Finite(g.m_Origin) == false || g.m_Samples.size() != Cube(w) + Cube(n) ||
        (tree && (n & (n - 1)) != 0))
    {
        return MakeGeometryError(invalid);
    }
    Extractor ex{g, gradient, dual, w, {1, w, w * w}, {}, {}, {}};
    for (Id i = 0; i < Cube(w); ++i)
    {
        if (std::isfinite(g.m_Samples[i]) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, i);
        }
        for (auto s : ex.m_Stride)
        {
            if ((i / s % w == 0 || i / s % w == n) && g.m_Samples[i] <= 0)
            {
                return MakeGeometryError(invalid, i);
            }
        }
    }
    if (tree)
    {
        if (ex.Visit(0, n) == false)
        {
            return MakeGeometryError(broken);
        }
    }
    else
    {
        for (Id z = 0; z < n; ++z)
        {
            for (Id y = 0; y < n; ++y)
            {
                for (Id x = 0; x < n; ++x)
                {
                    Id base = x + y * w + z * w * w;
                    if (ex.Visit(base, 1) == false)
                    {
                        return MakeGeometryError(broken, base);
                    }
                }
            }
        }
    }
    if (dual && ex.Connect() == false)
    {
        return MakeGeometryError(broken);
    }
    auto report = Inspect(ex.m_Result.m_Mesh);
    if (report.HasValue() == false || report->m_IsClosed == false)
    {
        return MakeGeometryError(broken);
    }
    for (auto v : ex.m_Result.m_Normals)
    {
        if (Finite(v) == false || v.Length() == 0)
        {
            return MakeGeometryError(invalid);
        }
    }
    return std::move(ex.m_Result);
}
}
GeometryResult<IsoSurface> MarchingCubes(const FieldGrid& grid)
{
    return Extract(grid, {}, false, false);
}
GeometryResult<IsoSurface> DualContouring(const FieldGrid& grid, const NormalField& gradient, bool octree)
{
    return Extract(grid, gradient, true, octree);
}
namespace
{
using Polygon = std::vector<V>;
struct Plane
{
    V m_Normal;
    V m_Origin;
};
double Side(Plane plane, V p)
{
    return V::Dot(plane.m_Normal, p - plane.m_Origin);
}
bool Partition(std::vector<Polygon>& pieces, Plane plane, double eps)
{
    std::vector<Polygon> next;
    for (auto& face : pieces)
    {
        Polygon positive;
        Polygon negative;
        bool above = false;
        bool below = false;
        for (size_t i = 0; i < face.size(); ++i)
        {
            V a = face[i];
            V b = face[(i + 1) % face.size()];
            double x = Side(plane, a);
            double y = Side(plane, b);
            if (x >= -eps)
            {
                positive.push_back(a);
            }
            if (x <= eps)
            {
                negative.push_back(a);
            }
            above = above || x > eps;
            below = below || x < -eps;
            if ((x > eps && y < -eps) || (x < -eps && y > eps))
            {
                V cut = a + (b - a) * (x / (x - y));
                positive.push_back(cut);
                negative.push_back(cut);
            }
        }
        if (above && below)
        {
            next.push_back(std::move(positive));
            next.push_back(std::move(negative));
        }
        else
        {
            next.push_back(std::move(face));
        }
    }
    pieces = std::move(next);
    return pieces.size() <= 8192;
}
bool Inside(const Mesh& m, V q)
{
    double angle = 0;
    for (auto f : m.m_Faces)
    {
        angle += HalfAngle(m.m_Points, f, q);
    }
    return std::abs(angle) > std::numbers::pi;
}
V Average(const Polygon& poly)
{
    V center{};
    for (auto p : poly)
    {
        center = center + p;
    }
    return center * (1.0 / static_cast<double>(poly.size()));
}
}
GeometryResult<Mesh> MeshBoolean(const Mesh& a, const Mesh& b, SolidOperation op, double eps)
{
    if (std::isfinite(eps) == false || eps <= 0 ||
        (op != SolidOperation::Union && op != SolidOperation::Intersection && op != SolidOperation::Difference))
    {
        return MakeGeometryError(invalid);
    }
    for (auto pMesh : {&a, &b})
    {
        auto r = Inspect(*pMesh);
        if (r.HasValue() == false || r->m_IsClosed == false)
        {
            return MakeGeometryError(broken);
        }
    }
    std::vector<Polygon> kept;
    auto combine = [op](bool x, bool y) {
        return op == SolidOperation::Union ? x || y : (op == SolidOperation::Intersection ? x && y : x && y == false);
    };
    for (int pass = 0; pass < 2; ++pass)
    {
        const auto& source = pass == 0 ? a : b;
        const auto& other = pass == 0 ? b : a;
        for (auto f : source.m_Faces)
        {
            Polygon tri;
            for (auto i : f)
            {
                tri.push_back(source.m_Points[i]);
            }
            auto normal = Unit(V::Cross(tri[1] - tri[0], tri[2] - tri[0]));
            std::vector<Polygon> pieces{tri};
            // 相手の支持平面で交線を作る。共面では三辺を面内の切断線として重なり領域も分離する。
            for (auto t : other.m_Faces)
            {
                auto& p = other.m_Points;
                auto n = Unit(V::Cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]]));
                Plane plane{n, p[t[0]]};
                if (std::all_of(tri.begin(), tri.end(), [&](V v) { return std::abs(Side(plane, v)) <= eps; }))
                {
                    for (int j = 0; j < 3; ++j)
                    {
                        auto x = p[t[j]];
                        if (Partition(pieces, {Unit(V::Cross(n, p[t[(j + 1) % 3]] - x)), x}, eps) == false)
                        {
                            return MakeGeometryError(GeometryStatus::CapacityExceeded);
                        }
                    }
                }
                else if (Partition(pieces, plane, eps) == false)
                {
                    return MakeGeometryError(GeometryStatus::CapacityExceeded);
                }
            }
            for (auto& piece : pieces)
            {
                auto c = Average(piece);
                auto delta = normal * (4 * eps);
                bool minus = Inside(other, c - delta);
                bool plus = Inside(other, c + delta);
                // 両側の占有が変わる面だけ残す。共面の重複は先の入力が所有する。
                if (pass == 1 && minus != plus)
                {
                    continue;
                }
                // 反転した入力や空洞の内壁でも、頂点順だけから内側を仮定しない。
                bool sourceMinus = Inside(source, c - delta);
                bool sourcePlus = Inside(source, c + delta);
                if (sourceMinus == sourcePlus)
                {
                    return MakeGeometryError(GeometryStatus::DegenerateElement);
                }
                bool left = pass == 0 ? combine(sourceMinus, minus) : combine(minus, sourceMinus);
                bool right = pass == 0 ? combine(sourcePlus, plus) : combine(plus, sourcePlus);
                if (left == right)
                {
                    continue;
                }
                if (right)
                {
                    std::reverse(piece.begin(), piece.end());
                }
                kept.push_back(std::move(piece));
            }
        }
    }
    Mesh result;
    if (kept.empty())
    {
        return result;
    }
    auto& points = result.m_Points;
    auto weld = [&](V v) {
        for (Id j = 0; j < points.size(); ++j)
        {
            if ((v - points[j]).Length() <= eps)
            {
                return j;
            }
        }
        points.push_back(v);
        return static_cast<Id>(points.size() - 1);
    };
    for (auto& poly : kept)
    {
        for (auto v : poly)
        {
            weld(v);
        }
    }
    const Id count = static_cast<Id>(points.size());
    // 支持平面が交線の外まで延びた箇所の T 字接続を、同一直線上の分割点を共有して解消する。
    for (auto& poly : kept)
    {
        Id center = weld(Average(poly));
        for (size_t i = 0; i < poly.size(); ++i)
        {
            auto x = poly[i];
            auto y = poly[(i + 1) % poly.size()];
            auto d = y - x;
            double length = d.Length();
            if (length <= eps)
            {
                return MakeGeometryError(GeometryStatus::DegenerateElement);
            }
            auto axis = Unit(d);
            std::vector<std::pair<double, Id>> along;
            for (Id j = 0; j < count; ++j)
            {
                auto offset = points[j] - x;
                double t = V::Dot(axis, offset);
                if (t >= -eps && t <= length + eps && (offset - axis * t).Length() <= eps)
                {
                    along.emplace_back(t, j);
                }
            }
            std::sort(along.begin(), along.end());
            for (size_t j = 1; j < along.size(); ++j)
            {
                result.m_Faces.push_back({center, along[j - 1].second, along[j].second});
            }
        }
    }
    auto report = Inspect(result);
    if (report.HasValue() == false || report->m_IsClosed == false)
    {
        return MakeGeometryError(broken);
    }
    return result;
}
GeometryResult<IsoSurface> ReconstructPoisson(std::span<const OrientedSample> cloud, V origin, double step, unsigned n)
{
    if (cloud.empty() || n < 4 || n > 32 || GridSize(n, step) == false || Finite(origin) == false)
    {
        return MakeGeometryError(invalid);
    }
    auto w = n + 1;
    auto size = Cube(w);
    const Id strides[] = {1, w, w * w};
    std::vector<V> field(size);
    auto interpolate = [&](V point, auto visit) {
        V x = (point - origin) * (1 / step);
        Id base = 0;
        for (int k = 0; k < 3; ++k)
        {
            if (std::isfinite(x[k]) == false || x[k] < 1 || x[k] >= n - 1)
            {
                return false;
            }
            auto i = static_cast<Id>(x[k]);
            base += i * strides[k];
            x[k] -= i;
        }
        for (int mask = 0; mask < 8; ++mask)
        {
            Id index = base;
            double weight = 1;
            for (int k = 0; k < 3; ++k)
            {
                if ((mask >> k) & 1)
                {
                    index += strides[k];
                    weight *= x[k];
                }
                else
                {
                    weight *= 1 - x[k];
                }
            }
            visit(index, weight);
        }
        return true;
    };
    for (auto sample : cloud)
    {
        if (Finite(sample.m_Normal) == false || sample.m_Normal.Length() == 0)
        {
            return MakeGeometryError(invalid);
        }
        if (interpolate(sample.m_Position, [&](Id i, double t) { field[i] = field[i] + Unit(sample.m_Normal) * t; }) == false)
        {
            return MakeGeometryError(invalid);
        }
    }
    using Sparse = math::SparseMatrix<double>;
    std::vector<Sparse::Entry> entries;
    std::vector<double> rhs(size);
    std::vector<double> x(size);
    std::vector<double> diagonal(size);
    auto boundary = [&](Id i) {
        for (auto s : strides)
        {
            if (i / s % w == 0 || i / s % w == n)
            {
                return true;
            }
        }
        return false;
    };
    // 外向き法線は外側に増える場の勾配。外周をゼロに固定し、固定列も除いて対称正定値を維持する。
    for (Id i = 0; i < size; ++i)
    {
        diagonal[i] = boundary(i) ? 1 : 6;
        entries.push_back({i, i, diagonal[i]});
        if (boundary(i))
        {
            continue;
        }
        for (int k = 0; k < 3; ++k)
        {
            Id s = strides[k];
            rhs[i] += (field[i - s][k] - field[i + s][k]) * (step * 0.5);
            for (Id j : {i - s, i + s})
            {
                if (boundary(j) == false)
                {
                    entries.push_back({i, j, -1});
                }
            }
        }
    }
    auto matrix = Sparse::FromCOO(size, size, entries);
    auto pre = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    if (matrix.has_value() == false || pre.has_value() == false)
    {
        return MakeGeometryError(invalid);
    }
    math::IterativeSolveOptions<double> options;
    options.m_Tolerance = 1e-8;
    auto solve = math::SolveMatrixFreePCG<double>(*matrix, rhs, x, *pre, options);
    if (solve.m_Status != math::MatrixFreeStatus::Converged)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    double level = 0;
    for (auto sample : cloud)
    {
        interpolate(sample.m_Position, [&](Id i, double t) { level += x[i] * t; });
    }
    level /= static_cast<double>(cloud.size());
    if (level >= 0)
    {
        return MakeGeometryError(invalid);
    }
    for (auto& value : x)
    {
        value -= level;
    }
    x.resize(size + Cube(n));
    return MarchingCubes({origin, step, n, std::move(x)});
}
}
