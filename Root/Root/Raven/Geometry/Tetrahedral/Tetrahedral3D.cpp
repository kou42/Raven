#include "Raven/Geometry/Tetrahedral/Tetrahedral3D.h"
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Core/InputNormalization.h"
#include "Raven/Geometry/Spatial/Spatial3D.h"
#include "Raven/Geometry/Topology/TopologyValidation.h"
#include "Raven/Math/Geometry/TetrahedronQuality.h"
#include "Raven/Math/Geometry/SimplexGeometry.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>
#include <optional>

namespace Raven::geometry
{
namespace
{
using V = math::DVec3;
using Id = std::uint32_t;
using Points = std::span<const V>;
using T = TetVertices;
using F = TetFace;
using Edge = std::array<Id, 2>;
using Cells = std::vector<T>;
using Faces = std::vector<F>;
using Indices = std::vector<Id>;
constexpr Id none = UINT32_MAX;

F Face(T t, int i)
{
    // 正の四面体ではこの順の法線が対頂点の反対側を向く。
    constexpr int order[4][3] = {{1, 2, 3}, {0, 3, 2}, {0, 1, 3}, {0, 2, 1}};
    return {t[order[i][0]], t[order[i][1]], t[order[i][2]]};
}

F Key(F f)
{
    std::sort(f.begin(), f.end());
    return f;
}

Edge PairKey(Id a, Id b)
{
    return {std::min(a, b), std::max(a, b)};
}

int Side(Points p, F f, const V& q)
{
    return ExactOrient3D(p[f[0]], p[f[1]], p[f[2]], q);
}

int Sign(Points p, T t)
{
    return ExactOrient3D(p[t[0]], p[t[1]], p[t[2]], p[t[3]]);
}

T Positive(Points p, T t)
{
    if (Sign(p, t) < 0)
    {
        std::swap(t[0], t[1]);
    }
    return t;
}

V Center(Points p, T t)
{
    return (p[t[0]] + p[t[1]] + p[t[2]] + p[t[3]]) * 0.25;
}

bool Finite(const V& p)
{
    return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}

bool Closed(Points p, std::span<const F> faces)
{
    if (faces.empty() || p.size() >= none)
    {
        return false;
    }
    for (auto f : faces)
    {
        if (*std::max_element(f.begin(), f.end()) >= p.size())
        {
            return false;
        }
    }
    auto report = AnalyzeTopology(static_cast<Id>(p.size()), PolygonList::FromTriangles(faces));
    return report.HasValue() && report->m_IsClosed && report->m_IsManifold && report->m_IsConsistentlyOriented;
}

struct Owner
{
    Id m_Cell;
    int m_Slot;
    bool m_Paired = false;
};
}

GeometryResult<TetMesh> BuildTetMesh(Points p, std::span<const T> cells)
{
    if (cells.empty())
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    if (p.size() >= none || cells.size() >= none / 4)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    for (Id i = 0; i < p.size(); ++i)
    {
        if (Finite(p[i]) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, i);
        }
    }
    TetMesh mesh;
    mesh.m_Neighbors.resize(cells.size(), T{none, none, none, none});
    std::map<F, Owner> owners;
    for (Id i = 0; i < cells.size(); ++i)
    {
        const T t = cells[i];
        if (*std::max_element(t.begin(), t.end()) >= p.size())
        {
            return MakeGeometryError(GeometryStatus::IndexOutOfRange, i);
        }
        if (Sign(p, t) <= 0)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, i);
        }
        const auto a = p[t[0]];
        const double volume = V::Dot(p[t[1]] - a, V::Cross(p[t[2]] - a, p[t[3]] - a)) / 6;
        mesh.m_Volume += volume;
        if (volume <= 0 || std::isfinite(mesh.m_Volume) == false)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, i);
        }
        for (int j = 0; j < 4; ++j)
        {
            const F f = Face(t, j);
            auto [it, added] = owners.try_emplace(Key(f), Owner{i, j});
            if (added)
            {
                continue;
            }
            auto& other = it->second;
            if (other.m_Paired || Side(p, f, p[cells[other.m_Cell][other.m_Slot]]) <= 0)
            {
                return MakeGeometryError(GeometryStatus::InconsistentOrientation, i);
            }
            other.m_Paired = true;
            mesh.m_Neighbors[i][j] = other.m_Cell;
            mesh.m_Neighbors[other.m_Cell][other.m_Slot] = i;
        }
    }
    for (const auto& [key, owner] : owners)
    {
        if (owner.m_Paired == false)
        {
            mesh.m_Boundary.push_back(Face(cells[owner.m_Cell], owner.m_Slot));
        }
    }
    if (Closed(p, mesh.m_Boundary) == false)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    mesh.m_Cells.assign(cells.begin(), cells.end());
    mesh.m_Points.assign(p.begin(), p.end());
    return mesh;
}

