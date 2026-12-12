#include "Raven/Geometry/Sampling/Sampling.h"
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Voronoi/BoundedVoronoi2D.h"
#include "Raven/Math/Sampling/PoissonDisk.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <numbers>

namespace Raven::geometry
{
namespace
{
using math::DVec2;
using math::DVec3;
using Sites = std::span<const DVec2>;
using Field = std::vector<DVec2>;

struct Grid
{
    std::array<std::size_t, 3> m_Size{1, 1, 1};
    std::size_t m_Count = 1;
    double m_CellWidth = 0;
};

GeometryResult<Grid> MakeGrid(std::span<const double> extent, const PoissonOptions& options)
{
    const double radius = options.m_MinDistance;
    if (options.m_Attempts == 0 || std::isfinite(radius) == false || radius <= 0 || std::isnormal(radius * radius) == false ||
        std::isfinite(4 * radius * radius) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    Grid grid;
    grid.m_CellWidth = radius / (extent.size() == 2 ? math::Sqrt2V<double> : std::sqrt(3.0));
    // 各軸を整数化する前に積の上限を確認し、巨大な 3D 配列の桁あふれを防ぐ。
    const auto limit = std::min(options.m_MaxGridCells, std::vector<std::size_t>().max_size());
    for (std::size_t i = 0; i < extent.size(); ++i)
    {
        if (std::isfinite(extent[i]) == false || extent[i] <= 0)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, i);
        }
        const double cells = std::ceil(extent[i] / grid.m_CellWidth);
        if (cells < 1 || cells > static_cast<double>(limit / grid.m_Count) ||
            static_cast<std::size_t>(cells) > limit / grid.m_Count)
        {
            return MakeGeometryError(GeometryStatus::CapacityExceeded, i);
        }
        grid.m_Size[i] = static_cast<std::size_t>(cells);
        grid.m_Count *= grid.m_Size[i];
    }
    return grid;
}
}

GeometryResult<PoissonSamples2D> SamplePoissonDisk2D(const DVec2& extent, const PoissonOptions& options,
                                                     const std::function<bool(const DVec2&)>& contains)
{
    auto grid = MakeGrid(std::array{extent[0], extent[1]}, options);
    if (grid.HasValue() == false)
    {
        return MakeGeometryError(grid.GetError());
    }
    math::Pcg32 engine(options.m_Seed);
    const auto points =
        math::PoissonDiskSample2D(engine, extent[0], extent[1], options.m_MinDistance, options.m_Attempts, options.m_MaxGridCells);
    PoissonSamples2D result;
    result.m_GridCells = grid->m_Count;
    for (const auto& p : points)
    {
        const DVec2 sample{p[0], p[1]};
        if (contains == nullptr || contains(sample))
        {
            result.m_Points.push_back(sample);
        }
    }
    return result;
}

