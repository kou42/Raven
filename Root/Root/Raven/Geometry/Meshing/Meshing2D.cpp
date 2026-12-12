#include "Raven/Geometry/Meshing/Meshing2D.h"
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
#include "Raven/Geometry/Voronoi/VoronoiPolygon2D.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <numeric>
#include <optional>
#include <queue>
#include <set>

namespace Raven::geometry
{
PlanarGraph2D PlanarGraph2D::FromFloat(std::span<const math::Vec2> points, std::span<const Segment2D> segments)
{
    PlanarGraph2D graph;
    graph.m_Points.reserve(points.size());
    for (const auto& p : points)
    {
        graph.m_Points.emplace_back(static_cast<double>(p[0]), static_cast<double>(p[1]));
    }
    graph.m_Segments.assign(segments.begin(), segments.end());
    return graph;
}

namespace
{
using MeshPoint = math::DVec2;
using Id = std::uint32_t;
using Edge = std::array<Id, 2>;
using Faces = std::vector<TriangleVertices>;
using Points = std::span<const MeshPoint>;

struct Less
{
    bool operator()(const MeshPoint& a, const MeshPoint& b) const
    {
        return a[0] < b[0] || (a[0] == b[0] && a[1] < b[1]);
    }
};

bool Finite(const MeshPoint& p)
{
    return std::isfinite(p[0]) && std::isfinite(p[1]);
}

Edge Key(Id a, Id b)
{
    return {std::min(a, b), std::max(a, b)};
}

bool Crosses(Points p, Edge a, Edge b)
{
    return ExactOrient2D(p[a[0]], p[a[1]], p[b[0]]) * ExactOrient2D(p[a[0]], p[a[1]], p[b[1]]) < 0 &&
           ExactOrient2D(p[b[0]], p[b[1]], p[a[0]]) * ExactOrient2D(p[b[0]], p[b[1]], p[a[1]]) < 0;
}

struct Event
{
    std::vector<Id> m_Start;
    std::set<Id> m_Through;
};

struct SweepEdge
{
    Id m_Left;
    Id m_Right;
    Id m_Last;
    std::int64_t m_Weight;
};

// 軸平行な辺では固定成分を元の値に保つ。丸めで端点に潰れる交差は呼び出し側で拒否する。
MeshPoint Intersection(const MeshPoint& a, const MeshPoint& b, const MeshPoint& c, const MeshPoint& d)
{
    const auto u = b - a;
    const auto v = d - c;
    const auto w = c - a;
    const double t = (w[0] * v[1] - w[1] * v[0]) / (u[0] * v[1] - u[1] * v[0]);
    MeshPoint result = a + u * t;
    for (int i = 0; i < 2; ++i)
    {
        if (c[i] == d[i])
        {
            result[i] = c[i];
        }
    }
    return result;
}

bool Accumulate(std::int64_t& value, std::int64_t delta)
{
    constexpr auto limit = std::numeric_limits<std::int64_t>::max();
    if ((delta > 0 && value > limit - delta) || (delta < 0 && value < -limit - delta))
    {
        return false;
    }
    value += delta;
    return true;
}
}

namespace
{
GeometryResult<Arrangement2D> Sweep(const PlanarGraph2D& input, bool verify)
{
    if (input.m_Points.empty())
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    if (input.m_Points.size() >= UINT32_MAX || input.m_Segments.size() >= UINT32_MAX)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    Arrangement2D result;
    auto& p = result.m_Graph.m_Points;
    std::map<MeshPoint, Id, Less> ids;
    std::map<MeshPoint, Event, Less> events;
    for (const auto& point : input.m_Points)
    {
        if (Finite(point) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, result.m_InputToVertex.size());
        }
        auto [it, added] = ids.emplace(point, static_cast<Id>(p.size()));
        if (added)
        {
            p.push_back(point);
            events.try_emplace(point);
        }
        result.m_InputToVertex.push_back(it->second);
    }
    result.m_DuplicatePoints = input.m_Points.size() - p.size();
    std::vector<SweepEdge> edges;
    for (const auto& s : input.m_Segments)
    {
        if (std::max(s.m_From, s.m_To) >= input.m_Points.size())
        {
            return MakeGeometryError(GeometryStatus::IndexOutOfRange, edges.size());
        }
        auto a = result.m_InputToVertex[s.m_From];
        auto b = result.m_InputToVertex[s.m_To];
        if (a == b)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, edges.size());
        }
        if (s.m_Winding == INT64_MIN)
        {
            return MakeGeometryError(GeometryStatus::CapacityExceeded, edges.size());
        }
        const bool reverse = Less{}(p[b], p[a]);
        if (reverse)
        {
            std::swap(a, b);
        }
        events[p[a]].m_Start.push_back(static_cast<Id>(edges.size()));
        events[p[b]].m_Through.insert(static_cast<Id>(edges.size()));
        edges.push_back({a, b, a, reverse ? -s.m_Winding : s.m_Winding});
    }

    // Bentley–Ottmann。辞書順は鉛直辺も下端から上端へ処理する微小傾斜に相当する。
    // 状態を配列にして同一点の交差・端点・重なりを一括で入れ替える（移動は線形）。
    std::vector<Id> active;
    std::map<Edge, std::int64_t> pieces;
    while (events.empty() == false)
    {
        auto node = events.extract(events.begin());
        const auto& x = node.key();
        auto& event = node.mapped();
        if (p.size() >= UINT32_MAX - 1u)
        {
            return MakeGeometryError(GeometryStatus::CapacityExceeded);
        }
        auto [it, added] = ids.emplace(x, static_cast<Id>(p.size()));
        if (added)
        {
            p.push_back(x);
        }
        const Id v = it->second;
        // 同一直線を共有する重複辺には、隣接イベントの丸め済み交点を同時に適用する。
        // 同じ座標を別の辺から再計算すると 1 ulp の差で微小辺を作る場合がある。
        if (added)
        {
            for (Id i : active)
            {
                for (Id j : event.m_Through)
                {
                    const auto& a = edges[i];
                    const auto& b = edges[j];
                    if (ExactOrient2D(p[b.m_Left], p[b.m_Right], p[a.m_Left]) == 0 &&
                        ExactOrient2D(p[b.m_Left], p[b.m_Right], p[a.m_Right]) == 0)
                    {
                        event.m_Through.insert(i);
                        break;
                    }
                }
            }
        }
        auto side = [&](Id i) {
            const auto& e = edges[i];
            return event.m_Through.contains(i) ? 0 : ExactOrient2D(p[e.m_Left], p[e.m_Right], x);
        };
        auto first = std::find_if(active.begin(), active.end(), [&](Id i) { return side(i) <= 0; });
        auto last = first;
        while (last != active.end() && side(*last) == 0)
        {
            auto& e = edges[*last];
            event.m_Through.erase(*last);
            const auto key = Key(e.m_Last, v);
            auto [part, fresh] = pieces.emplace(key, 0);
            if (fresh == false)
            {
                ++result.m_MergedSegments;
            }
            if (Accumulate(part->second, e.m_Last < v ? e.m_Weight : -e.m_Weight) == false)
            {
                return MakeGeometryError(GeometryStatus::CapacityExceeded);
            }
            e.m_Last = v;
            if (e.m_Right != v)
            {
                event.m_Start.push_back(*last);
            }
            ++last;
        }
        if (event.m_Through.empty() == false)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity);
        }
        auto& block = event.m_Start;
        std::sort(block.begin(), block.end(), [&](Id a, Id b) {
            const int turn = ExactOrient2D(x, p[edges[a].m_Right], p[edges[b].m_Right]);
            return turn == 0 ? a < b : turn > 0;
        });
        const auto pos = static_cast<std::size_t>(first - active.begin());
        active.erase(first, last);
        active.insert(active.begin() + pos, block.begin(), block.end());
        // 新たに隣り合うのは更新区間の両端だけ。交点を通過した二辺は再登録しない。
        for (auto j : {pos, pos + block.size()})
        {
            if (j == 0 || j >= active.size())
            {
                continue;
            }
            const Id i = active[j - 1];
            const Id k = active[j];
            const auto& a = edges[i];
            const auto& b = edges[k];
            if (a.m_Last == b.m_Last || Crosses(p, {a.m_Left, a.m_Right}, {b.m_Left, b.m_Right}) == false)
            {
                continue;
            }
            if (verify)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity);
            }
            const MeshPoint q = i < k ? Intersection(p[a.m_Left], p[a.m_Right], p[b.m_Left], p[b.m_Right])
                                      : Intersection(p[b.m_Left], p[b.m_Right], p[a.m_Left], p[a.m_Right]);
            if (Finite(q) == false || Less{}(p[a.m_Left], q) == false || Less{}(p[b.m_Left], q) == false ||
                Less{}(q, p[a.m_Right]) == false || Less{}(q, p[b.m_Right]) == false)
            {
                return MakeGeometryError(GeometryStatus::DegenerateElement);
            }
            if (Less{}(x, q))
            {
                events[q].m_Through.insert({i, k});
            }
        }
    }
    if (active.empty() == false)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    for (auto [key, weight] : pieces)
    {
        result.m_Graph.m_Segments.push_back({key[0], key[1], weight});
    }
    if (result.m_DuplicatePoints + result.m_MergedSegments > 0)
    {
        result.m_Completeness = Completeness::Partial;
    }
    return result;
}
}