GeometryResult<Id> LocateTet(const TetMesh& mesh, const V& point)
{
    if (Finite(point) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    for (Id i = 0; i < mesh.m_Cells.size(); ++i)
    {
        const auto& t = mesh.m_Cells[i];
        if (*std::max_element(t.begin(), t.end()) >= mesh.m_Points.size())
        {
            return MakeGeometryError(GeometryStatus::IndexOutOfRange, i);
        }
        int j = 0;
        while (j < 4 && Side(mesh.m_Points, Face(mesh.m_Cells[i], j), point) <= 0)
        {
            ++j;
        }
        if (j == 4)
        {
            return i;
        }
    }
    return none;
}

namespace
{
using Shell = std::map<F, F>;
void Toggle(Shell& shell, F f)
{
    const auto key = Key(f);
    if (shell.erase(key) == 0)
    {
        shell.emplace(key, f);
    }
}

int Sphere(Points p, T t, const V& q)
{
    auto dense = [](const V& x) { return math::DenseVector<double, 3>{x[0], x[1], x[2]}; };
    return math::InSphereSign(dense(p[t[0]]), dense(p[t[1]]), dense(p[t[2]]), dense(p[t[3]]), dense(q));
}
}

namespace detail
{
GeometryResult<TetMesh> TriangulateUniqueSites3D(Points p, std::span<const double> weights)
{
    if (weights.empty() == false && weights.size() != p.size())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    T seed{0, 1, 2, 3};
    while (seed[2] < p.size() && AreCollinear3D(p[0], p[1], p[seed[2]]))
    {
        ++seed[2];
    }
    if (seed[2] >= p.size())
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    seed[3] = seed[2] + 1;
    while (seed[3] < p.size() && Sign(p, seed) == 0)
    {
        ++seed[3];
    }
    if (seed[3] >= p.size())
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    Cells cells{Positive(p, seed)};
    Shell hull;
    for (int j = 0; j < 4; ++j)
    {
        Toggle(hull, Face(cells.front(), j));
    }
    for (Id i = 2; i < p.size(); ++i)
    {
        if (i == seed[2] || i == seed[3])
        {
            continue;
        }
        Shell cavity;
        // 無限遠セルのうち可視面だけが競合する。有限の巨大四面体による凸包の欠損を避ける。
        for (const auto& [key, f] : hull)
        {
            if (Side(p, f, p[i]) > 0)
            {
                Toggle(cavity, f);
            }
        }
        Cells next;
        for (const auto& t : cells)
        {
            // 共球は先に挿入されたセルを優先する。外接球の中心座標は判定に使わない。
            const auto [a, b, c, d] = t;
            const int conflict = weights.empty() ? Sphere(p, t, p[i]) :
                ExactPowerTest3D(p[a], weights[a], p[b], weights[b], p[c], weights[c], p[d], weights[d], p[i], weights[i]);
            if (conflict <= 0)
            {
                next.push_back(t);
                continue;
            }
            for (int j = 0; j < 4; ++j)
            {
                const F f = Face(t, j);
                Toggle(cavity, f);
                Toggle(hull, f);
            }
        }
        // 持ち上げた点が下側凸包より上なら空の競合領域になる。既存セルはそのまま残す。
        if (weights.empty() == false && cavity.empty() && next.size() == cells.size())
        {
            continue;
        }
        const auto before = next.size();
        for (const auto& [key, f] : cavity)
        {
            if (Side(p, f, p[i]) == 0)
            {
                continue;
            }
            const T t = Positive(p, {f[0], f[1], f[2], i});
            next.push_back(t);
            for (int j = 0; j < 4; ++j)
            {
                Toggle(hull, Face(t, j));
            }
        }
        if (next.size() == before)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, i);
        }
        cells.swap(next);
    }
    return BuildTetMesh(p, cells);
}
}