GeometryResult<PoissonSamples3D> SamplePoissonDisk3D(const DVec3& extent, const PoissonOptions& options,
                                                     const std::function<bool(const DVec3&)>& contains)
{
    auto grid = MakeGrid(std::array{extent[0], extent[1], extent[2]}, options);
    if (grid.HasValue() == false)
    {
        return MakeGeometryError(grid.GetError());
    }
    PoissonSamples3D result;
    result.m_GridCells = grid->m_Count;
    auto& points = result.m_Points;
    const auto& size = grid->m_Size;
    const auto empty = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> cells(grid->m_Count, empty);
    std::vector<std::size_t> active;
    math::Pcg32 engine(options.m_Seed);
    auto unit = [&]() { return math::Random01<double>(engine); };
    auto index = [&](std::size_t x, std::size_t y, std::size_t z) { return (z * size[1] + y) * size[0] + x; };
    const double r = options.m_MinDistance;
    auto insert = [&](const DVec3& p) {
        std::array<std::size_t, 3> cell{};
        std::array<std::size_t, 3> first{};
        for (std::size_t i = 0; i < 3; ++i)
        {
            if (p[i] < 0 || p[i] >= extent[i])
            {
                return false;
            }
            cell[i] = std::min(size[i] - 1, static_cast<std::size_t>(p[i] / grid->m_CellWidth));
            first[i] = cell[i] < 2 ? 0 : cell[i] - 2;
        }
        // 一辺 r/√3 なら同じセルに 2 点は入らず、3 セル離れた点は必ず距離 r 以上。
        for (auto z = first[2]; z < size[2] && z <= cell[2] + 2; ++z)
        {
            for (auto y = first[1]; y < size[1] && y <= cell[1] + 2; ++y)
            {
                for (auto x = first[0]; x < size[0] && x <= cell[0] + 2; ++x)
                {
                    const auto j = cells[index(x, y, z)];
                    if (j != empty)
                    {
                        const auto d = p - points[j];
                        if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < r * r)
                        {
                            return false;
                        }
                    }
                }
            }
        }
        cells[index(cell[0], cell[1], cell[2])] = points.size();
        active.push_back(points.size());
        points.push_back(p);
        return true;
    };
    insert(DVec3{unit() * extent[0], unit() * extent[1], unit() * extent[2]});
    while (active.empty() == false)
    {
        const auto slot = math::RandomRangeInt<std::size_t>(engine, 0, active.size() - 1);
        const auto origin = points[active[slot]];
        bool placed = false;
        for (std::size_t attempt = 0; attempt < options.m_Attempts; ++attempt)
        {
            // 球殻の体積に比例する半径分布と球面上一様の方向を独立に選ぶ。
            const double distance = r * std::cbrt(1 + 7 * unit());
            const double z = 2 * unit() - 1;
            const double angle = 2 * std::numbers::pi * unit();
            const double xy = std::sqrt(1 - z * z);
            if (insert(origin + DVec3{xy * std::cos(angle), xy * std::sin(angle), z} * distance))
            {
                placed = true;
                break;
            }
        }
        if (placed == false)
        {
            active[slot] = active.back();
            active.pop_back();
        }
    }
    if (contains != nullptr)
    {
        std::erase_if(points, [&](const DVec3& p) { return contains(p) == false; });
    }
    return result;
}

