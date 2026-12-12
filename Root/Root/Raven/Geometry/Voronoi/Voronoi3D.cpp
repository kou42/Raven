#include "Raven/Geometry/Voronoi/Voronoi3D.h"
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Spatial/Spatial3D.h"
#include "Raven/Geometry/Topology/TopologyValidation.h"
#include "Raven/Math/Geometry/SimplexGeometry.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <set>

namespace Raven::geometry
{
namespace
{
using V = math::DVec3;
using Id = std::uint32_t;
using Points = std::span<const V>;
using Pair = std::array<Id, 2>;
using Poly = ConvexPolyhedron<double>;
constexpr Id invalid = UINT32_MAX;

Pair Sorted(Id a, Id b)
{
    return {std::min(a, b), std::max(a, b)};
}

bool Finite(const V& v)
{
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

Id Root(std::vector<Id>& parents, Id i)
{
    while (parents[i] != i)
    {
        parents[i] = parents[parents[i]];
        i = parents[i];
    }
    return i;
}

TetFace Opposite(TetVertices t, int slot)
{
    TetFace face{};
    int j = 0;
    for (int i = 0; i < 4; ++i)
    {
        if (i != slot)
        {
            face[j++] = t[i];
        }
    }
    if (slot % 2 == 1)
    {
        std::swap(face[0], face[1]);
    }
    return face;
}

// 双対面の境界は各有限頂点で次数 2。無限端を一つの仮想頂点として閉路をたどる。
bool OrderEdges(const std::vector<DualEdge3D>& edges, const std::set<Id>& ids, DualFace3D& face)
{
    std::map<Id, std::vector<Id>> incident;
    for (Id e : ids)
    {
        incident[edges[e].m_Start].push_back(e);
        incident[edges[e].m_End].push_back(e);
    }
    face.m_IsUnbounded = incident.contains(invalid);
    const Id start = face.m_IsUnbounded ? invalid : incident.begin()->first;
    Id vertex = start;
    Id previous = invalid;
    do
    {
        const auto& at = incident.at(vertex);
        if (at.size() != 2 || face.m_Edges.size() >= ids.size())
        {
            return false;
        }
        previous = at[0] == previous ? at[1] : at[0];
        face.m_Edges.push_back(previous);
        const auto& edge = edges[previous];
        vertex = edge.m_Start == vertex ? edge.m_End : edge.m_Start;
    } while (vertex != start);
    return face.m_Edges.size() == ids.size();
}
}

GeometryResult<VoronoiDiagram3D> ComputeVoronoi3D(const DelaunayVolume& volume)
{
    const auto& mesh = volume.m_Mesh;
    const auto& p = mesh.m_Points;
    const auto& cells = mesh.m_Cells;
    if (cells.empty() || cells.size() != mesh.m_Neighbors.size())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    std::vector<Id> parents(cells.size());
    std::iota(parents.begin(), parents.end(), 0u);
    for (const auto& t : cells)
    {
        if (*std::max_element(t.begin(), t.end()) >= p.size())
        {
            return MakeGeometryError(GeometryStatus::IndexOutOfRange);
        }
    }
    // 近似外心の距離で統合すると小さな実在の辺も失うため、共球性を厳密な符号で判定する。
    for (Id i = 0; i < cells.size(); ++i)
    {
        for (int slot = 0; slot < 4; ++slot)
        {
            const auto j = mesh.m_Neighbors[i][slot];
            if (j == invalid || j < i)
            {
                continue;
            }
            if (j >= cells.size() || j == i)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, i);
            }
            const auto [a, b, c, d] = cells[j];
            const auto sign = ExactPowerTest3D(p[a], 0., p[b], 0., p[c], 0., p[d], 0., p[cells[i][slot]], 0.);
            if (sign > 0)
            {
                return MakeGeometryError(GeometryStatus::InvalidArgument, i);
            }
            if (sign == 0)
            {
                const auto left = Root(parents, i);
                const auto right = Root(parents, j);
                parents[std::max(left, right)] = std::min(left, right);
            }
        }
    }
    VoronoiDiagram3D diagram;
    diagram.m_Cells.resize(p.size());
    auto& mapping = diagram.m_TetToVertex;
    mapping.resize(cells.size());
    for (Id i = 0; i < cells.size(); ++i)
    {
        const Id root = Root(parents, i);
        if (root == i)
        {
            const auto [a, b, c, d] = cells[i];
            const auto sphere = math::geometry::TetrahedronCircumsphere(p[a], p[b], p[c], p[d]);
            if (sphere.has_value() == false || Finite(sphere->m_Center) == false)
            {
                return MakeGeometryError(GeometryStatus::DegenerateElement, i);
            }
            mapping[i] = static_cast<Id>(diagram.m_Vertices.size());
            diagram.m_Vertices.push_back(sphere->m_Center);
        }
        mapping[i] = mapping[root];
    }
    std::map<Pair, Id> segments;
    std::map<Id, std::vector<std::pair<TetFace, Id>>> rays;
    std::map<Pair, std::set<Id>> boundaries;
    for (Id i = 0; i < cells.size(); ++i)
    {
        const Id start = mapping[i];
        for (int slot = 0; slot < 4; ++slot)
        {
            const auto j = mesh.m_Neighbors[i][slot];
            if (j < i || (j != invalid && mapping[j] == start))
            {
                continue;
            }
            const auto f = Opposite(cells[i], slot);
            Id edge = static_cast<Id>(diagram.m_Edges.size());
            if (j != invalid)
            {
                auto [it, added] = segments.emplace(Sorted(start, mapping[j]), edge);
                if (added)
                {
                    diagram.m_Edges.push_back({start, mapping[j]});
                }
                edge = it->second;
            }
            else
            {
                // 共球かつ同一支持平面の凸包三角形は 1 本の ray を共有する。
                for (const auto& [other, id] : rays[start])
                {
                    if (std::all_of(f.begin(), f.end(),
                                    [&](Id v) { return ExactOrient3D(p[other[0]], p[other[1]], p[other[2]], p[v]) == 0; }))
                    {
                        edge = id;
                        break;
                    }
                }
                if (edge == diagram.m_Edges.size())
                {
                    const auto normal = V::Cross(p[f[1]] - p[f[0]], p[f[2]] - p[f[0]]);
                    const double length = normal.Length();
                    if (length <= 0 || std::isfinite(length) == false)
                    {
                        return MakeGeometryError(GeometryStatus::DegenerateElement, i);
                    }
                    rays[start].emplace_back(f, edge);
                    diagram.m_Edges.push_back({start, invalid, normal * (1 / length)});
                }
            }
            for (int k = 0; k < 3; ++k)
            {
                boundaries[Sorted(f[k], f[(k + 1) % 3])].insert(edge);
            }
        }
    }
    for (const auto& [sites, edges] : boundaries)
    {
        // 共球多面体を分割した対角線の双対は面積 0 であり、隣接面には数えない。
        if (edges.size() < 2)
        {
            continue;
        }
        DualFace3D face;
        face.m_Sites = sites;
        if (OrderEdges(diagram.m_Edges, edges, face) == false)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity);
        }
        for (Id site : sites)
        {
            auto& cell = diagram.m_Cells[site];
            cell.m_IsUnbounded = cell.m_IsUnbounded || face.m_IsUnbounded;
            cell.m_Faces.push_back(static_cast<Id>(diagram.m_Faces.size()));
        }
        diagram.m_Faces.push_back(std::move(face));
    }
    return diagram;
}