GeometryResult<DelaunayVolume> BuildDelaunay3D(Points input)
{
    auto normalized = NormalizePoints<double, 3>(input);
    if (normalized.HasValue() == false)
    {
        return MakeGeometryError(normalized.GetError());
    }
    auto mesh = detail::TriangulateUniqueSites3D(normalized->m_Points, {});
    if (mesh.HasValue() == false)
    {
        return MakeGeometryError(mesh.GetError());
    }
    return DelaunayVolume{std::move(*mesh), std::move(normalized->m_InputToUnique), normalized->m_Completeness,
                          normalized->m_DuplicateCount};
}

namespace
{
std::set<F> Boundary(std::span<const F> faces)
{
    std::set<F> keys;
    for (auto f : faces)
    {
        keys.insert(Key(f));
    }
    return keys;
}

bool SameVolume(double a, double b)
{
    return std::abs(a - b) <= 1e-10 * std::max(a, b);
}

struct Quality
{
    double m_Angle = 4;
    double m_Jacobian = 2;
};

Quality Worst(Points p, std::span<const T> cells)
{
    Quality q;
    for (auto t : cells)
    {
        const auto metric = math::geometry::EvaluateTetrahedronQuality(p[t[0]], p[t[1]], p[t[2]], p[t[3]]);
        if (metric.has_value() == false)
        {
            return {0, 0};
        }
        q.m_Angle = std::min(q.m_Angle, metric->m_MinDihedralAngle);
        q.m_Jacobian = std::min(q.m_Jacobian, metric->m_MinScaledJacobian);
    }
    return q;
}

bool Has(T t, Id v)
{
    return std::find(t.begin(), t.end(), v) != t.end();
}
}

GeometryResult<TetMesh> FlipTets(const TetMesh& mesh, std::span<const Id> cavity)
{
    const auto& p = mesh.m_Points;
    if (cavity.size() < 2 || cavity.size() > 4)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    Cells old;
    std::set<Id> indices;
    std::map<Id, std::size_t> frequency;
    for (Id i : cavity)
    {
        if (i >= mesh.m_Cells.size() || indices.insert(i).second == false)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, i);
        }
        const auto& cell = mesh.m_Cells[i];
        if (*std::max_element(cell.begin(), cell.end()) >= p.size())
        {
            return MakeGeometryError(GeometryStatus::IndexOutOfRange, i);
        }
        old.push_back(cell);
        for (Id v : old.back())
        {
            ++frequency[v];
        }
    }
    auto local = BuildTetMesh(p, old);
    if (local.HasValue() == false)
    {
        return MakeGeometryError(local.GetError());
    }
    Indices common;
    Indices ring;
    for (auto [v, count] : frequency)
    {
        (count == old.size() ? common : ring).push_back(v);
    }
    std::vector<Cells> choices;
    if (old.size() < 4 && frequency.size() == 5 && ring.size() == old.size())
    {
        Cells replacement;
        for (Id excluded : common)
        {
            T t{};
            int j = 0;
            for (auto [v, count] : frequency)
            {
                if (v != excluded)
                {
                    t[j++] = v;
                }
            }
            replacement.push_back(Positive(p, t));
        }
        choices.push_back(replacement);
    }
    if (old.size() == 4 && common.size() == 2 && ring.size() == 4)
    {
        // 八面体の環で隣接していない頂点対が新しい対角線になる。
        for (Id a : ring)
        {
            for (Id b : ring)
            {
                if (a >= b || std::any_of(old.begin(), old.end(), [&](T t) { return Has(t, a) && Has(t, b); }))
                {
                    continue;
                }
                Cells replacement;
                for (Id c : common)
                {
                    for (Id d : ring)
                    {
                        if (d != a && d != b)
                        {
                            replacement.push_back(Positive(p, {a, b, c, d}));
                        }
                    }
                }
                choices.push_back(replacement);
            }
        }
    }
    std::optional<TetMesh> best;
    double bestAngle = -1;
    for (const auto& replacement : choices)
    {
        auto patch = BuildTetMesh(p, replacement);
        if (patch.HasValue() == false || Boundary(local->m_Boundary) != Boundary(patch->m_Boundary) ||
            SameVolume(local->m_Volume, patch->m_Volume) == false)
        {
            continue;
        }
        Cells cells = replacement;
        for (Id i = 0; i < mesh.m_Cells.size(); ++i)
        {
            if (indices.contains(i) == false)
            {
                cells.push_back(mesh.m_Cells[i]);
            }
        }
        auto result = BuildTetMesh(p, cells);
        const auto quality = Worst(p, replacement);
        if (result.HasValue() && quality.m_Angle > bestAngle && Boundary(result->m_Boundary) == Boundary(mesh.m_Boundary))
        {
            bestAngle = quality.m_Angle;
            best = std::move(*result);
        }
    }
    if (best.has_value() == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    return std::move(*best);
}

