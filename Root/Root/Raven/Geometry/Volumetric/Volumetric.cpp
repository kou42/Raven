#include "Raven/Geometry/Volumetric/Volumetric.h"
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Math/Geometry/ClosestPoint.h"
#include "Raven/Math/Geometry/TetrahedronQuality.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace Raven::geometry
{
namespace
{
using V = math::DVec3;
using Id = std::uint32_t;
using Points = std::span<const V>;
using Faces = std::span<const TetFace>;
constexpr auto invalid = GeometryStatus::InvalidArgument;
constexpr unsigned maxGrid = 32;
bool Finite(V p)
{
    return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}
unsigned Cube(unsigned n)
{
    return n * n * n;
}
void Append(TetMesh& mesh, TetVertices t)
{
    auto& p = mesh.m_Points;
    if (ExactOrient3D(p[t[0]], p[t[1]], p[t[2]], p[t[3]]) < 0)
    {
        std::swap(t[0], t[1]);
    }
    mesh.m_Cells.push_back(t);
}
// 切断で使われなかった外部格子点を残すと、物理側に質量ゼロの節点が生じる。
GeometryResult<TetMesh> Compact(TetMesh& mesh)
{
    std::vector<Id> ids(mesh.m_Points.size(), UINT32_MAX);
    std::vector<V> points;
    for (auto& t : mesh.m_Cells)
    {
        for (auto& i : t)
        {
            if (ids[i] == UINT32_MAX)
            {
                ids[i] = static_cast<Id>(points.size());
                points.push_back(mesh.m_Points[i]);
            }
            i = ids[i];
        }
    }
    return BuildTetMesh(points, mesh.m_Cells);
}
}
GeometryResult<double> PrimitiveDistance(const PrimitiveDomain& domain, const V& point)
{
    const auto h = domain.m_HalfExtent;
    if (Finite(h) == false || Finite(point) == false || std::min({h[0], h[1], h[2]}) <= 0)
    {
        return MakeGeometryError(invalid);
    }
    V d{std::abs(point[0]) - h[0], std::abs(point[1]) - h[1], std::abs(point[2]) - h[2]};
    if (domain.m_Shape == SolidPrimitive::Sphere && h[0] == h[1] && h[1] == h[2])
    {
        return std::hypot(point[0], point[1], point[2]) - h[0];
    }
    if (domain.m_Shape == SolidPrimitive::Cylinder && h[0] == h[1])
    {
        d[0] = std::hypot(point[0], point[1]) - h[0];
        d[1] = std::min(d[0], 0.0);
    }
    else if (domain.m_Shape != SolidPrimitive::Box)
    {
        return MakeGeometryError(invalid);
    }
    return std::hypot(std::max(d[0], 0.0), std::max(d[1], 0.0), std::max(d[2], 0.0)) + std::min(0.0, std::max({d[0], d[1], d[2]}));
}
GeometryResult<double> SurfaceDistance(Points p, Faces faces, const V& q)
{
    auto location = ClassifyClosedSurface(p, faces, q);
    if (location.HasValue() == false)
    {
        return MakeGeometryError(location.GetError());
    }
    if (*location == SolidLocation::Boundary)
    {
        return 0.0;
    }
    double distance = std::numeric_limits<double>::infinity();
    for (auto f : faces)
    {
        distance = std::min(distance, (math::geometry::ClosestPointOnTriangle(q, p[f[0]], p[f[1]], p[f[2]]).m_Point - q).Length());
    }
    if (std::isfinite(distance) == false)
    {
        return MakeGeometryError(invalid);
    }
    return *location == SolidLocation::Inside ? -distance : distance;
}
GeometryResult<TetMesh> MeshPrimitive(const PrimitiveDomain& domain, unsigned n)
{
    if (n == 0 || n > maxGrid || PrimitiveDistance(domain, V{}).HasValue() == false)
    {
        return MakeGeometryError(invalid);
    }
    TetMesh mesh;
    for (unsigned z = 0; z <= n; ++z)
    {
        for (unsigned y = 0; y <= n; ++y)
        {
            for (unsigned x = 0; x <= n; ++x)
            {
                V v{2.0 * x / n - 1, 2.0 * y / n - 1, 2.0 * z / n - 1};
                // 同じ格子点を共有したまま立方体の各殻を同心球または同軸円柱へ写す。
                if (domain.m_Shape != SolidPrimitive::Box)
                {
                    V radial = v;
                    if (domain.m_Shape == SolidPrimitive::Cylinder)
                    {
                        radial[2] = 0;
                    }
                    if (radial.Length() > 0)
                    {
                        double factor = std::max({std::abs(radial[0]), std::abs(radial[1]), std::abs(radial[2])}) / radial.Length();
                        v = v + radial * (factor - 1);
                    }
                }
                for (int j = 0; j < 3; ++j)
                {
                    v[j] *= domain.m_HalfExtent[j];
                }
                mesh.m_Points.push_back(v);
                if (x * y * z != 0)
                {
                    const Id last = static_cast<Id>(mesh.m_Points.size() - 1);
                    std::array<Id, 3> stride{1, n + 1, (n + 1) * (n + 1)};
                    const Id first = last - stride[0] - stride[1] - stride[2];
                    do
                    {
                        Append(mesh, {first, first + stride[0], last - stride[2], last});
                    } while (std::next_permutation(stride.begin(), stride.end()));
                }
            }
        }
    }
    return BuildTetMesh(mesh.m_Points, mesh.m_Cells);
}
namespace
{
V Position(const FieldGrid& g, Id i)
{
    unsigned n = g.m_Divisions + 1;
    double offset = 0;
    if (i >= Cube(n))
    {
        i -= Cube(n);
        --n;
        offset = 0.5;
    }
    return g.m_Origin + V{i % n + offset, i / n % n + offset, i / n / n + offset} * g.m_Step;
}
}
GeometryResult<FieldGrid> SampleField(const ScalarField& field, V origin, double step, unsigned n)
{
    if (field == nullptr || Finite(origin) == false || std::isfinite(step) == false || step <= 0 || n == 0 || n > maxGrid)
    {
        return MakeGeometryError(invalid);
    }
    FieldGrid g{origin, step, n, {}};
    for (Id i = 0; i < Cube(n + 1) + Cube(n); ++i)
    {
        auto v = Position(g, i);
        if (Finite(v) == false)
        {
            return MakeGeometryError(invalid, i);
        }
        double d = field(v);
        if (std::isfinite(d) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, i);
        }
        g.m_Samples.push_back(d);
    }
    return g;
}
GeometryResult<TetMesh> StuffSurface(const FieldGrid& g, double snap)
{
    unsigned n = g.m_Divisions;
    if (n < 2 || n > maxGrid || g.m_Samples.size() != Cube(n + 1) + Cube(n) || Finite(g.m_Origin) == false ||
        std::isfinite(g.m_Step) == false || g.m_Step <= 0 || std::isfinite(snap) == false || snap < 0 || snap >= 0.5)
    {
        return MakeGeometryError(invalid);
    }
    TetMesh mesh;
    auto d = g.m_Samples;
    for (Id i = 0; i < d.size(); ++i)
    {
        V v = Position(g, i);
        if (Finite(v) == false || std::isfinite(d[i]) == false)
        {
            return MakeGeometryError(invalid, i);
        }
        mesh.m_Points.push_back(v);
        // 距離場のゼロ面を格子頂点へ吸着し、隣接セルでも同じ符号を使用する。
        if (std::abs(d[i]) <= snap * g.m_Step)
        {
            d[i] = 0;
        }
        for (Id stride = 1; stride <= (n + 1) * (n + 1); stride *= n + 1)
        {
            if (i < Cube(n + 1) && d[i] <= 0 && (i / stride % (n + 1) == 0 || i / stride % (n + 1) == n))
            {
                return MakeGeometryError(invalid, i);
            }
        }
    }
    std::map<std::pair<Id, Id>, Id> cuts;
    auto clip = [&](TetVertices t) {
        std::sort(t.begin(), t.end());
        if (std::none_of(t.begin(), t.end(), [&](Id i) { return d[i] < 0; }))
        {
            return;
        }
        // 符号が異なる辺を頂点番号順に二分する局所テンプレート。
        // 共有三角形上の切断順と交点 ID が一致するので四角形の対角線が食い違わない。
        std::vector<TetVertices> pieces{t};
        for (Id a : t)
        {
            for (Id b : t)
            {
                if (a >= b || ((d[a] < 0 && d[b] > 0) || (d[a] > 0 && d[b] < 0)) == false)
                {
                    continue;
                }
                auto [it, added] = cuts.try_emplace({a, b}, static_cast<Id>(d.size()));
                if (added)
                {
                    // 正負の極値の和がオーバーフローしないよう、比を取る前に正規化する。
                    double scale = std::max(std::abs(d[a]), std::abs(d[b]));
                    double u = (std::abs(d[a]) / scale) / (std::abs(d[a]) / scale + std::abs(d[b]) / scale);
                    mesh.m_Points.push_back(mesh.m_Points[a] * (1 - u) + mesh.m_Points[b] * u);
                    d.push_back(0);
                }
                const auto count = pieces.size();
                for (size_t j = 0; j < count; ++j)
                {
                    auto other = pieces[j];
                    auto x = std::find(pieces[j].begin(), pieces[j].end(), a);
                    auto y = std::find(other.begin(), other.end(), b);
                    if (x != pieces[j].end() && y != other.end())
                    {
                        *x = it->second;
                        *y = it->second;
                        pieces.push_back(other);
                    }
                }
            }
        }
        for (auto s : pieces)
        {
            if (std::none_of(s.begin(), s.end(), [&](Id i) { return d[i] > 0; }))
            {
                Append(mesh, s);
            }
        }
    };
    // 共有正方形の四辺と両側の体心で BCC 四面体を作る。外周の半ピラミッドは全頂点が外側のときだけ省略できる。
    const Id corner[] = {1, n + 1, (n + 1) * (n + 1)};
    const Id center[] = {1, n, n * n};
    for (Id i = 0; i < Cube(n); ++i)
    {
        const Id c = Cube(n + 1) + i;
        const Id base = i % n + i / n % n * (n + 1) + i / n / n * (n + 1) * (n + 1);
        for (int k = 0; k < 3; ++k)
        {
            auto index = i / center[k] % n;
            if ((index == 0 || index == n - 1) && d[c] <= 0)
            {
                return MakeGeometryError(invalid, c);
            }
            if (index == 0)
            {
                continue;
            }
            Id u = corner[(k + 1) % 3];
            Id v = corner[(k + 2) % 3];
            Id ring[] = {base, base + u, base + u + v, base + v, base};
            for (int j = 0; j < 4; ++j)
            {
                clip({c, c - center[k], ring[j], ring[j + 1]});
            }
        }
    }
    if (mesh.m_Cells.empty())
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    return Compact(mesh);
}
namespace
{
struct SizeNode
{
    double m_Size = 0;
    size_t m_FirstChild = 0;
};
struct SizeTree
{
    std::vector<SizeNode> m_Nodes;
    V m_Center{};
    double m_Width = 0;
    bool Build(size_t index, V center, double width, unsigned depth, const FrontOptions& options)
    {
        double size = options.m_Size(center, width);
        if (std::isfinite(size) == false || size <= 0)
        {
            return false;
        }
        m_Nodes[index].m_Size = size;
        if (depth == 0 || width <= size)
        {
            return true;
        }
        size_t first = m_Nodes.size();
        m_Nodes[index].m_FirstChild = first;
        m_Nodes.resize(first + 8);
        for (int j = 0; j < 8; ++j)
        {
            auto next = center;
            for (int k = 0; k < 3; ++k)
            {
                next[k] += ((j >> k) & 1 ? 0.25 : -0.25) * width;
            }
            if (Build(first + j, next, width / 2, depth - 1, options) == false)
            {
                return false;
            }
        }
        return true;
    }
    double Lookup(V p) const
    {
        size_t i = 0;
        auto center = m_Center;
        double width = m_Width;
        while (m_Nodes[i].m_FirstChild != 0)
        {
            i = m_Nodes[i].m_FirstChild;
            for (int k = 0; k < 3; ++k)
            {
                const bool high = p[k] >= center[k];
                if (high)
                {
                    i += size_t{1} << k;
                }
                center[k] += (high ? 0.25 : -0.25) * width;
            }
            width *= 0.5;
        }
        return m_Nodes[i].m_Size;
    }
};
}
GeometryResult<TetProgress> AdvanceFront(Points points, Faces faces, const FrontOptions& options)
{
    if (points.size() >= UINT32_MAX || options.m_MaxDepth > 6)
    {
        return MakeGeometryError(invalid);
    }
    auto location = ClassifyClosedSurface(points, faces, options.m_Seed);
    if (location.HasValue() == false)
    {
        return MakeGeometryError(location.GetError());
    }
    if (*location != SolidLocation::Inside)
    {
        return MakeGeometryError(invalid);
    }
    TetMesh mesh;
    mesh.m_Points.assign(points.begin(), points.end());
    const Id seed = static_cast<Id>(points.size());
    mesh.m_Points.push_back(options.m_Seed);
    // 比較用の単一頂点前進法。各外向き面から同じ核へ進み、側面の相殺は BuildTetMesh で検証する。
    // 放射方向に複数回覆う入力は立体角の総和でも排除する。
    double angle = 0;
    for (auto f : faces)
    {
        auto a = points[f[0]] - options.m_Seed;
        auto b = points[f[1]] - options.m_Seed;
        auto c = points[f[2]] - options.m_Seed;
        if (ExactOrient3D(options.m_Seed, points[f[0]], points[f[1]], points[f[2]]) <= 0)
        {
            return MakeGeometryError(GeometryStatus::InconsistentOrientation);
        }
        angle += 2 * std::atan2(V::Dot(a, V::Cross(b, c)), a.Length() * b.Length() * c.Length() + V::Dot(a, b) * c.Length() +
                                                               V::Dot(b, c) * a.Length() + V::Dot(c, a) * b.Length());
        mesh.m_Cells.push_back({seed, f[0], f[1], f[2]});
    }
    if (std::isfinite(angle) == false || std::abs(angle - 4 * std::acos(-1.0)) > 1e-7)
    {
        return MakeGeometryError(invalid);
    }
    auto built = Compact(mesh);
    if (built.HasValue() == false)
    {
        return MakeGeometryError(built.GetError());
    }
    if (built->m_Boundary.size() != faces.size())
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    if (options.m_Size == nullptr)
    {
        return TetProgress{std::move(*built), TetStop::TargetReached, 0};
    }
    SizeTree tree;
    tree.m_Center = options.m_Seed;
    for (auto v : built->m_Points)
    {
        for (int k = 0; k < 3; ++k)
        {
            tree.m_Width = std::max(tree.m_Width, 2 * std::abs(v[k] - tree.m_Center[k]));
        }
    }
    tree.m_Nodes.resize(1);
    if (tree.Build(0, tree.m_Center, tree.m_Width, options.m_MaxDepth, options) == false)
    {
        return MakeGeometryError(invalid);
    }
    // 八分木はサイズ照会だけに使い、粗密境界でも辺を共有する全セルを一緒に割る。
    TetRefinement refinement;
    refinement.m_MaxRadiusEdge = std::numeric_limits<double>::max();
    refinement.m_MaxSteiner = options.m_MaxSteiner;
    refinement.m_MaxEdgeLength = [&tree](const V& p) { return tree.Lookup(p); };
    return RefineTets(*built, refinement);
}
namespace
{
double Energy(const TetMesh& mesh)
{
    double energy = 0;
    const auto& p = mesh.m_Points;
    for (auto t : mesh.m_Cells)
    {
        auto q = math::geometry::EvaluateTetrahedronQuality(p[t[0]], p[t[1]], p[t[2]], p[t[3]]);
        if (q.has_value() == false || q->m_MinScaledJacobian <= 0)
        {
            return std::numeric_limits<double>::infinity();
        }
        energy += 1 / q->m_MinScaledJacobian;
    }
    return energy / mesh.m_Cells.size();
}
}
GeometryResult<EnvelopeResult> MeshEnvelope(Points points, Faces faces, V seed, double tolerance)
{
    if (std::isfinite(tolerance) == false || tolerance < 0 || points.size() >= UINT32_MAX)
    {
        return MakeGeometryError(invalid);
    }
    EnvelopeResult result;
    std::vector<V> p;
    std::vector<Id> ids;
    // 常に代表点へ直接寄せる。連鎖的な溶接で許容距離を超えないようにする。
    for (auto v : points)
    {
        if (Finite(v) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput);
        }
        auto it = std::find_if(p.begin(), p.end(), [&](V a) { return (a - v).Length() <= tolerance; });
        ids.push_back(static_cast<Id>(it - p.begin()));
        if (it == p.end())
        {
            p.push_back(v);
        }
        else
        {
            ++result.m_Welded;
            result.m_Displacement = std::max(result.m_Displacement, (*it - v).Length());
        }
    }
    std::set<TetFace> seen;
    std::vector<TetFace> shell;
    for (auto f : faces)
    {
        for (auto& i : f)
        {
            if (i >= ids.size())
            {
                return MakeGeometryError(GeometryStatus::IndexOutOfRange);
            }
            i = ids[i];
        }
        auto key = f;
        std::sort(key.begin(), key.end());
        if (key[0] == key[1] || key[1] == key[2] || seen.insert(key).second == false)
        {
            ++result.m_Removed;
            continue;
        }
        shell.push_back(f);
    }
    if (result.m_Removed + result.m_Welded > 0)
    {
        result.m_Completeness = Completeness::Partial;
    }
    FrontOptions options;
    options.m_Seed = seed;
    auto front = AdvanceFront(p, shell, options);
    if (front.HasValue() == false)
    {
        return MakeGeometryError(front.GetError());
    }
    result.m_Mesh = std::move(front->m_Mesh);
    result.m_InitialEnergy = Energy(result.m_Mesh);
    result.m_FinalEnergy = result.m_InitialEnergy;
    if (std::isfinite(result.m_FinalEnergy) == false)
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    // 外殻は固定。内部頂点だけを座標降下し、反転や悪化を伴う候補は採用しない。
    double step = std::cbrt(result.m_Mesh.m_Volume) * 0.125;
    for (int pass = 0; pass < 6; ++pass)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            for (double direction : {-1.0, 1.0})
            {
                auto trial = result.m_Mesh.m_Points;
                trial[result.m_Mesh.m_Cells.front()[0]][axis] += direction * step;
                auto candidate = BuildTetMesh(trial, result.m_Mesh.m_Cells);
                if (candidate.HasValue())
                {
                    double energy = Energy(*candidate);
                    if (energy < result.m_FinalEnergy)
                    {
                        result.m_FinalEnergy = energy;
                        result.m_Mesh = std::move(*candidate);
                    }
                }
            }
        }
        step *= 0.5;
    }
    return result;
}
}