namespace
{
bool MeasureCell(BoundedCell3D& cell)
{
    const auto& p = cell.m_Shape.m_Vertices;
    const auto& faces = cell.m_Shape.m_Faces;
    if (p.empty())
    {
        return faces.GetFaceCount() == 0;
    }
    // 基準頂点からの相対座標で扇形三角形と四面体を作り、平行移動による桁落ちを抑える。
    const V origin = p[faces.m_Indices.front()];
    V moment{};
    double volume6 = 0;
    for (Id i = 0; i < faces.GetFaceCount(); ++i)
    {
        const auto f = faces.GetFace(i);
        const auto a = p[f[0]] - origin;
        for (std::size_t j = 2; j < f.size(); ++j)
        {
            const auto b = p[f[j - 1]] - origin;
            const auto c = p[f[j]] - origin;
            const double contribution = V::Dot(a, V::Cross(b, c));
            volume6 += contribution;
            moment = moment + (a + b + c) * contribution;
        }
    }
    cell.m_Volume = volume6 / 6;
    if (cell.m_Volume <= 0 || std::isfinite(cell.m_Volume) == false)
    {
        return false;
    }
    cell.m_Centroid = origin + moment * (0.25 / volume6);
    return Finite(cell.m_Centroid);
}

bool ClosedCell(const Poly& shape)
{
    const auto topology = AnalyzeTopology(static_cast<Id>(shape.m_Vertices.size()), shape.m_Faces);
    return topology.HasValue() && topology->m_IsClosed && topology->m_IsManifold && topology->m_IsConsistentlyOriented &&
           topology->m_Components.size() == 1 && topology->m_IsolatedVertexCount == 0;
}

GeometryResult<BoundedCell3D> Cut(const BoundedCell3D& cell, const V& a, const V& b, const V& c, Id neighbor)
{
    if (cell.m_Sources.size() != cell.m_Shape.m_Faces.GetFaceCount() || neighbor == invalid)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    auto result = ClipConvexPolyhedron(cell.m_Shape, a, b, c);
    if (result.HasValue() == false)
    {
        return MakeGeometryError(result.GetError());
    }
    BoundedCell3D next;
    next.m_Shape = std::move(result->m_Polyhedron);
    for (Id source : result->m_FaceSource)
    {
        next.m_Sources.push_back(source == CapFaceSource ? CellFaceSource3D{invalid, neighbor} : cell.m_Sources[source]);
    }
    return next;
}
}