namespace
{
GeometryResult<BoxBvh3D> SurfaceTree(Points p, std::span<const F> faces)
{
    if (Closed(p, faces) == false)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    std::vector<SpatialBox3D> boxes;
    for (auto f : faces)
    {
        if (AreCollinear3D(p[f[0]], p[f[1]], p[f[2]]))
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement);
        }
        SpatialBox3D box{p[f[0]], p[f[0]]};
        for (Id i : f)
        {
            if (Finite(p[i]) == false)
            {
                return MakeGeometryError(GeometryStatus::NonFiniteInput, i);
            }
            for (int j = 0; j < 3; ++j)
            {
                box.m_Min[j] = std::min(box.m_Min[j], p[i][j]);
                box.m_Max[j] = std::max(box.m_Max[j], p[i][j]);
            }
        }
        boxes.push_back(box);
    }
    return BoxBvh3D::Build(boxes);
}

bool OnTriangle(Points p, F f, const V& x)
{
    if (Side(p, f, x) != 0)
    {
        return false;
    }
    for (int axis = 0; axis < 3; ++axis)
    {
        auto project = [&](const V& v) { return math::DVec2{v[axis], v[(axis + 1) % 3]}; };
        const auto a = project(p[f[0]]);
        const auto b = project(p[f[1]]);
        const auto c = project(p[f[2]]);
        const int sign = ExactOrient2D(a, b, c);
        if (sign != 0)
        {
            const auto q = project(x);
            return sign * ExactOrient2D(a, b, q) >= 0 && sign * ExactOrient2D(b, c, q) >= 0 && sign * ExactOrient2D(c, a, q) >= 0;
        }
    }
    return false;
}

GeometryResult<SolidLocation> Classify(Points p, std::span<const F> faces, const BoxBvh3D& tree, const V& x)
{
    auto touching = tree.Query({x, x});
    if (touching.HasValue() == false)
    {
        return MakeGeometryError(touching.GetError());
    }
    for (Id i : *touching)
    {
        if (OnTriangle(p, faces[i], x))
        {
            return SolidLocation::Boundary;
        }
    }
    // 共有辺・頂点を通る光線では二重計数を避けるため方向を変える。判定不能時は推測しない。
    double reach = 1;
    for (const auto& v : p)
    {
        reach = std::max(reach, 2 * std::abs(v[0] - x[0]));
    }
    for (int k = 1; k <= 32; ++k)
    {
        const double s = k;
        const V y = x + V{reach, reach * s, reach * s * s};
        const V d = y - x;
        auto candidates = tree.Ray(x, d, std::numeric_limits<double>::max());
        if (candidates.HasValue() == false)
        {
            return MakeGeometryError(candidates.GetError());
        }
        bool retry = false;
        bool inside = false;
        for (Id i : *candidates)
        {
            const auto f = faces[i];
            const int start = Side(p, f, x);
            if (start == 0)
            {
                if (Side(p, f, y) == 0)
                {
                    retry = true;
                    break;
                }
                continue;
            }
            const auto& a = p[f[0]];
            const auto& b = p[f[1]];
            const auto& c = p[f[2]];
            const int direction = Side(p, f, y);
            if (direction * start >= 0)
            {
                continue;
            }

            const int u = ExactOrient3D(x, y, a, b);
            const int v = ExactOrient3D(x, y, b, c);
            const int w = ExactOrient3D(x, y, c, a);
            if (std::min({u, v, w}) < 0 && std::max({u, v, w}) > 0)
            {
                continue;
            }
            if (u * v * w == 0)
            {
                retry = true;
                break;
            }
            inside = inside == false;
        }
        if (retry == false)
        {
            return inside ? SolidLocation::Inside : SolidLocation::Outside;
        }
    }
    return MakeGeometryError(GeometryStatus::DegenerateElement);
}
}

