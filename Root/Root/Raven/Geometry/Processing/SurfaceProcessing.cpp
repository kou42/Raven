#include "Raven/Geometry/Processing/SurfaceProcessing.h"
#include "Raven/Geometry/Topology/TopologyValidation.h"
#include "Raven/Math/Geometry/ClosestPoint.h"
#include "Raven/Math/Geometry/BarycentricCoordinates.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include "Raven/Math/Numerical/LinearAlgebra/PolarDecomposition.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <queue>
#include <numeric>
#include <tuple>

namespace Raven::geometry
{
namespace
{
using V = math::DVec3;
using Id = std::uint32_t;
using Mesh = ProcessingMesh;
using Edge = SurfaceEdge;
using Face = TetFace;
constexpr auto invalid = GeometryStatus::InvalidArgument;
bool Finite(V v)
{
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}
Edge Key(Id a, Id b)
{
    return {std::min(a, b), std::max(a, b)};
}
V Normal(const Mesh& m, Face f)
{
    auto& p = m.m_Points;
    return V::Cross(p[f[1]] - p[f[0]], p[f[2]] - p[f[0]]);
}
struct Graph
{
    std::map<Edge, std::vector<Id>> m_Opposite;
    std::vector<std::set<Id>> m_Neighbors;
    std::set<Id> m_Fixed;
    TopologyReport m_Report;
};
GeometryResult<Graph> Inspect(const Mesh& m)
{
    auto n = m.m_Points.size();
    if (n >= UINT32_MAX || m.m_Faces.empty() || (m.m_Values.empty() == false && m.m_Values.size() != n) ||
        (m.m_Labels.empty() == false && m.m_Labels.size() != n))
    {
        return MakeGeometryError(invalid);
    }
    for (auto p : m.m_Points)
    {
        if (Finite(p) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput);
        }
    }
    for (double x : m.m_Values)
    {
        if (std::isfinite(x) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput);
        }
    }
    auto r = AnalyzeTopology(static_cast<Id>(n), PolygonList::FromTriangles(m.m_Faces));
    if (r.HasValue() == false)
    {
        return MakeGeometryError(r.GetError());
    }
    if (r->m_IsManifold == false || r->m_IsConsistentlyOriented == false || r->m_IsolatedVertexCount != 0)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    Graph g;
    g.m_Report = std::move(*r);
    g.m_Neighbors.resize(n);
    std::set<Face> seen;
    for (auto f : m.m_Faces)
    {
        auto normal = Normal(m, f);
        if (Finite(normal) == false || normal.Length() <= 0)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement);
        }
        for (int k = 0; k < 3; ++k)
        {
            auto a = f[k];
            auto b = f[(k + 1) % 3];
            g.m_Neighbors[a].insert(b);
            g.m_Neighbors[b].insert(a);
            g.m_Opposite[Key(a, b)].push_back(f[(k + 2) % 3]);
        }
        std::sort(f.begin(), f.end());
        if (seen.insert(f).second == false)
        {
            return MakeGeometryError(GeometryStatus::DuplicateElement);
        }
    }
    for (auto& [e, o] : g.m_Opposite)
    {
        if (o.size() == 1)
        {
            g.m_Fixed.insert(e.begin(), e.end());
        }
    }
    for (auto e : m.m_Features)
    {
        if (g.m_Opposite.contains(Key(e[0], e[1])) == false)
        {
            return MakeGeometryError(invalid);
        }
        g.m_Fixed.insert(e.begin(), e.end());
    }
    return g;
}
bool SameLabel(const Mesh& m, Id a, Id b)
{
    return m.m_Labels.empty() || m.m_Labels[a] == m.m_Labels[b];
}
bool Forward(const Mesh& before, const Mesh& after)
{
    for (size_t i = 0; i < before.m_Faces.size(); ++i)
    {
        if (!(V::Dot(Normal(before, before.m_Faces[i]), Normal(after, after.m_Faces[i])) > 0))
        {
            return false;
        }
    }
    return true;
}
GeometryResult<Mesh> Change(const Mesh& m, const Graph& g, Edge e, EdgeEdit edit, V point, double fraction)
{
    auto [a, b] = e;
    auto it = g.m_Opposite.find(Key(a, b));
    if (it == g.m_Opposite.end() || SameLabel(m, a, b) == false)
    {
        return MakeGeometryError(invalid);
    }
    const auto& opp = it->second;
    Mesh out = m;
    auto& p = out.m_Points;
    auto& values = out.m_Values;
    auto& labels = out.m_Labels;
    auto& faces = out.m_Faces;
    Id mid = static_cast<Id>(p.size());
    if (edit == EdgeEdit::Split)
    {
        p.push_back(point);
        if (values.empty() == false)
        {
            values.push_back(std::lerp(values[a], values[b], fraction));
        }
        if (labels.empty() == false)
        {
            labels.push_back(labels[a]);
        }
        for (size_t i = 0; i < m.m_Features.size(); ++i)
        {
            auto feature = m.m_Features[i];
            if (Key(feature[0], feature[1]) == Key(a, b))
            {
                out.m_Features[i] = {a, mid};
                out.m_Features.push_back({mid, b});
            }
        }
    }
    else if (edit == EdgeEdit::Collapse)
    {
        if (g.m_Fixed.contains(a) || g.m_Fixed.contains(b))
        {
            return MakeGeometryError(invalid);
        }
        // link の共通頂点は対頂点だけ。共通辺（四面体殻）は後段の重複面検査でも拒否する。
        for (Id j : g.m_Neighbors[a])
        {
            if (g.m_Neighbors[b].contains(j) && std::find(opp.begin(), opp.end(), j) == opp.end())
            {
                return MakeGeometryError(invalid);
            }
        }
        p[a] = point;
        if (values.empty() == false)
        {
            values[a] = std::lerp(values[a], values[b], fraction);
        }
    }
    else if (edit == EdgeEdit::Flip)
    {
        if (opp.size() != 2 || g.m_Opposite.contains(Key(opp[0], opp[1])) || SameLabel(m, opp[0], opp[1]) == false)
        {
            return MakeGeometryError(invalid);
        }
        for (auto f : m.m_Features)
        {
            if (Key(f[0], f[1]) == Key(a, b))
            {
                return MakeGeometryError(invalid);
            }
        }
    }
    else
    {
        return MakeGeometryError(invalid);
    }
    faces.clear();
    for (auto f : m.m_Faces)
    {
        int k = 0;
        while (k < 3 && Key(f[k], f[(k + 1) % 3]) != Key(a, b))
        {
            ++k;
        }
        auto add = [&](Face t) {
            if (!(V::Dot(Normal(m, f), Normal(out, t)) > 0))
            {
                return false;
            }
            faces.push_back(t);
            return true;
        };
        if (k == 3)
        {
            auto t = f;
            if (edit == EdgeEdit::Collapse)
            {
                std::replace(t.begin(), t.end(), b, a);
            }
            if (add(t) == false)
            {
                return MakeGeometryError(GeometryStatus::InconsistentOrientation);
            }
        }
        else
        {
            auto x = f[k];
            auto y = f[(k + 1) % 3];
            auto z = f[(k + 2) % 3];
            if (edit == EdgeEdit::Split)
            {
                if (add({x, mid, z}) == false || add({mid, y, z}) == false)
                {
                    return MakeGeometryError(invalid);
                }
            }
            else if (edit == EdgeEdit::Flip)
            {
                auto other = opp[0] == z ? opp[1] : opp[0];
                if (add({x, other, z}) == false)
                {
                    return MakeGeometryError(invalid);
                }
            }
        }
    }
    if (edit == EdgeEdit::Collapse)
    {
        p.erase(p.begin() + b);
        if (values.empty() == false)
        {
            values.erase(values.begin() + b);
        }
        if (labels.empty() == false)
        {
            labels.erase(labels.begin() + b);
        }
        for (auto& f : faces)
        {
            for (auto& i : f)
            {
                if (i > b)
                {
                    --i;
                }
            }
        }
        for (auto& f : out.m_Features)
        {
            for (auto& i : f)
            {
                if (i > b)
                {
                    --i;
                }
            }
        }
    }
    auto checked = Inspect(out);
    if (checked.HasValue() == false || checked->m_Report.m_EulerCharacteristic != g.m_Report.m_EulerCharacteristic ||
        checked->m_Report.m_Components.size() != g.m_Report.m_Components.size() ||
        checked->m_Report.m_BoundaryLoopCount != g.m_Report.m_BoundaryLoopCount)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    return out;
}
V Project(const Mesh& m, V q)
{
    V best = q;
    double distance = std::numeric_limits<double>::infinity();
    const auto& p = m.m_Points;
    for (auto f : m.m_Faces)
    {
        auto v = math::geometry::ClosestPointOnTriangle(q, p[f[0]], p[f[1]], p[f[2]]).m_Point;
        if ((v - q).Length() < distance)
        {
            best = v;
            distance = (v - q).Length();
        }
    }
    return best;
}
void Relax(Mesh& m, const Graph& g, double factor, bool cot, const Mesh* pReference)
{
    Mesh trial = m;
    auto& p = m.m_Points;
    for (Id i = 0; i < p.size(); ++i)
    {
        if (g.m_Fixed.contains(i))
        {
            continue;
        }
        V sum{};
        double total = 0;
        for (Id j : g.m_Neighbors[i])
        {
            if (SameLabel(m, i, j) == false)
            {
                continue;
            }
            double w = 1;
            if (cot)
            {
                w = 0;
                for (Id k : g.m_Opposite.at(Key(i, j)))
                {
                    V x = p[i] - p[k];
                    V y = p[j] - p[k];
                    w += V::Dot(x, y) / V::Cross(x, y).Length();
                }
            }
            sum = sum + (p[j] - p[i]) * w;
            total += w;
        }
        if (total > 0)
        {
            trial.m_Points[i] = p[i] + sum * (factor / total);
        }
    }
    // 全頂点を同時更新し、法線が反転する場合は変位を半減する。
    for (int step = 0; step < 12; ++step)
    {
        auto candidate = trial;
        if (pReference != nullptr)
        {
            for (Id i = 0; i < p.size(); ++i)
            {
                if (g.m_Fixed.contains(i) == false)
                {
                    candidate.m_Points[i] = Project(*pReference, trial.m_Points[i]);
                }
            }
        }
        if (Forward(m, candidate) && Inspect(candidate).HasValue())
        {
            m = std::move(candidate);
            return;
        }
        for (Id i = 0; i < p.size(); ++i)
        {
            trial.m_Points[i] = (trial.m_Points[i] + p[i]) * 0.5;
        }
    }
}
}
GeometryResult<Mesh> EditSurface(const Mesh& m, Edge e, EdgeEdit edit)
{
    auto g = Inspect(m);
    if (g.HasValue() == false)
    {
        return MakeGeometryError(g.GetError());
    }
    if (e[0] >= m.m_Points.size() || e[1] >= m.m_Points.size())
    {
        return MakeGeometryError(GeometryStatus::IndexOutOfRange);
    }
    return Change(m, *g, e, edit, (m.m_Points[e[0]] + m.m_Points[e[1]]) * 0.5, 0.5);
}
GeometryResult<Mesh> SmoothSurface(const Mesh& m, SmoothMode mode, unsigned passes)
{
    auto g = Inspect(m);
    if (g.HasValue() == false)
    {
        return MakeGeometryError(g.GetError());
    }
    if (mode != SmoothMode::Taubin && mode != SmoothMode::Laplacian && mode != SmoothMode::Cotangent)
    {
        return MakeGeometryError(invalid);
    }
    Mesh out = m;
    for (unsigned i = 0; i < passes; ++i)
    {
        Relax(out, *g, 0.5, mode == SmoothMode::Cotangent, nullptr);
        if (mode == SmoothMode::Taubin)
        {
            Relax(out, *g, -0.53, false, nullptr);
        }
    }
    return out;
}
namespace
{
using Quadric = std::array<double, 16>;
double Cost(const Quadric& q, V p)
{
    double x[] = {p[0], p[1], p[2], 1};
    double sum = 0;
    for (int i = 0; i < 4; ++i)
    {
        for (int j = 0; j < 4; ++j)
        {
            sum += x[i] * q[4 * i + j] * x[j];
        }
    }
    return sum;
}
}
GeometryResult<SurfaceProgress> SimplifySurface(const Mesh& input, size_t target)
{
    if (target == 0)
    {
        return MakeGeometryError(invalid);
    }
    auto graph = Inspect(input);
    if (graph.HasValue() == false)
    {
        return MakeGeometryError(graph.GetError());
    }
    SurfaceProgress result{input};
    auto& m = result.m_Mesh;
    std::vector<Quadric> quadrics(m.m_Points.size());
    for (auto f : m.m_Faces)
    {
        auto n = Normal(m, f);
        n = n * (1 / n.Length());
        double plane[] = {n[0], n[1], n[2], -V::Dot(n, m.m_Points[f[0]])};
        for (Id i : f)
        {
            for (int j = 0; j < 16; ++j)
            {
                quadrics[i][j] += plane[j / 4] * plane[j % 4];
            }
        }
    }
    while (m.m_Faces.size() > target)
    {
        // 縮約後は添字が詰まるため候補を再構築する。元の面の二次形式は加算して保持する。
        using Candidate = std::tuple<double, Edge, double>;
        std::priority_queue<Candidate, std::vector<Candidate>, std::greater<>> queue;
        for (auto& [e, opp] : graph->m_Opposite)
        {
            auto [a, b] = e;
            if (graph->m_Fixed.contains(a) || graph->m_Fixed.contains(b) || SameLabel(m, a, b) == false ||
                m.m_Faces.size() - target < opp.size())
            {
                continue;
            }
            auto q = quadrics[a];
            for (int j = 0; j < 16; ++j)
            {
                q[j] += quadrics[b][j];
            }
            auto x = m.m_Points[a];
            auto y = m.m_Points[b];
            double l = Cost(q, x);
            double r = Cost(q, y);
            double mid = Cost(q, (x + y) * 0.5);
            double curvature = 2 * (l + r - 2 * mid);
            double t = curvature > 0 ? std::clamp(0.5 + (l - r) / (2 * curvature), 0.0, 1.0) : 0.5;
            double cost = Cost(q, x + (y - x) * t);
            if (std::isfinite(cost))
            {
                queue.emplace(cost, e, t);
            }
        }
        bool changed = false;
        while (queue.empty() == false)
        {
            auto [cost, e, t] = queue.top();
            queue.pop();
            auto [a, b] = e;
            auto next = Change(m, *graph, e, EdgeEdit::Collapse, m.m_Points[a] + (m.m_Points[b] - m.m_Points[a]) * t, t);
            if (next.HasValue() == false)
            {
                continue;
            }
            for (int j = 0; j < 16; ++j)
            {
                quadrics[a][j] += quadrics[b][j];
            }
            quadrics.erase(quadrics.begin() + b);
            m = std::move(*next);
            graph = Inspect(m);
            ++result.m_Updates;
            changed = true;
            break;
        }
        if (changed == false)
        {
            break;
        }
    }
    result.m_Reached = m.m_Faces.size() <= target;
    return result;
}
GeometryResult<SurfaceProgress> RemeshSurface(const Mesh& input, double length, size_t budget)
{
    if (std::isfinite(length) == false || length <= 0)
    {
        return MakeGeometryError(invalid);
    }
    SurfaceProgress result{input};
    auto& m = result.m_Mesh;
    for (;;)
    {
        auto graph = Inspect(m);
        if (graph.HasValue() == false)
        {
            return MakeGeometryError(graph.GetError());
        }
        bool changed = false;

        for (auto edit : {EdgeEdit::Split, EdgeEdit::Collapse, EdgeEdit::Flip})
        {
            for (auto& [e, o] : graph->m_Opposite)
            {
                auto [a, b] = e;
                auto point = (m.m_Points[a] + m.m_Points[b]) * 0.5;
                double distance = (m.m_Points[a] - m.m_Points[b]).Length();
                if (edit == EdgeEdit::Split && distance <= length * 4 / 3)
                {
                    continue;
                }
                if (edit == EdgeEdit::Collapse && distance >= length * 0.8)
                {
                    continue;
                }
                if (edit == EdgeEdit::Flip)
                {
                    if (o.size() != 2)
                    {
                        continue;
                    }
                    auto penalty = [&](Id i, int change) {
                        return std::abs(static_cast<int>(graph->m_Neighbors[i].size()) + change -
                                        (graph->m_Fixed.contains(i) ? 4 : 6));
                    };
                    if (penalty(a, -1) + penalty(b, -1) + penalty(o[0], 1) + penalty(o[1], 1) >=
                        penalty(a, 0) + penalty(b, 0) + penalty(o[0], 0) + penalty(o[1], 0))
                    {
                        continue;
                    }
                }
                if (result.m_Updates >= budget)
                {
                    continue;
                }
                if (edit == EdgeEdit::Collapse)
                {
                    point = Project(input, point);
                    // 縮約直後に長辺が生まれると同じ箇所で分割と縮約を繰り返すため、両端の一輪近傍を先に調べる。
                    bool tooLong = false;
                    for (Id endpoint : e)
                    {
                        for (Id j : graph->m_Neighbors[endpoint])
                        {
                            if (j != a && j != b && (m.m_Points[j] - point).Length() > length * 4 / 3)
                            {
                                tooLong = true;
                            }
                        }
                    }
                    if (tooLong)
                    {
                        continue;
                    }
                }
                auto next = Change(m, *graph, e, edit, point, 0.5);
                if (next.HasValue())
                {
                    m = std::move(*next);
                    ++result.m_Updates;
                    changed = true;
                    break;
                }
            }
            if (changed)
            {
                break;
            }
        }
        if (changed == false)
        {
            Relax(m, *graph, 0.5, false, &input);
            result.m_Reached = true;
            for (auto& [edge, opposite] : graph->m_Opposite)
            {
                double d = (m.m_Points[edge[0]] - m.m_Points[edge[1]]).Length();
                if (d < 0.8 * length || d > length * 4 / 3)
                {
                    result.m_Reached = false;
                    break;
                }
            }
            return result;
        }
    }
}
namespace
{
using Sparse = math::SparseMatrix<double>;
using Matrix = math::Matrix<double, 3>;
bool Solve(const Sparse& matrix, const std::vector<double>& rhs, std::vector<double>& x)
{
    std::vector<double> diagonal(x.size());
    if (matrix.GetDiagonal(diagonal) == false)
    {
        return false;
    }
    auto preconditioner = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    if (preconditioner.has_value() == false)
    {
        return false;
    }
    math::IterativeSolveOptions<double> options;
    options.m_Tolerance = 1e-10;
    return math::SolveMatrixFreePCG<double>(matrix, rhs, x, *preconditioner, options).m_Status == math::MatrixFreeStatus::Converged;
}
}
GeometryResult<ArapResult> DeformArap(const Mesh& m, std::span<const SurfacePin> pins, unsigned iterations)
{
    auto g = Inspect(m);
    if (g.HasValue() == false)
    {
        return MakeGeometryError(g.GetError());
    }
    if (iterations == 0 || pins.empty())
    {
        return MakeGeometryError(invalid);
    }
    ArapResult result{m, {}, 0};
    auto& p = result.m_Mesh.m_Points;
    const auto& rest = m.m_Points;
    auto n = p.size();
    std::set<Id> fixed;
    for (auto pin : pins)
    {
        if (pin.m_Vertex >= n || Finite(pin.m_Target) == false || fixed.insert(pin.m_Vertex).second == false)
        {
            return MakeGeometryError(invalid);
        }
        p[pin.m_Vertex] = pin.m_Target;
    }
    // 各連結成分の並進自由度を除く。固定行と固定列を同時に消して PCG の対称性を守る。
    auto reached = fixed;
    std::vector<Id> stack(fixed.begin(), fixed.end());
    while (stack.empty() == false)
    {
        auto i = stack.back();
        stack.pop_back();
        for (auto j : g->m_Neighbors[i])
        {
            if (reached.insert(j).second)
            {
                stack.push_back(j);
            }
        }
    }
    if (reached.size() != n)
    {
        return MakeGeometryError(invalid);
    }
    std::vector<Sparse::Entry> entries;
    for (Id i = 0; i < n; ++i)
    {
        if (fixed.contains(i))
        {
            entries.push_back({i, i, 1});
            continue;
        }
        entries.push_back({i, i, static_cast<double>(g->m_Neighbors[i].size())});
        for (Id j : g->m_Neighbors[i])
        {
            if (fixed.contains(j) == false)
            {
                entries.push_back({i, j, -1});
            }
        }
    }
    auto matrix = Sparse::FromCOO(n, n, entries);
    if (matrix.has_value() == false)
    {
        return MakeGeometryError(invalid);
    }
    std::vector<Matrix> rotations(n);
    for (unsigned pass = 0; pass < iterations; ++pass)
    {
        for (Id i = 0; i < n; ++i)
        {
            Matrix covariance{};
            for (Id j : g->m_Neighbors[i])
            {
                auto x = p[i] - p[j];
                auto y = rest[i] - rest[j];
                for (int a = 0; a < 3; ++a)
                {
                    for (int b = 0; b < 3; ++b)
                    {
                        covariance[a][b] += x[a] * y[b];
                    }
                }
            }
            auto r = math::ClosestRotation(covariance);
            if (r.has_value() == false)
            {
                return MakeGeometryError(GeometryStatus::DegenerateElement, i);
            }
            rotations[i] = r->m_Rotation;
        }
        for (int k = 0; k < 3; ++k)
        {
            std::vector<double> rhs(n);
            std::vector<double> x(n);
            for (Id i = 0; i < n; ++i)
            {
                if (fixed.contains(i))
                {
                    rhs[i] = p[i][k];
                    continue;
                }
                for (Id j : g->m_Neighbors[i])
                {
                    auto d = rest[i] - rest[j];
                    rhs[i] += ((rotations[i] * d)[k] + (rotations[j] * d)[k]) * 0.5;
                    if (fixed.contains(j))
                    {
                        rhs[i] += p[j][k];
                    }
                }
            }
            if (Solve(*matrix, rhs, x) == false)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, pass);
            }
            for (Id i = 0; i < n; ++i)
            {
                if (fixed.contains(i) == false)
                {
                    p[i][k] = x[i];
                }
            }
        }
        double energy = 0;
        for (Id i = 0; i < n; ++i)
        {
            for (Id j : g->m_Neighbors[i])
            {
                V d = p[i] - p[j] - rotations[i] * (rest[i] - rest[j]);
                energy += V::Dot(d, d) * 0.5;
            }
        }
        if (std::isfinite(energy) == false)
        {
            return MakeGeometryError(invalid);
        }
        result.m_Energy.push_back(energy);
    }
    for (auto f : m.m_Faces)
    {
        if (V::Dot(Normal(m, f), Normal(result.m_Mesh, f)) <= 0)
        {
            ++result.m_NormalReversals;
        }
    }
    return result;
}
GeometryResult<V> ApplyBinding(const CageBinding& binding, std::span<const V> p)
{
    if (binding.m_Weights.size() != p.size())
    {
        return MakeGeometryError(invalid);
    }
    V value{};
    double sum = 0;
    for (size_t i = 0; i < p.size(); ++i)
    {
        sum += binding.m_Weights[i];
        value = value + p[i] * binding.m_Weights[i];
    }
    if (Finite(value) == false || std::isfinite(sum) == false || std::abs(sum - 1) > 1e-7)
    {
        return MakeGeometryError(invalid);
    }
    return value;
}
GeometryResult<CageBinding> MeanValueBinding(const Mesh& cage, V query)
{
    auto g = Inspect(cage);
    if (g.HasValue() == false)
    {
        return MakeGeometryError(g.GetError());
    }
    auto& p = cage.m_Points;
    auto location = ClassifyClosedSurface(p, cage.m_Faces, query);
    if (location.HasValue() == false || *location == SolidLocation::Outside)
    {
        return MakeGeometryError(invalid);
    }
    CageBinding result;
    auto& w = result.m_Weights;
    w.resize(p.size());
    if (*location == SolidLocation::Boundary)
    {
        // 頂点・辺を含め、球面への投影が特異な境界では面の線形座標に切り替える。
        double best = std::numeric_limits<double>::infinity();
        for (auto f : cage.m_Faces)
        {
            auto q = math::geometry::ClosestPointOnTriangle(query, p[f[0]], p[f[1]], p[f[2]]);
            double distance = (q.m_Point - query).Length();
            if (distance < best)
            {
                best = distance;
                std::fill(w.begin(), w.end(), 0);
                for (int k = 0; k < 3; ++k)
                {
                    w[f[k]] = q.m_Weights[k];
                }
            }
        }
        return result;
    }
    for (auto f : cage.m_Faces)
    {
        V u[3];
        double radius[3];
        for (int i = 0; i < 3; ++i)
        {
            u[i] = p[f[i]] - query;
            radius[i] = u[i].Length();
            u[i] = u[i] * (1 / radius[i]);
        }
        double det = V::Dot(u[0], V::Cross(u[1], u[2]));
        if (std::abs(det) < 1e-14)
        {
            continue;
        }
        // 球面三角形の方向ベクトルの積分を大円弧の法線和で求め、三方向の基底へ分解する。
        V integral{};
        for (int i = 0; i < 3; ++i)
        {
            auto a = u[i];
            auto b = u[(i + 1) % 3];
            auto axis = V::Cross(a, b);
            integral = integral + axis * (std::atan2(axis.Length(), V::Dot(a, b)) / axis.Length());
        }
        for (int i = 0; i < 3; ++i)
        {
            w[f[i]] += V::Dot(integral, V::Cross(u[(i + 1) % 3], u[(i + 2) % 3])) / (det * radius[i]);
        }
    }
    double total = std::accumulate(w.begin(), w.end(), 0.0);
    if (std::isfinite(total) == false || total == 0)
    {
        return MakeGeometryError(invalid);
    }
    for (auto& x : w)
    {
        x /= total;
    }
    auto check = ApplyBinding(result, p);
    if (check.HasValue() == false || (*check - query).Length() > 1e-7 * (1 + query.Length()))
    {
        return MakeGeometryError(invalid);
    }
    return result;
}
GeometryResult<CageBinding> HarmonicBinding(const TetMesh& cage, V query)
{
    auto mesh = BuildTetMesh(cage.m_Points, cage.m_Cells);
    if (mesh.HasValue() == false)
    {
        return MakeGeometryError(mesh.GetError());
    }
    auto cell = LocateTet(*mesh, query);
    if (cell.HasValue() == false || *cell >= mesh->m_Cells.size())
    {
        return MakeGeometryError(invalid);
    }
    const auto& p = mesh->m_Points;
    size_t n = p.size();
    std::vector<bool> boundary(n);
    for (auto f : mesh->m_Boundary)
    {
        for (Id j : f)
        {
            boundary[j] = true;
        }
    }
    auto t = mesh->m_Cells[*cell];
    auto local = math::geometry::TetrahedronBarycentric(query, p[t[0]], p[t[1]], p[t[2]], p[t[3]]);
    if (local.has_value() == false)
    {
        return MakeGeometryError(invalid);
    }
    CageBinding result;
    auto& w = result.m_Weights;
    w.resize(n);
    std::vector<double> rhs(n);
    std::vector<double> x(n);
    for (int j = 0; j < 4; ++j)
    {
        if (boundary[t[j]])
        {
            w[t[j]] = local->m_Weights[j];
        }
        else
        {
            rhs[t[j]] = local->m_Weights[j];
        }
    }
    // 一次要素の剛性行列。対称性を使い、境界頂点ごとの求解を内部自由度の随伴問題一回にまとめる。
    std::vector<Sparse::Entry> entries;
    std::vector<Sparse::Entry> coupling;
    for (Id i = 0; i < n; ++i)
    {
        if (boundary[i])
        {
            entries.push_back({i, i, 1});
        }
    }
    for (auto f : mesh->m_Cells)
    {
        auto a = p[f[0]];
        auto b = p[f[1]];
        auto c = p[f[2]];
        auto d = p[f[3]];
        auto gradients = math::geometry::TetrahedronShapeFunctionGradients(a, b, c, d);
        if (gradients.has_value() == false)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement);
        }
        double volume = V::Dot(b - a, V::Cross(c - a, d - a)) / 6;
        for (int i = 0; i < 4; ++i)
        {
            if (boundary[f[i]])
            {
                continue;
            }
            for (int j = 0; j < 4; ++j)
            {
                auto& list = boundary[f[j]] ? coupling : entries;
                list.push_back({f[i], f[j], volume * V::Dot((*gradients)[i], (*gradients)[j])});
            }
        }
    }
    auto matrix = Sparse::FromCOO(n, n, entries);
    if (matrix.has_value() == false || Solve(*matrix, rhs, x) == false)
    {
        return MakeGeometryError(invalid);
    }
    for (auto entry : coupling)
    {
        w[entry.m_Column] -= entry.m_Value * x[entry.m_Row];
    }
    auto check = ApplyBinding(result, p);
    if (check.HasValue() == false || (*check - query).Length() > 1e-7 * (1 + query.Length()))
    {
        return MakeGeometryError(invalid);
    }
    return result;
}
}