GeometryResult<BoundedCell3D> MakeRegionCell3D(const Poly& region)
{
    const auto& p = region.m_Vertices;
    const auto& faces = region.m_Faces;
    if (p.empty() || p.size() >= invalid || ClosedCell(region) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    for (const auto& x : p)
    {
        if (Finite(x) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput);
        }
    }
    BoundedCell3D cell;
    cell.m_Shape = region;
    for (Id i = 0; i < faces.GetFaceCount(); ++i)
    {
        const auto f = faces.GetFace(i);
        const auto& a = p[f[0]];
        const auto& b = p[f[1]];
        std::size_t j = 2;
        while (j < f.size() && AreCollinear3D(a, b, p[f[j]]))
        {
            ++j;
        }
        if (j == f.size())
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, i);
        }
        const auto& c = p[f[j]];
        for (auto v : f)
        {
            if (ExactOrient3D(a, b, c, p[v]) != 0)
            {
                return MakeGeometryError(GeometryStatus::InvalidArgument, i);
            }
        }
        for (const auto& x : p)
        {
            if (ExactOrient3D(a, b, c, x) > 0)
            {
                return MakeGeometryError(GeometryStatus::InvalidArgument, i);
            }
        }
        cell.m_Sources.push_back({i, invalid});
    }
    if (MeasureCell(cell) == false)
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    return cell;
}

GeometryResult<BoundedCell3D> ClipCell3D(const BoundedCell3D& cell, const V& a, const V& b, const V& c, Id neighbor)
{
    auto cut = Cut(cell, a, b, c, neighbor);
    if (cut.HasValue() == false)
    {
        return MakeGeometryError(cut.GetError());
    }
    if ((cut->m_Sources.empty() == false && ClosedCell(cut->m_Shape) == false) || MeasureCell(*cut) == false)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    return cut;
}