GeometryResult<Arrangement2D> ArrangeSegments2D(const PlanarGraph2D& input)
{
    auto result = Sweep(input, false);
    if (result.HasValue() && result->m_Graph.m_Points.size() > input.m_Points.size() - result->m_DuplicatePoints)
    {
        // 構成座標は double。丸め後の PSLG に交差・未分割の T 字・重なりが残れば公開しない。
        auto check = Sweep(result->m_Graph, true);
        if (check.HasValue() == false || check->m_Graph.m_Segments.size() != result->m_Graph.m_Segments.size() ||
            check->m_MergedSegments != 0)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity);
        }
    }
    return result;
}

namespace
{
using Ring = std::vector<Id>;

bool NormalizeRing(Points p, Ring& ring)
{
    if (ring.size() < 3)
    {
        return false;
    }
    const auto left = std::min_element(ring.begin(), ring.end(), [&](Id a, Id b) { return Less{}(p[a], p[b]); });
    std::rotate(ring.begin(), left, ring.end());
    const int turn = ExactOrient2D(p[ring.back()], p[ring.front()], p[ring[1]]);
    if (turn < 0)
    {
        std::reverse(ring.begin() + 1, ring.end());
    }
    return turn != 0;
}

bool ClipEars(Points p, Ring ring, Faces& faces)
{
    if (NormalizeRing(p, ring) == false)
    {
        return false;
    }
    while (ring.size() >= 3)
    {
        bool clipped = false;
        for (std::size_t i = 0; i < ring.size(); ++i)
        {
            const Id a = ring[(i + ring.size() - 1) % ring.size()];
            const Id b = ring[i];
            const Id c = ring[(i + 1) % ring.size()];
            if (ExactOrient2D(p[a], p[b], p[c]) <= 0)
            {
                continue;
            }
            // 対角線上の頂点も含めて調べ、共線な境界頂点が失われるのを防ぐ。
            if (std::any_of(ring.begin(), ring.end(), [&](Id v) {
                    return v != a && v != b && v != c && ExactOrient2D(p[a], p[b], p[v]) >= 0 &&
                           ExactOrient2D(p[b], p[c], p[v]) >= 0 && ExactOrient2D(p[c], p[a], p[v]) >= 0;
                }))
            {
                continue;
            }
            faces.push_back({a, b, c});
            ring.erase(ring.begin() + i);
            clipped = true;
            break;
        }
        if (clipped == false)
        {
            return false;
        }
    }
    return true;
}

// 左端から右端へ下側と上側の鎖をマージし、未処理の対角線をスタックに残す。
bool Monotone(Points p, Ring ring, Faces& faces)
{
    if (NormalizeRing(p, ring) == false)
    {
        return false;
    }
    Ring order{ring[0]};
    std::vector<bool> lower(ring.size());
    std::size_t l = 1;
    std::size_t r = ring.size() - 1;
    while (l <= r)
    {
        const bool bottom = Less{}(p[ring[l]], p[ring[r]]);
        const Id next = bottom ? ring[l++] : ring[r--];
        if (Less{}(p[order.back()], p[next]) == false)
        {
            return false;
        }
        lower[next] = bottom;
        order.push_back(next);
    }
    Ring stack{order[0], order[1]};
    for (std::size_t i = 2; i < order.size(); ++i)
    {
        const Id v = order[i];
        const bool across = i + 1 == order.size() || lower[v] != lower[stack.back()];
        while (stack.size() >= 2)
        {
            const Id a = stack[stack.size() - 2];
            const Id b = stack.back();
            const int sign = ExactOrient2D(p[a], p[b], p[v]);
            if (across == false && (lower[v] ? sign <= 0 : sign >= 0))
            {
                break;
            }
            if (sign == 0)
            {
                return false;
            }
            faces.push_back(sign > 0 ? TriangleVertices{a, b, v} : TriangleVertices{b, a, v});
            stack.pop_back();
        }
        if (across)
        {
            stack.assign(1, order[i - 1]);
        }
        stack.push_back(v);
    }
    return faces.size() == ring.size() - 2;
}
}