GeometryResult<CvtEvaluation> EvaluateCvt2D(Sites sites, Sites region, const Density2D& density)
{
    if (sites.empty())
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    auto base = BuildDelaunayTriangulation2D<double>(sites);
    if (base.HasValue() == false)
    {
        return MakeGeometryError(base.GetError());
    }
    if (base->m_DuplicateCount != 0)
    {
        return MakeGeometryError(GeometryStatus::DuplicateElement);
    }
    auto diagram = ComputeBoundedVoronoi2D(base->m_Triangulation, region);
    if (diagram.HasValue() == false)
    {
        return MakeGeometryError(diagram.GetError());
    }
    CvtEvaluation result;
    result.m_Centroids.assign(sites.begin(), sites.end());
    result.m_Gradient.resize(sites.size(), DVec2{0, 0});
    result.m_Mass.resize(sites.size());
    for (std::size_t i = 0; i < sites.size(); ++i)
    {
        const auto& cell = diagram->m_Cells[base->m_InputToVertex[i].m_Value];
        if (cell.m_IsEmpty)
        {
            continue;
        }
        const auto& poly = cell.m_Polygon;
        auto& mass = result.m_Mass[i];
        DVec2 moment{0, 0};
        for (std::size_t j = 2; j < poly.size(); ++j)
        {
            const auto u = poly[j - 1] - poly[0];
            const auto v = poly[j] - poly[0];
            const double area = std::abs(u[0] * v[1] - u[1] * v[0]) * 0.5;
            if (area == 0)
            {
                continue;
            }
            // 扇形分割した各三角形で重心座標 (1-2a,a,a) の巡回置換を積分する。
            // 一様なら 2 次、密度指定時は 4 次まで厳密な対称求積則。一次モーメントは site 相対で蓄積する。
            auto integrate = [&](double a, double weight) {
                for (int k = 0; k < 3; ++k)
                {
                    const auto x = poly[0] + u * (k == 1 ? 1 - 2 * a : a) + v * (k == 2 ? 1 - 2 * a : a);
                    const double rho = density == nullptr ? 1.0 : density(x);
                    if (std::isfinite(rho) == false || rho <= 0)
                    {
                        return false;
                    }
                    const double dm = weight * area * rho;
                    const auto delta = x - sites[i];
                    mass += dm;
                    moment = moment + delta * dm;
                    result.m_Energy += dm * (delta[0] * delta[0] + delta[1] * delta[1]);
                }
                return true;
            };
            const bool valid = density == nullptr ? integrate(1.0 / 6, 1.0 / 3)
                                                  : integrate(0.445948490915965, 0.223381589678011) &&
                                                        integrate(0.091576213509771, 0.109951743655322);
            if (valid == false)
            {
                return MakeGeometryError(GeometryStatus::InvalidArgument, i);
            }
        }
        if (std::isfinite(result.m_Energy) == false || std::isfinite(mass) == false || mass <= 0)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, i);
        }
        // 隣接セルで共有する境界の移動項は、境界両側で距離が等しいため相殺される。
        result.m_Centroids[i] = density == nullptr ? cell.m_Centroid : sites[i] + moment * (1 / mass);
        result.m_Gradient[i] = moment * (-2.0);
        for (int axis = 0; axis < 2; ++axis)
        {
            if (std::isfinite(result.m_Centroids[i][axis]) == false || std::isfinite(result.m_Gradient[i][axis]) == false)
            {
                return MakeGeometryError(GeometryStatus::DegenerateElement, i);
            }
        }
    }
    return result;
}

namespace
{
double Inner(Sites a, Sites b)
{
    double sum = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        sum += a[i][0] * b[i][0] + a[i][1] * b[i][1];
    }
    return sum;
}

void AddScaled(Field& a, Sites b, double factor)
{
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        a[i] = a[i] + b[i] * factor;
    }
}

struct Correction
{
    Field m_Step;
    Field m_GradientChange;
    double m_Rho = 0;
    double m_Alpha = 0;
};

// Math::LBFGS の固定長 DenseVector に対し、ここでは実行時の site 数で二重ループ再帰を行う。
// セルの再構築を伴うため、エネルギーと勾配は同じ評価結果を共有する。
Field Descent(const Field& gradient, std::deque<Correction>& history)
{
    Field q = gradient;
    for (auto it = history.rbegin(); it != history.rend(); ++it)
    {
        it->m_Alpha = it->m_Rho * Inner(it->m_Step, q);
        AddScaled(q, it->m_GradientChange, -it->m_Alpha);
    }
    if (history.empty() == false)
    {
        const auto& last = history.back();
        const double gamma = 1.0 / (last.m_Rho * Inner(last.m_GradientChange, last.m_GradientChange));
        for (auto& x : q)
        {
            x = x * gamma;
        }
    }
    for (const auto& h : history)
    {
        AddScaled(q, h.m_Step, h.m_Alpha - h.m_Rho * Inner(h.m_GradientChange, q));
    }
    for (auto& x : q)
    {
        x = -x;
    }
    return q;
}

bool Inside(const DVec2& x, Sites region)
{
    if (std::isfinite(x[0]) == false || std::isfinite(x[1]) == false)
    {
        return false;
    }
    for (std::size_t i = 0; i < region.size(); ++i)
    {
        if (ExactOrient2D(region[i], region[(i + 1) % region.size()], x) < 0)
        {
            return false;
        }
    }
    return true;
}
}