namespace
{
// power の二等分面は中点から法線方向へ (wi-wj)/(2|pj-pi|) だけ移動する。
// 同じ site 対は常に同じ 3 点を使い、反対側のセルでは向きだけを反転する。
GeometryResult<BoundedCell3D> Bisect(const BoundedCell3D& cell, Points p, std::span<const double> w, Id i, Id j)
{
    const auto [lo, hi] = Sorted(i, j);
    const auto n = p[hi] - p[lo];
    const double length2 = V::Dot(n, n);
    if (length2 == 0 || std::isfinite(length2) == false)
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement, j);
    }
    auto a = (p[lo] + p[hi]) * 0.5;
    int axis = 0;
    for (int k = 1; k < 3; ++k)
    {
        if (std::abs(n[k]) > std::abs(n[axis]))
        {
            axis = k;
        }
    }
    // n・(a - 中点) = (wi - wj)/2。除算の残差がゼロになる軸を優先しつつ、
    // 小さすぎる成分で割って平面の基準点が遠ざかるのを防ぐ。
    constexpr double maxOffsetAmplification = 32;
    const double offset = (w[lo] - w[hi]) * 0.5;
    int pivot = axis;
    for (int k = 0; offset != 0 && k < 3; ++k)
    {
        if (std::abs(n[k]) >= std::abs(n[axis]) / maxOffsetAmplification && n[k] != 0 &&
            std::fma(offset / n[k], n[k], -offset) == 0 &&
            (std::fma(offset / n[pivot], n[pivot], -offset) != 0 || std::abs(n[k]) > std::abs(n[pivot])))
        {
            pivot = k;
        }
    }
    a[pivot] += offset / n[pivot];
    const int u = (axis + 1) % 3;
    const int v = (axis + 2) % 3;
    // 格子の対角方向では平方根を基底長に使うと、加減算の丸めが左右で異なり、
    // 辺で触れるだけのセル間に微小な cap が生まれる。二進の桁移動で拡大する。
    const double magnitude = std::max({std::abs(a[0]), std::abs(a[1]), std::abs(a[2]), std::sqrt(length2)});
    if (std::isfinite(magnitude) == false)
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement, j);
    }
    const int exponent = std::ilogb(magnitude) - std::ilogb(std::abs(n[axis]));
    V b = a;
    V c = a;
    b[u] += std::scalbn(n[axis], exponent);
    b[axis] -= std::scalbn(n[u], exponent);
    c[v] += std::scalbn(n[axis], exponent);
    c[axis] -= std::scalbn(n[v], exponent);
    if ((n[axis] < 0) != (i == hi))
    {
        std::swap(b, c);
    }
    return Cut(cell, a, b, c, j);
}

double Reach(const BoundedCell3D& cell, const V& site, double weightGap)
{
    double r = 0;
    for (const auto& x : cell.m_Shape.m_Vertices)
    {
        const auto d = x - site;
        r = std::max(r, std::hypot(d[0], d[1], d[2]));
    }
    // 距離 D > R + sqrt(R² + w_max - wi) なら、どのセル内点でも相手の power が大きい。
    // 切断後のセルは縮小しかしないので、以後の候補の上限にも使える。
    const double limit = r + std::hypot(r, std::sqrt(weightGap));
    return limit * (1 + 64 * std::numeric_limits<double>::epsilon());
}
}