GeometryResult<Faces> TriangulatePolygon2D(Points polygon, PolygonMethod method)
{
    if (polygon.size() < 3 || polygon.size() >= UINT32_MAX)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    PlanarGraph2D input;
    input.m_Points.assign(polygon.begin(), polygon.end());
    Ring ring(polygon.size());
    std::iota(ring.begin(), ring.end(), 0u);
    for (Id i : ring)
    {
        input.m_Segments.push_back({i, ring[(i + 1) % ring.size()]});
    }
    auto checked = ArrangeSegments2D(input);
    if (checked.HasValue() == false)
    {
        return MakeGeometryError(checked.GetError());
    }
    if (checked->m_Completeness != Completeness::Complete || checked->m_Graph.m_Points.size() != ring.size() ||
        checked->m_Graph.m_Segments.size() != ring.size())
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    Faces faces;
    if ((method == PolygonMethod::Monotone ? Monotone(polygon, ring, faces) : ClipEars(polygon, ring, faces)) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    return faces;
}

namespace
{
struct Side
{
    std::size_t m_Face;
    Id m_Opposite;
    int m_Direction;
};
using Adjacency = std::map<Edge, std::vector<Side>>;
using Constraints = std::map<Edge, std::int64_t>;

void Register(Adjacency& adj, const Faces& faces, std::size_t i)
{
    const auto& t = faces[i];
    for (int j = 0; j < 3; ++j)
    {
        const Id a = t[j];
        const Id b = t[(j + 1) % 3];
        adj[Key(a, b)].push_back({i, t[(j + 2) % 3], a < b ? 1 : -1});
    }
}

void Flip(Adjacency& adj, Faces& faces, Edge edge)
{
    const auto sides = adj.at(edge);
    for (const auto& side : sides)
    {
        const auto& t = faces[side.m_Face];
        for (int j = 0; j < 3; ++j)
        {
            auto it = adj.find(Key(t[j], t[(j + 1) % 3]));
            std::erase_if(it->second, [&](const Side& s) { return s.m_Face == side.m_Face; });
            if (it->second.empty())
            {
                adj.erase(it);
            }
        }
    }
    const Id c = sides[0].m_Opposite;
    const Id d = sides[1].m_Opposite;
    if (sides[0].m_Direction < 0)
    {
        std::swap(edge[0], edge[1]);
    }
    faces[sides[0].m_Face] = {c, d, edge[1]};
    faces[sides[1].m_Face] = {d, c, edge[0]};
    Register(adj, faces, sides[0].m_Face);
    Register(adj, faces, sides[1].m_Face);
}

GeometryResult<void> Recover(Points p, Faces& faces, Adjacency& adj, const Constraints& constraints)
{
    // 非凸な四辺形では隣接辺の反転を先に行う。進捗のない一巡と循環を区別する。
    for (const auto& [target, weight] : constraints)
    {
        if (adj.contains(target))
        {
            continue;
        }
        std::queue<Edge> queue;
        for (const auto& [edge, sides] : adj)
        {
            if (Crosses(p, edge, target))
            {
                queue.push(edge);
            }
        }
        auto budget = (queue.size() + 1) * (queue.size() + 1);
        std::size_t stalled = 0;
        while (queue.empty() == false)
        {
            if (budget-- == 0)
            {
                return MakeGeometryError(GeometryStatus::CapacityExceeded);
            }
            const Edge edge = queue.front();
            queue.pop();
            const auto& sides = adj.at(edge);
            if (sides.size() != 2 || constraints.contains(edge))
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity);
            }
            const Edge other = Key(sides[0].m_Opposite, sides[1].m_Opposite);
            if (Crosses(p, edge, other) == false)
            {
                queue.push(edge);
                if (++stalled >= queue.size())
                {
                    return MakeGeometryError(GeometryStatus::BrokenConnectivity);
                }
                continue;
            }
            stalled = 0;
            Flip(adj, faces, edge);
            if (Crosses(p, target, other))
            {
                queue.push(other);
            }
        }
        if (adj.contains(target) == false)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity);
        }
    }

    // Lawson の局所空円条件。制約越しの頂点は不可視。共円なら現在の対角線を維持する。
    std::set<Edge> dirty;
    for (const auto& [edge, sides] : adj)
    {
        dirty.insert(edge);
    }
    auto remaining = faces.size() * faces.size() + 1;
    while (dirty.empty() == false)
    {
        const auto edge = *dirty.begin();
        dirty.erase(dirty.begin());
        const auto& sides = adj.at(edge);
        if (sides.size() != 2 || constraints.contains(edge))
        {
            continue;
        }
        const Id c = sides[0].m_Opposite;
        const Id d = sides[1].m_Opposite;
        if (Crosses(p, edge, {c, d}) &&
            sides[0].m_Direction * ExactPowerTest2D(p[edge[0]], 0., p[edge[1]], 0., p[c], 0., p[d], 0.) > 0)
        {
            if (remaining-- == 0)
            {
                return MakeGeometryError(GeometryStatus::CapacityExceeded);
            }
            Flip(adj, faces, edge);
            for (Id v : edge)
            {
                dirty.insert(Key(v, c));
                dirty.insert(Key(v, d));
            }
        }
    }
    return {};
}

