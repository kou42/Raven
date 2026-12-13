#include "Raven/Geometry/Advanced/AdvancedGeometry.h"
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Math/Geometry/SimplexGeometry.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <iterator>

namespace Raven::geometry
{
namespace
{
using Id = std::uint32_t;
using Key = std::vector<Id>;
using V = math::DVec3;
constexpr auto invalid = GeometryStatus::InvalidArgument;
constexpr double infinity = std::numeric_limits<double>::infinity();
Key Facet(Key key, size_t i)
{
    key.erase(key.begin() + i);
    return key;
}
bool Earlier(const FilteredSimplex& a, const FilteredSimplex& b)
{
    if (a.m_Birth != b.m_Birth)
    {
        return a.m_Birth < b.m_Birth;
    }
    if (a.m_Vertices.size() != b.m_Vertices.size())
    {
        return a.m_Vertices.size() < b.m_Vertices.size();
    }
    return a.m_Vertices < b.m_Vertices;
}
}
GeometryResult<AlphaShape> BuildAlphaShape(std::span<const V> input)
{
    auto volume = BuildDelaunay3D(input);
    if (volume.HasValue() == false)
    {
        return MakeGeometryError(volume.GetError());
    }
    AlphaShape out;
    out.m_InputToVertex = std::move(volume->m_InputToVertex);
    out.m_DuplicateCount = volume->m_DuplicateCount;
    out.m_Completeness = volume->m_Completeness;
    out.m_Points = std::move(volume->m_Mesh.m_Points);
    const auto& p = out.m_Points;
    std::array<std::map<Key, double>, 5> levels;
    for (auto t : volume->m_Mesh.m_Cells)
    {
        std::sort(t.begin(), t.end());
        levels[4].emplace(Key(t.begin(), t.end()), infinity);
    }
    // 空の最小外接球を持たない面・辺は、最初に出現する上位単体から時刻を継承する。
    // 四面体だけで閾値を切ると孤立した辺や面の寿命が失われる。
    for (int size = 4; size >= 1; --size)
    {
        for (auto& [key, birth] : levels[size])
        {
            V center = p[key[0]];
            double radius = 0;
            if (size >= 3)
            {
                auto sphere = size == 4 ? math::geometry::TetrahedronCircumsphere(p[key[0]], p[key[1]], p[key[2]], p[key[3]])
                                        : math::geometry::TriangleCircumcircle(p[key[0]], p[key[1]], p[key[2]]);
                if (sphere.has_value() == false)
                {
                    return MakeGeometryError(GeometryStatus::DegenerateElement);
                }
                center = sphere->m_Center;
                radius = sphere->m_Radius;
            }
            else if (size == 2)
            {
                center = (p[key[0]] + p[key[1]]) * 0.5;
                radius = (center - p[key[0]]).Length();
            }
            bool empty = true;
            if (size == 2 || size == 3)
            {
                for (Id i = 0; i < p.size(); ++i)
                {
                    if (std::find(key.begin(), key.end(), i) == key.end() &&
                        (p[i] - center).Length() < radius * (1 - 64 * std::numeric_limits<double>::epsilon()))
                    {
                        empty = false;
                        break;
                    }
                }
            }
            if (empty)
            {
                birth = std::min(birth, radius);
            }
            if (std::isfinite(birth) == false)
            {
                return MakeGeometryError(invalid);
            }
            out.m_Filtration.push_back({key, birth});
            if (size > 1)
            {
                for (int i = 0; i < size; ++i)
                {
                    auto [it, added] = levels[size - 1].try_emplace(Facet(key, i), birth);
                    if (added == false)
                    {
                        it->second = std::min(it->second, birth);
                    }
                }
            }
        }
    }
    std::sort(out.m_Filtration.begin(), out.m_Filtration.end(), Earlier);
    return out;
}
GeometryResult<std::vector<TetFace>> AlphaBoundary(const AlphaShape& shape, double radius)
{
    if (std::isnan(radius) || radius < 0)
    {
        return MakeGeometryError(invalid);
    }
    std::map<TetFace, std::vector<Id>> incident;
    const auto& p = shape.m_Points;
    for (auto& s : shape.m_Filtration)
    {
        auto& v = s.m_Vertices;
        if (v.empty() || v.size() > 4 || v.back() >= p.size() || std::is_sorted(v.begin(), v.end()) == false ||
            std::adjacent_find(v.begin(), v.end()) != v.end())
        {
            return MakeGeometryError(invalid);
        }
        if (s.m_Birth > radius)
        {
            continue;
        }
        if (v.size() == 3)
        {
            incident.try_emplace(TetFace{v[0], v[1], v[2]});
        }
        if (v.size() == 4)
        {
            for (int j = 0; j < 4; ++j)
            {
                auto f = Facet(v, j);
                incident[{f[0], f[1], f[2]}].push_back(v[j]);
            }
        }
    }
    std::vector<TetFace> result;
    for (auto& [face, opposite] : incident)
    {
        if (opposite.size() > 2)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity);
        }
        if (opposite.size() == 2)
        {
            continue;
        }
        auto f = face;
        if (opposite.size() == 1 && ExactOrient3D(p[f[0]], p[f[1]], p[f[2]], p[opposite.front()]) > 0)
        {
            std::swap(f[0], f[1]);
        }
        result.push_back(f);
    }
    return result;
}
GeometryResult<Homology> ComputeHomology(std::span<const FilteredSimplex> input, double radius)
{
    if (std::isnan(radius) || radius < 0 || input.size() >= UINT32_MAX)
    {
        return MakeGeometryError(invalid);
    }
    Homology out;
    for (auto s : input)
    {
        auto& key = s.m_Vertices;
        std::sort(key.begin(), key.end());
        if (key.empty() || key.size() > 4 || std::adjacent_find(key.begin(), key.end()) != key.end() ||
            std::isfinite(s.m_Birth) == false || s.m_Birth < 0)
        {
            return MakeGeometryError(invalid);
        }
        if (s.m_Birth <= radius)
        {
            out.m_Order.push_back(std::move(s));
        }
    }
    std::sort(out.m_Order.begin(), out.m_Order.end(), Earlier);
    std::map<Key, Id> ids;
    auto n = out.m_Order.size();
    std::vector<Key> reduced(n);
    std::vector<Id> owner(n, UINT32_MAX);
    for (Id i = 0; i < n; ++i)
    {
        auto& v = out.m_Order[i].m_Vertices;
        if (ids.emplace(v, i).second == false)
        {
            return MakeGeometryError(GeometryStatus::DuplicateElement, i);
        }
        Key column;
        if (v.size() > 1)
        {
            for (size_t j = 0; j < v.size(); ++j)
            {
                auto it = ids.find(Facet(v, j));
                if (it == ids.end())
                {
                    return MakeGeometryError(GeometryStatus::BrokenConnectivity, i);
                }
                column.push_back(it->second);
            }
        }
        std::sort(column.begin(), column.end());
        out.m_Boundary.push_back(column);
        // 同じ最大行を持つ列を F2 上で加算する。元の境界行列は診断用に保持する。
        while (column.empty() == false && owner[column.back()] != UINT32_MAX)
        {
            auto& other = reduced[owner[column.back()]];
            Key next;
            std::set_symmetric_difference(column.begin(), column.end(), other.begin(), other.end(), std::back_inserter(next));
            column = std::move(next);
        }
        if (column.empty() == false)
        {
            owner[column.back()] = i;
        }
        reduced[i] = std::move(column);
    }
    for (Id i = 0; i < n; ++i)
    {
        if (reduced[i].empty() == false)
        {
            continue;
        }
        auto& s = out.m_Order[i];
        auto d = static_cast<unsigned>(s.m_Vertices.size() - 1);
        auto death = owner[i] == UINT32_MAX ? infinity : out.m_Order[owner[i]].m_Birth;
        if (death == infinity)
        {
            ++out.m_Betti[d];
        }
        if (death > s.m_Birth)
        {
            out.m_Intervals.push_back({d, s.m_Birth, death});
        }
    }
    return out;
}
GeometryResult<TransportResult> SolveTransport2D(std::span<const math::DVec2> sites, std::span<const math::DVec2> region,
                                                 std::span<const double> targets, double tolerance, size_t limit)
{
    const auto n = sites.size();
    if (n == 0 || n != targets.size() || std::isfinite(tolerance) == false || tolerance <= 0)
    {
        return MakeGeometryError(invalid);
    }
    double total = 0;
    for (double mass : targets)
    {
        if (std::isfinite(mass) == false || mass <= 0)
        {
            return MakeGeometryError(invalid);
        }
        total += mass;
    }
    TransportResult result;
    result.m_Weights.resize(n);
    auto initial = ComputeBoundedPowerDiagramBruteForce2D<double>(sites, result.m_Weights, region);
    if (initial.HasValue() == false)
    {
        return MakeGeometryError(initial.GetError());
    }
    result.m_Diagram = std::move(*initial);
    auto area = result.m_Diagram.m_RegionArea;
    if (std::isfinite(total) == false || std::abs(total - area) > 1e-10 * area)
    {
        return MakeGeometryError(invalid);
    }
    auto residual = [&](const BoundedVoronoi2D& diagram) {
        double error = 0;
        for (size_t i = 0; i < n; ++i)
        {
            error = std::max(error, std::abs(diagram.m_Cells[i].m_Area - targets[i]));
        }
        return error;
    };
    auto empty = [](const BoundedVoronoi2D& diagram) {
        return std::any_of(diagram.m_Cells.begin(), diagram.m_Cells.end(), [](auto& c) { return c.m_IsEmpty || c.m_Area <= 0; });
    };
    result.m_MaxResidual = residual(result.m_Diagram);
    if (empty(result.m_Diagram))
    {
        result.m_Stop = TransportStop::EmptyCell;
        return result;
    }
    while (result.m_MaxResidual > tolerance && result.m_Iterations < limit)
    {
        auto gradient = ComputePowerCellAreaGradient2D(result.m_Diagram, sites);
        if (gradient.HasValue() == false)
        {
            return MakeGeometryError(gradient.GetError());
        }
        // 面積微分は定数方向を核に持つ。第 0 行・列を同時に固定して対称性を維持する。
        using Sparse = math::SparseMatrix<double>;
        std::vector<Sparse::Entry> entries{{0, 0, 1}};
        std::vector<double> rhs(n);
        std::vector<double> direction(n);
        auto diagonal = gradient->m_Diagonal;
        diagonal[0] = 1;
        for (size_t i = 1; i < n; ++i)
        {
            entries.push_back({i, i, diagonal[i]});
            rhs[i] = targets[i] - result.m_Diagram.m_Cells[i].m_Area;
        }
        for (auto e : gradient->m_OffDiagonal)
        {
            if (e.m_Site != 0 && e.m_Neighbor != 0)
            {
                entries.push_back({e.m_Site, e.m_Neighbor, e.m_Derivative});
            }
        }
        auto matrix = Sparse::FromCOO(n, n, entries);
        auto pre = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
        math::IterativeSolveOptions<double> options;
        options.m_Tolerance = 1e-10;
        if (matrix.has_value() == false || pre.has_value() == false ||
            math::SolveMatrixFreePCG<double>(*matrix, rhs, direction, *pre, options).m_Status != math::MatrixFreeStatus::Converged)
        {
            result.m_Stop = TransportStop::Stalled;
            return result;
        }
        // 空セルを作ると次のヤコビ行列が特異になる。全セル正かつ残差が減る候補のみ採用する。
        bool accepted = false;
        double step = 1;
        for (int trial = 0; trial < 32; ++trial)
        {
            auto weights = result.m_Weights;
            for (size_t i = 1; i < n; ++i)
            {
                weights[i] += step * direction[i];
            }
            auto next = ComputeBoundedPowerDiagramBruteForce2D<double>(sites, weights, region);
            if (next.HasValue() && empty(*next) == false && residual(*next) < result.m_MaxResidual)
            {
                result.m_Weights = std::move(weights);
                result.m_MaxResidual = residual(*next);
                result.m_Diagram = std::move(*next);
                ++result.m_Iterations;
                accepted = true;
                break;
            }
            step *= 0.5;
        }
        if (accepted == false)
        {
            result.m_Stop = TransportStop::Stalled;
            return result;
        }
    }
    if (result.m_MaxResidual <= tolerance)
    {
        result.m_Stop = TransportStop::Converged;
    }
    return result;
}
}