GeometryResult<SolidLocation> ClassifyClosedSurface(Points p, std::span<const F> faces, const V& query)
{
    auto tree = SurfaceTree(p, faces);
    if (tree.HasValue() == false)
    {
        return MakeGeometryError(tree.GetError());
    }
    return Classify(p, faces, *tree, query);
}

GeometryResult<TetMesh> RecoverPlc(Points points, std::span<const F> faces, std::size_t maxSteiner)
{
    // PLC の入力添字をそのまま拘束に使うため、重複点は暗黙に統合しない。
    auto unique = NormalizePoints<double, 3>(points);
    if (unique.HasValue() == false)
    {
        return MakeGeometryError(unique.GetError());
    }
    if (unique->m_DuplicateCount != 0)
    {
        return MakeGeometryError(GeometryStatus::DuplicateElement);
    }
    auto tree = SurfaceTree(points, faces);
    if (tree.HasValue() == false)
    {
        return MakeGeometryError(tree.GetError());
    }
    std::vector<V> p(points.begin(), points.end());
    Faces constraints(faces.begin(), faces.end());
    for (std::size_t used = 0;; ++used)
    {
        auto volume = BuildDelaunay3D(p);
        if (volume.HasValue() == false)
        {
            return MakeGeometryError(volume.GetError());
        }
        if (volume->m_DuplicateCount != 0)
        {
            return MakeGeometryError(GeometryStatus::DuplicateElement);
        }
        std::set<Edge> edges;
        std::set<F> triangles;
        for (auto t : volume->m_Mesh.m_Cells)
        {
            for (int j = 0; j < 4; ++j)
            {
                triangles.insert(Key(Face(t, j)));
                for (int k = j + 1; k < 4; ++k)
                {
                    edges.insert(PairKey(t[j], t[k]));
                }
            }
        }
        Edge missing{none, none};
        Id face = none;
        for (Id i = 0; i < constraints.size(); ++i)
        {
            auto f = constraints[i];
            if (triangles.contains(Key(f)))
            {
                continue;
            }
            face = i;
            for (int j = 0; j < 3; ++j)
            {
                const auto e = PairKey(f[j], f[(j + 1) % 3]);
                if (edges.contains(e) == false)
                {
                    missing = e;
                    break;
                }
            }
            if (missing[0] != none)
            {
                break;
            }
        }
        if (face == none)
        {
            // 制約が全て面になってから内外を判定する。重心だけで境界を横切るセルを採用しない。
            Cells inside;
            for (auto t : volume->m_Mesh.m_Cells)
            {
                auto location = Classify(points, faces, *tree, Center(p, t));
                if (location.HasValue() == false || *location == SolidLocation::Boundary)
                {
                    return MakeGeometryError(GeometryStatus::DegenerateElement);
                }
                if (*location == SolidLocation::Inside)
                {
                    inside.push_back(t);
                }
            }
            auto result = BuildTetMesh(p, inside);
            if (result.HasValue() == false || Boundary(result->m_Boundary) != Boundary(constraints))
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity);
            }
            return result;
        }
        if (used >= maxSteiner || p.size() >= none - 1)
        {
            return MakeGeometryError(GeometryStatus::CapacityExceeded, used);
        }
        const Id mid = static_cast<Id>(p.size());
        if (missing[0] != none)
        {
            const auto& a = p[missing[0]];
            const auto& b = p[missing[1]];
            const auto x = (a + b) * 0.5;
            if (AreCollinear3D(a, b, x) == false || x == a || x == b)
            {
                return MakeGeometryError(GeometryStatus::DegenerateElement);
            }
            p.push_back(x);
            // 同じ制約辺を共有する両面を一緒に分割して T 字を防ぐ。
            const auto count = constraints.size();
            for (Id i = 0; i < count; ++i)
            {
                const F f = constraints[i];
                for (int j = 0; j < 3; ++j)
                {
                    const Id u = f[j];
                    const Id v = f[(j + 1) % 3];
                    const Id w = f[(j + 2) % 3];
                    if (PairKey(u, v) == missing)
                    {
                        constraints[i] = {u, mid, w};
                        constraints.push_back({mid, v, w});
                        break;
                    }
                }
            }
        }
        else
        {
            const F f = constraints[face];
            const auto x = (p[f[0]] * 2.0 + p[f[1]] + p[f[2]]) * 0.25;
            if (OnTriangle(p, f, x) == false)
            {
                return MakeGeometryError(GeometryStatus::DegenerateElement);
            }
            p.push_back(x);
            constraints[face] = {f[0], f[1], mid};
            constraints.push_back({f[1], f[2], mid});
            constraints.push_back({f[2], f[0], mid});
        }
    }
}