// 外部を巻き数 0 の仮想面とする。正方向の辺の右から左へ渡るときだけ重みを加算する。
GeometryResult<void> Classify(Faces& faces, const Adjacency& adj, const Constraints& constraints, DomainRule rule)
{
    struct Link
    {
        std::size_t m_To;
        std::int64_t m_Delta;
    };
    const auto outside = faces.size();
    std::vector<std::vector<Link>> links(outside + 1);
    for (const auto& [edge, sides] : adj)
    {
        const auto a = sides[0].m_Face;
        const auto b = sides.size() == 2 ? sides[1].m_Face : outside;
        const auto found = constraints.find(edge);
        const auto w = found == constraints.end() ? 0 : found->second * sides[0].m_Direction;
        links[b].push_back({a, w});
        links[a].push_back({b, -w});
    }
    std::vector<std::optional<std::int64_t>> winding(outside + 1);
    std::queue<std::size_t> pending;
    winding[outside] = 0;
    pending.push(outside);
    while (pending.empty() == false)
    {
        const auto i = pending.front();
        pending.pop();
        for (auto [j, delta] : links[i])
        {
            auto w = *winding[i];
            if (Accumulate(w, delta) == false)
            {
                return MakeGeometryError(GeometryStatus::CapacityExceeded);
            }
            if (rule == DomainRule::EvenOdd)
            {
                w &= 1;
            }
            if (winding[j].has_value() == false)
            {
                winding[j] = w;
                pending.push(j);
            }
            else if (*winding[j] != w)
            {
                return MakeGeometryError(GeometryStatus::InconsistentOrientation);
            }
        }
    }
    Faces inside;
    for (std::size_t i = 0; i < outside; ++i)
    {
        if (winding[i] != 0)
        {
            inside.push_back(faces[i]);
        }
    }
    faces.swap(inside);
    return {};
}