GeometryResult<CvtResult> OptimizeCvt2D(Sites sites, Sites region, const CvtOptions& options)
{
    if ((options.m_Fixed.empty() == false && options.m_Fixed.size() != sites.size()) ||
        std::isfinite(options.m_GradientTolerance) == false || options.m_GradientTolerance < 0)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    auto current = EvaluateCvt2D(sites, region, options.m_Density);
    if (current.HasValue() == false)
    {
        return MakeGeometryError(current.GetError());
    }
    auto fixed = [&](std::size_t i) { return options.m_Fixed.empty() == false && options.m_Fixed[i] != 0; };
    for (std::size_t i = 0; i < sites.size(); ++i)
    {
        if (Inside(sites[i], region) == false)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, i);
        }
        if (fixed(i))
        {
            current->m_Gradient[i] = DVec2{0, 0};
        }
    }
    CvtResult result;
    result.m_Sites.assign(sites.begin(), sites.end());
    result.m_Energies.push_back(current->m_Energy);
    std::deque<Correction> history;
    const bool useHistory = options.m_Method == CvtMethod::LBFGS;
    constexpr std::size_t historyLimit = 8;
    constexpr std::size_t searchLimit = 32;
    constexpr double armijo = 1e-4;
    for (std::size_t iteration = 0;; ++iteration)
    {
        const auto& gradient = current->m_Gradient;
        if (std::sqrt(Inner(gradient, gradient)) <= options.m_GradientTolerance)
        {
            result.m_Stop = CvtStop::Converged;
            return result;
        }
        if (iteration == options.m_MaxIterations)
        {
            return result;
        }
        Field direction = useHistory ? Descent(gradient, history) : current->m_Centroids;
        if (useHistory == false)
        {
            AddScaled(direction, result.m_Sites, -1);
        }
        for (std::size_t i = 0; i < sites.size(); ++i)
        {
            if (fixed(i) || current->m_Mass[i] == 0)
            {
                direction[i] = DVec2{0, 0};
            }
        }
        const double slope = Inner(gradient, direction);
        bool accepted = false;
        double step = 1;
        for (std::size_t trial = 0; trial < searchLimit && slope < 0; ++trial, step *= 0.5)
        {
            auto candidate = result.m_Sites;
            AddScaled(candidate, direction, step);
            if (std::any_of(candidate.begin(), candidate.end(), [&](const DVec2& x) { return Inside(x, region) == false; }))
            {
                continue;
            }
            auto next = EvaluateCvt2D(candidate, region, options.m_Density);
            if (next.HasValue() == false)
            {
                if (next.GetError().m_Status == GeometryStatus::DuplicateElement)
                {
                    continue;
                }
                return MakeGeometryError(next.GetError());
            }
            if (next->m_Energy > current->m_Energy + armijo * step * slope || next->m_Energy >= current->m_Energy)
            {
                continue;
            }
            for (std::size_t i = 0; i < sites.size(); ++i)
            {
                if (fixed(i))
                {
                    next->m_Gradient[i] = DVec2{0, 0};
                }
            }
            if (useHistory)
            {
                Correction h{candidate, next->m_Gradient};
                AddScaled(h.m_Step, result.m_Sites, -1);
                AddScaled(h.m_GradientChange, gradient, -1);
                const double sy = Inner(h.m_Step, h.m_GradientChange);
                // 正の曲率を確認できない履歴は逆ヘッセ行列の正定値性を損なうので捨てる。
                if (sy > std::numeric_limits<double>::min() && std::isfinite(sy))
                {
                    h.m_Rho = 1 / sy;
                    if (history.size() == historyLimit)
                    {
                        history.pop_front();
                    }
                    history.push_back(std::move(h));
                }
            }
            result.m_Sites = std::move(candidate);
            result.m_Energies.push_back(next->m_Energy);
            current = std::move(next);
            accepted = true;
            break;
        }
        if (accepted == false)
        {
            result.m_Stop = CvtStop::LineSearchFailed;
            return result;
        }
    }
}
}