GeometryResult<TetProgress> RefineTets(const TetMesh& mesh, const TetRefinement& options)
{
    if (options.m_MaxRadiusEdge <= 0 || std::isfinite(options.m_MaxRadiusEdge) == false || options.m_MinAngleRadians < 0 ||
        std::isfinite(options.m_MinAngleRadians) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    // 公開配列の添字・接続を再検査し、壊れた入力を品質達成と誤認しない。
    auto checked = BuildTetMesh(mesh.m_Points, mesh.m_Cells);
    if (checked.HasValue() == false)
    {
        return MakeGeometryError(checked.GetError());
    }
    TetProgress result{std::move(*checked)};
    const double initialVolume = result.m_Mesh.m_Volume;
    auto& current = result.m_Mesh;
    for (;;)
    {
        Edge split{none, none};
        double worst = 1;
        const auto& p = current.m_Points;
        for (auto t : current.m_Cells)
        {
            const auto q = Worst(p, std::span<const T>(&t, 1));
            const auto sphere = math::geometry::TetrahedronCircumsphere(p[t[0]], p[t[1]], p[t[2]], p[t[3]]);
            if (sphere.has_value() == false || std::isfinite(sphere->m_Radius) == false || q.m_Angle <= 0)
            {
                return result;
            }
            double shortest = std::numeric_limits<double>::max();
            double longest = 0;
            Edge edge{};
            for (Id a : t)
            {
                for (Id b : t)
                {
                    if (a >= b)
                    {
                        continue;
                    }
                    const double length = (p[a] - p[b]).Length();
                    shortest = std::min(shortest, length);
                    if (length > longest)
                    {
                        longest = length;
                        edge = {a, b};
                    }
                }
            }
            double score = std::max(sphere->m_Radius / shortest / options.m_MaxRadiusEdge, options.m_MinAngleRadians / q.m_Angle);
            if (options.m_MaxEdgeLength != nullptr)
            {
                const double limit = options.m_MaxEdgeLength(Center(p, t));
                if (limit <= 0 || std::isfinite(limit) == false)
                {
                    return MakeGeometryError(GeometryStatus::InvalidArgument);
                }
                score = std::max(score, longest / limit);
            }
            if (score > worst)
            {
                worst = score;
                split = edge;
            }
        }
        if (split[0] == none)
        {
            result.m_Stop = TetStop::TargetReached;
            return result;
        }
        if (result.m_Updates >= options.m_MaxSteiner || p.size() >= none - 1)
        {
            result.m_Stop = TetStop::PointLimit;
            return result;
        }
        // 境界上でも元の辺を離れないことを厳密に確認し、辺の全 incident cell を一括置換する。
        const auto a = split[0];
        const auto b = split[1];
        const auto x = (p[a] + p[b]) * 0.5;
        const bool boundary = std::any_of(current.m_Boundary.begin(), current.m_Boundary.end(), [&](F f) {
            return std::find(f.begin(), f.end(), a) != f.end() && std::find(f.begin(), f.end(), b) != f.end();
        });
        if ((boundary && AreCollinear3D(p[a], p[b], x) == false) || x == p[a] || x == p[b])
        {
            return result;
        }
        auto points = p;
        const Id mid = static_cast<Id>(points.size());
        points.push_back(x);
        Cells cells;
        for (auto t : current.m_Cells)
        {
            if (Has(t, a) && Has(t, b))
            {
                auto other = t;
                std::replace(other.begin(), other.end(), a, mid);
                std::replace(t.begin(), t.end(), b, mid);
                cells.push_back(other);
            }
            cells.push_back(t);
        }
        auto next = BuildTetMesh(points, cells);
        if (next.HasValue() == false || SameVolume(initialVolume, next->m_Volume) == false)
        {
            return result;
        }
        current = std::move(*next);
        ++result.m_Updates;
    }
}

GeometryResult<TetProgress> ImproveSlivers(const TetMesh& mesh, double minAngleRadians, double minScaledJacobian,
                                           std::size_t maxUpdates)
{
    if (std::isfinite(minAngleRadians) == false || minAngleRadians < 0 || std::isfinite(minScaledJacobian) == false ||
        minScaledJacobian < 0 || minScaledJacobian > 1)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    auto checked = BuildTetMesh(mesh.m_Points, mesh.m_Cells);
    if (checked.HasValue() == false)
    {
        return MakeGeometryError(checked.GetError());
    }
    TetProgress result{std::move(*checked)};
    auto& current = result.m_Mesh;
    const double initialVolume = current.m_Volume;
    std::set<Id> fixed;
    for (auto f : current.m_Boundary)
    {
        fixed.insert(f.begin(), f.end());
    }
    for (;;)
    {
        const auto before = Worst(current.m_Points, current.m_Cells);
        if (before.m_Angle >= minAngleRadians && before.m_Jacobian >= minScaledJacobian)
        {
            result.m_Stop = TetStop::TargetReached;
            return result;
        }
        if (result.m_Updates >= maxUpdates)
        {
            result.m_Stop = TetStop::IterationLimit;
            return result;
        }
        std::optional<TetMesh> best;
        Quality score = before;
        auto consider = [&](GeometryResult<TetMesh> candidate) {
            if (candidate.HasValue() == false || SameVolume(candidate->m_Volume, initialVolume) == false)
            {
                return;
            }
            const auto q = Worst(candidate->m_Points, candidate->m_Cells);
            if (q.m_Angle >= score.m_Angle && q.m_Jacobian >= score.m_Jacobian &&
                (q.m_Angle > score.m_Angle || q.m_Jacobian > score.m_Jacobian))
            {
                score = q;
                best = std::move(*candidate);
            }
        };
        // 外周の頂点は固定。内点は一環近傍の平均へ移動し、反転や品質低下を伴う候補を棄却する。
        std::map<Edge, Indices> stars;
        std::map<Id, std::set<Id>> neighbors;
        for (Id i = 0; i < current.m_Cells.size(); ++i)
        {
            for (Id j : current.m_Neighbors[i])
            {
                if (j != none && j > i)
                {
                    consider(FlipTets(current, std::array{i, j}));
                }
            }
            for (Id a : current.m_Cells[i])
            {
                for (Id b : current.m_Cells[i])
                {
                    if (a < b)
                    {
                        stars[{a, b}].push_back(i);
                        neighbors[a].insert(b);
                        neighbors[b].insert(a);
                    }
                }
            }
        }
        for (const auto& [edge, star] : stars)
        {
            if (star.size() == 3 || star.size() == 4)
            {
                consider(FlipTets(current, star));
            }
        }
        for (const auto& [i, ring] : neighbors)
        {
            if (fixed.contains(i))
            {
                continue;
            }
            V mean{};
            for (Id j : ring)
            {
                mean = mean + current.m_Points[j];
            }
            auto p = current.m_Points;
            p[i] = mean * (1.0 / static_cast<double>(ring.size()));
            consider(BuildTetMesh(p, current.m_Cells));
        }
        if (best.has_value() == false)
        {
            return result;
        }
        current = std::move(*best);
        ++result.m_Updates;
    }
}
}