GeometryResult<Faces> Triangulate(const PlanarGraph2D& graph, DomainRule rule)
{
    const auto& p = graph.m_Points;
    auto base = BuildDelaunayTriangulation2D<double>(p);
    if (base.HasValue() == false)
    {
        return MakeGeometryError(base.GetError());
    }
    auto faces = base->m_Triangulation.GetTriangles();
    if (faces.empty())
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    Adjacency adj;
    for (std::size_t i = 0; i < faces.size(); ++i)
    {
        for (Id& v : faces[i])
        {
            v = base->m_VertexToInput[v];
        }
        Register(adj, faces, i);
    }
    Constraints constraints;
    for (const auto& s : graph.m_Segments)
    {
        constraints[Key(s.m_From, s.m_To)] = s.m_From < s.m_To ? s.m_Winding : -s.m_Winding;
    }
    auto recovered = Recover(p, faces, adj, constraints);
    if (recovered.HasValue() == false)
    {
        return MakeGeometryError(recovered.GetError());
    }
    if (rule != DomainRule::ConvexHull)
    {
        auto classified = Classify(faces, adj, constraints, rule);
        if (classified.HasValue() == false)
        {
            return MakeGeometryError(classified.GetError());
        }
    }
    return faces;
}
}

GeometryResult<ConstrainedMesh2D> BuildConstrainedDelaunay2D(const PlanarGraph2D& input, DomainRule rule)
{
    auto arrangement = ArrangeSegments2D(input);
    if (arrangement.HasValue() == false)
    {
        return MakeGeometryError(arrangement.GetError());
    }
    auto faces = Triangulate(arrangement->m_Graph, rule);
    if (faces.HasValue() == false)
    {
        return MakeGeometryError(faces.GetError());
    }
    return ConstrainedMesh2D{std::move(*arrangement), std::move(*faces)};
}