GeometryResult<BoundedDiagram3D> ComputePowerDiagram3D(Points sites, std::span<const double> weights, const Poly& region,
                                                       CellSearch3D search)
{
    if (sites.empty() || sites.size() != weights.size() || sites.size() >= invalid)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    auto initial = MakeRegionCell3D(region);
    if (initial.HasValue() == false)
    {
        return MakeGeometryError(initial.GetError());
    }
    std::map<std::array<double, 3>, Id> owners;
    std::vector<bool> active(sites.size(), true);
    for (Id i = 0; i < sites.size(); ++i)
    {
        const auto& p = sites[i];
        if (Finite(p) == false || std::isfinite(weights[i]) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, i);
        }
        auto [it, added] = owners.emplace(std::array{p[0], p[1], p[2]}, i);
        if (added == false)
        {
            if (weights[i] > weights[it->second])
            {
                active[it->second] = false;
                it->second = i;
            }
            else
            {
                active[i] = false;
            }
        }
    }
    const auto maxWeight = *std::max_element(weights.begin(), weights.end());
    PointTree3D tree;
    if (search == CellSearch3D::KDTree)
    {
        auto built = PointTree3D::Build(sites);
        if (built.HasValue() == false)
        {
            return MakeGeometryError(built.GetError());
        }
        tree = std::move(*built);
    }
    BoundedDiagram3D result;
    result.m_Cells.resize(sites.size());
    double sum = 0;
    for (Id i = 0; i < sites.size(); ++i)
    {
        if (active[i] == false)
        {
            continue;
        }
        auto& cell = result.m_Cells[i];
        cell = *initial;
        std::size_t offset = 0;
        std::size_t count = std::min<std::size_t>(16, sites.size());
        bool done = false;
        while (done == false)
        {
            std::vector<SpatialNeighbor> candidates;
            if (search == CellSearch3D::KDTree)
            {
                auto nearest = tree.Nearest(sites[i], count);
                if (nearest.HasValue() == false)
                {
                    return MakeGeometryError(nearest.GetError());
                }
                candidates = std::move(*nearest);
            }
            else
            {
                for (Id j = 0; j < sites.size(); ++j)
                {
                    auto d = sites[j] - sites[i];
                    candidates.push_back({std::hypot(d[0], d[1], d[2]), j});
                }
                std::sort(candidates.begin(), candidates.end());
            }
            for (std::size_t k = offset; k < candidates.size(); ++k)
            {
                const auto j = candidates[k].m_Index;
                if (j == i || active[j] == false)
                {
                    continue;
                }
                if (search == CellSearch3D::KDTree && candidates[k].m_Distance > Reach(cell, sites[i], maxWeight - weights[i]))
                {
                    done = true;
                    break;
                }
                auto next = Bisect(cell, sites, weights, i, j);
                if (next.HasValue() == false)
                {
                    return MakeGeometryError(next.GetError());
                }
                ++result.m_ClipCount;
                cell = std::move(*next);
                if (cell.m_Sources.empty())
                {
                    done = true;
                    break;
                }
            }
            offset = candidates.size();
            done = done || offset == sites.size();
            count = std::min(sites.size(), count * 2);
        }
        if ((cell.m_Sources.empty() == false && ClosedCell(cell.m_Shape) == false) || MeasureCell(cell) == false)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, i);
        }
        sum += cell.m_Volume;
    }
    // 体積和だけでは片側だけに残った微小面を検出できない。共有面は両方のセルで照合する。
    for (Id i = 0; i < result.m_Cells.size(); ++i)
    {
        for (const auto& source : result.m_Cells[i].m_Sources)
        {
            if (source.m_Neighbor == invalid)
            {
                continue;
            }
            const auto& other = result.m_Cells[source.m_Neighbor].m_Sources;
            if (std::none_of(other.begin(), other.end(), [i](const auto& face) { return face.m_Neighbor == i; }))
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, i);
            }
        }
    }
    // 丸めで閉性や体積保存を失った場合は、不完全な破片を返さない。
    if (std::abs(sum - initial->m_Volume) > 1e-9 * initial->m_Volume)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    return result;
}

GeometryResult<BoundedDiagram3D> ComputeBoundedVoronoi3D(Points sites, const Poly& region, CellSearch3D search)
{
    return ComputePowerDiagram3D(sites, std::vector<double>(sites.size(), 0.0), region, search);
}
}