namespace
{
double Angle(const MeshPoint& a, const MeshPoint& b, const MeshPoint& c)
{
    const auto u = b - a;
    const auto v = c - a;
    return std::atan2(std::abs(u[0] * v[1] - u[1] * v[0]), u[0] * v[0] + u[1] * v[1]) * 180.0 / std::numbers::pi;
}

bool Encroaches(const MeshPoint& a, const MeshPoint& b, const MeshPoint& x)
{
    const auto u = x - a;
    const auto v = x - b;
    return u[0] * v[0] + u[1] * v[1] < 0;
}

bool Blocked(const MeshPoint& a, const MeshPoint& b, const MeshPoint& x, const MeshPoint& y)
{
    return ExactOrient2D(a, b, x) * ExactOrient2D(a, b, y) < 0 && ExactOrient2D(x, y, a) * ExactOrient2D(x, y, b) <= 0;
}

// Chew II で境界を分割する際、直径円内の自由な追加点を除去する。
// 入力点・交点・制約上の点は固定し、圧縮後の添字を全制約に反映する。
void RemoveFreePoints(PlanarGraph2D& graph, std::size_t fixed, MeshPoint a, MeshPoint b)
{
    auto& p = graph.m_Points;
    std::vector<bool> keep(p.size());
    for (auto s : graph.m_Segments)
    {
        keep[s.m_From] = true;
        keep[s.m_To] = true;
    }
    Ring remap(p.size());
    Id count = 0;
    for (Id i = 0; i < p.size(); ++i)
    {
        if (i < fixed || keep[i] || Encroaches(a, b, p[i]) == false)
        {
            remap[i] = count;
            p[count++] = p[i];
        }
    }
    p.resize(count);
    for (auto& s : graph.m_Segments)
    {
        s.m_From = remap[s.m_From];
        s.m_To = remap[s.m_To];
    }
}
}

GeometryResult<ConstrainedMesh2D> RefineDelaunay2D(const PlanarGraph2D& input, const RefinementOptions2D& options)
{
    if (std::isfinite(options.m_MinAngleDegrees) == false || options.m_MinAngleDegrees < 0 || options.m_MinAngleDegrees > 60 ||
        (options.m_MaxEdgeLength > 0) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    auto built = BuildConstrainedDelaunay2D(input, options.m_Domain);
    if (built.HasValue() == false)
    {
        return MakeGeometryError(built.GetError());
    }
    auto& graph = built->m_Arrangement.m_Graph;
    auto& segments = graph.m_Segments;
    auto& p = graph.m_Points;
    auto& faces = built->m_Triangles;
    if (faces.empty())
    {
        return built;
    }
    const auto fixed = p.size();
    // 凸包外へ外心を挿入して面積が増えないよう、開放辺も巻き数 0 の制約にする。
    Adjacency adj;
    for (std::size_t i = 0; i < faces.size(); ++i)
    {
        Register(adj, faces, i);
    }
    for (auto s : segments)
    {
        adj.erase(Key(s.m_From, s.m_To));
    }
    for (const auto& [e, sides] : adj)
    {
        if (sides.size() == 1)
        {
            segments.push_back({e[0], e[1], 0});
        }
    }
    // 既に両辺が固定された角は、点を追加しても広げられない。
    std::set<Edge> fixedEdges;
    for (auto s : segments)
    {
        fixedEdges.insert(Key(s.m_From, s.m_To));
    }
    for (auto t : faces)
    {
        for (int j = 0; j < 3; ++j)
        {
            const auto a = t[j];
            const auto b = t[(j + 1) % 3];
            const auto c = t[(j + 2) % 3];
            if (fixedEdges.contains(Key(a, b)) && fixedEdges.contains(Key(a, c)) &&
                Angle(p[a], p[b], p[c]) < options.m_MinAngleDegrees)
            {
                return MakeGeometryError(GeometryStatus::InvalidArgument, a);
            }
        }
    }
    const bool ruppert = options.m_Method == RefinementMethod::Ruppert;
    for (std::size_t used = 0;; ++used)
    {
        std::size_t split = segments.size();
        if (ruppert)
        {
            for (std::size_t i = 0; i < segments.size(); ++i)
            {
                const auto& s = segments[i];
                if (std::any_of(p.begin(), p.end(), [&](const MeshPoint& x) { return Encroaches(p[s.m_From], p[s.m_To], x); }))
                {
                    split = i;
                    break;
                }
            }
        }
        std::optional<MeshPoint> candidate;
        if (split == segments.size())
        {
            for (auto t : faces)
            {
                bool bad = false;
                for (int j = 0; j < 3; ++j)
                {
                    const auto& a = p[t[j]];
                    const auto& b = p[t[(j + 1) % 3]];
                    const auto& c = p[t[(j + 2) % 3]];
                    const double angle = Angle(a, b, c);
                    if (std::isfinite(angle) == false)
                    {
                        return MakeGeometryError(GeometryStatus::DegenerateElement);
                    }
                    if (angle < options.m_MinAngleDegrees || std::hypot(a[0] - b[0], a[1] - b[1]) > options.m_MaxEdgeLength)
                    {
                        bad = true;
                    }
                }
                if (bad == false)
                {
                    continue;
                }
                candidate = ComputeCircumcenter2D(p[t[0]], p[t[1]], p[t[2]]);
                if (Finite(*candidate) == false)
                {
                    return MakeGeometryError(GeometryStatus::DegenerateElement);
                }
                const auto center = (p[t[0]] + p[t[1]] + p[t[2]]) * (1.0 / 3.0);
                for (std::size_t i = 0; i < segments.size(); ++i)
                {
                    const auto& a = p[segments[i].m_From];
                    const auto& b = p[segments[i].m_To];
                    if (Blocked(a, b, center, *candidate) ||
                        ((ruppert || ExactOrient2D(a, b, *candidate) == 0) && Encroaches(a, b, *candidate)))
                    {
                        split = i;
                        break;
                    }
                }
                break;
            }
        }
        if (split == segments.size() && candidate.has_value() == false)
        {
            return built;
        }
        if (used >= options.m_MaxSteinerPoints || p.size() >= UINT32_MAX - 1u)
        {
            return MakeGeometryError(GeometryStatus::CapacityExceeded, used);
        }
        if (split < segments.size())
        {
            auto& s = segments[split];
            const MeshPoint a = p[s.m_From];
            const MeshPoint b = p[s.m_To];
            candidate = MeshPoint{std::midpoint(a[0], b[0]), std::midpoint(a[1], b[1])};
            if (ruppert == false)
            {
                RemoveFreePoints(graph, fixed, a, b);
            }
            const auto end = s.m_To;
            s.m_To = static_cast<Id>(p.size());
            segments.push_back({s.m_To, end, s.m_Winding});
        }
        if (std::any_of(p.begin(), p.end(), [&](const MeshPoint& x) { return x[0] == (*candidate)[0] && x[1] == (*candidate)[1]; }))
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, used);
        }
        p.push_back(*candidate);
        auto next = Triangulate(graph, options.m_Domain);
        if (next.HasValue() == false)
        {
            return MakeGeometryError(next.GetError());
        }
        faces = std::move(*next);
    }
}
}
