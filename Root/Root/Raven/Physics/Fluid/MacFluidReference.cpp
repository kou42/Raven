#include "Raven/Physics/Fluid/MacFluidReference.h"

#include "Raven/Physics/Numerical/AMR/AMRHierarchy.h"
#include "Raven/Physics/Numerical/Interpolation/GridSampling.h"
#include "Raven/Physics/Numerical/Linear/PoissonOperator.h"
#include "Raven/Physics/Numerical/Transport/Scheme/TransportSchemes.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <numeric>

namespace Raven::ph
{
namespace
{
using namespace numerical;
using FaceLayouts = std::array<GridLayout, 3>;

std::optional<FaceLayouts> GetLayouts(const GridGeometry& geometry, const MacBoundary& boundary,
    const MacVelocity& velocity)
{
    const auto x = GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::X);
    const auto y = GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::Y);
    const auto z = GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::Z);
    if (x.has_value() == false || y.has_value() == false || z.has_value() == false)
    {
        return std::nullopt;
    }
    const FaceLayouts layouts{ *x, *y, *z };
    for (std::size_t axis = 0; axis < layouts.size(); ++axis)
    {
        const auto& [lower, upper] = boundary[axis];
        if ((lower.m_Type == MacBoundaryType::Periodic) != (upper.m_Type == MacBoundaryType::Periodic) ||
            velocity[axis].size() != layouts[axis].GetSampleCount() ||
            std::all_of(velocity[axis].begin(), velocity[axis].end(), [](double v) { return std::isfinite(v); }) == false)
        {
            return std::nullopt;
        }
        for (const auto side : { lower, upper })
        {
            if (side.m_Type != MacBoundaryType::Solid && side.m_Type != MacBoundaryType::Periodic &&
                (side.m_Type != MacBoundaryType::FreeSurface || std::isfinite(side.m_PressureImpulse) == false))
            {
                return std::nullopt;
            }
        }
    }
    return layouts;
}

GridIndex Decode(const GridLayout& layout, std::size_t index)
{
    const auto& stride = layout.GetContiguousStrides();
    const auto& extent = layout.GetExtent();
    return { static_cast<std::uint32_t>(index % extent[0]), static_cast<std::uint32_t>(index / stride[1] % extent[1]),
        static_cast<std::uint32_t>(index / stride[2]) };
}

bool IsPeriodic(const MacBoundary& boundary, std::size_t axis)
{
    return boundary[axis].m_Lower.m_Type == MacBoundaryType::Periodic;
}

void EnforceFaces(const GridGeometry& geometry, const FaceLayouts& layouts, const MacBoundary& boundary, MacVelocity& velocity)
{
    for (std::size_t axis = 0; axis < layouts.size(); ++axis)
    {
        const auto& layout = layouts[axis];
        const auto count = geometry.GetExtent()[axis];
        const auto stride = layout.GetContiguousStrides()[axis];
        for (std::size_t i = 0; i < velocity[axis].size(); ++i)
        {
            const auto coordinate = i / stride % layout.GetExtent()[axis];
            if (IsPeriodic(boundary, axis) && coordinate == 0)
            {
                // 周期端の重複面を単一の流束に揃え、セル発散の総和が相殺されるようにする。
                auto& lower = velocity[axis][i];
                auto& upper = velocity[axis][i + count * stride];
                lower = std::midpoint(lower, upper);
                upper = lower;
            }
            if ((coordinate == 0 && boundary[axis].m_Lower.m_Type == MacBoundaryType::Solid) ||
                (coordinate == count && boundary[axis].m_Upper.m_Type == MacBoundaryType::Solid))
            {
                velocity[axis][i] = 0.0;
            }
        }
    }
}

VectorGridView AsViews(const FaceLayouts& layouts, const MacVelocity& velocity)
{
    return { *ScalarGridView::Create(velocity[0], layouts[0]), *ScalarGridView::Create(velocity[1], layouts[1]),
        *ScalarGridView::Create(velocity[2], layouts[2]) };
}

bool HasValidSparseFaces(std::span<const GridIndex> active, std::span<const SparseTileGrid::FaceTileValues> velocity)
{
    std::map<GridIndex, std::size_t> indices;
    for (std::size_t tile = 0; tile < active.size(); ++tile)
    {
        indices.emplace(active[tile], tile);
        for (const auto& values : velocity[tile])
        {
            if (std::ranges::all_of(values, [](double value) { return std::isfinite(value); }) == false)
            {
                return false;
            }
        }
    }
    constexpr std::size_t width = SparseTileGrid::TileWidth;
    constexpr std::size_t faceWidth = width + 1;
    constexpr std::array<GridStrides, 3> strides{{
        { 1, faceWidth, faceWidth * width }, { 1, width, width * faceWidth }, { 1, width, width * width }
    }};
    for (std::size_t tile = 0; tile < active.size(); ++tile)
    {
        for (std::size_t axis = 0; axis < strides.size(); ++axis)
        {
            auto upper = active[tile];
            ++upper[axis];
            const auto found = indices.find(upper);
            if (found == indices.end())
            {
                continue;
            }
            const auto& stride = strides[axis];
            const auto upperFace = width * stride[axis];
            // 正側だけを訪れ、共有面の全サンプルを向かい側の負側面と比較する。
            for (std::size_t second = 0; second < width; ++second)
            {
                for (std::size_t first = 0; first < width; ++first)
                {
                    const auto offset = first * stride[(axis + 1) % 3] + second * stride[(axis + 2) % 3];
                    if (velocity[tile][axis][upperFace + offset] != velocity[found->second][axis][offset])
                    {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

GridIndex SamplingPeriods(const GridGeometry& geometry, const MacBoundary& boundary)
{
    GridIndex periods{};
    for (std::size_t axis = 0; axis < periods.size(); ++axis)
    {
        if (IsPeriodic(boundary, axis))
        {
            periods[axis] = geometry.GetExtent()[axis];
        }
    }
    return periods;
}
} // namespace

std::optional<MacProjection> ProjectMacVelocity(const GridGeometry& geometry, const MacBoundary& boundary,
    const MacVelocity& velocity, const LinearSolveOptions& options, LinearWorkspace& workspace)
{
    const auto layouts = GetLayouts(geometry, boundary, velocity);
    const auto cells = GridLayout::Create(geometry, GridPlacement::CellCentered);
    if (layouts.has_value() == false || cells.has_value() == false)
    {
        return std::nullopt;
    }
    MacProjection result;
    result.m_Velocity = velocity;
    EnforceFaces(geometry, *layouts, boundary, result.m_Velocity);
    const auto views = AsViews(*layouts, result.m_Velocity);
    std::vector<double> source(cells->GetSampleCount());
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        const double divergence = *Divergence(geometry, views, Decode(*cells, i));
        source[i] = -divergence;
        result.m_DivergenceBefore = std::hypot(result.m_DivergenceBefore, divergence);
    }
    GridBoundary pressureBoundary{};
    MacVelocity coefficients;
    bool hasFreeSurface = false;
    const auto pressureCondition = [&](const MacBoundarySide& side) -> GridBoundaryCondition
    {
        if (side.m_Type == MacBoundaryType::FreeSurface)
        {
            hasFreeSurface = true;
            return { GridBoundaryType::Dirichlet, side.m_PressureImpulse };
        }
        return { side.m_Type == MacBoundaryType::Periodic ? GridBoundaryType::Periodic : GridBoundaryType::Neumann, 0.0 };
    };
    for (std::size_t axis = 0; axis < coefficients.size(); ++axis)
    {
        pressureBoundary[axis] = { pressureCondition(boundary[axis].m_Lower), pressureCondition(boundary[axis].m_Upper) };
        coefficients[axis].assign((*layouts)[axis].GetSampleCount(), 1.0);
    }
    // -Laplacian(p) = -div(u)。閉領域では入口の流束が閉じているため、基準セルの圧力を固定する。
    const auto op = PoissonOperator::Create(geometry, AsViews(*layouts, coefficients), pressureBoundary,
        hasFreeSurface ? std::nullopt : std::optional<double>(0.0));
    if (op.has_value() == false)
    {
        return std::nullopt;
    }
    const auto rhs = op->PrepareRhs(source);
    result.m_PressureImpulse.resize(source.size());
    if (rhs.has_value() == false || SolveStatic<LinearMethod::JacobiPreconditionedCG>(*op, *rhs,
        result.m_PressureImpulse, options, workspace).m_Status != LinearStatus::Converged)
    {
        return std::nullopt;
    }
    const auto pressure = *ScalarGridView::Create(result.m_PressureImpulse, *cells);
    for (std::size_t axis = 0; axis < result.m_Velocity.size(); ++axis)
    {
        for (std::size_t i = 0; i < result.m_Velocity[axis].size(); ++i)
        {
            result.m_Velocity[axis][i] -= *Gradient(geometry, pressure, pressureBoundary,
                static_cast<GridAxis>(axis), Decode((*layouts)[axis], i));
        }
    }
    EnforceFaces(geometry, *layouts, boundary, result.m_Velocity);
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        result.m_DivergenceAfter = std::hypot(result.m_DivergenceAfter, *Divergence(geometry, views, Decode(*cells, i)));
    }
    if (std::isfinite(result.m_DivergenceBefore) == false || std::isfinite(result.m_DivergenceAfter) == false)
    {
        return std::nullopt;
    }
    return result;
}

std::optional<SparseMacProjection> ProjectSparseMacVelocity(const SparseTileGrid& grid,
    const GridPosition& spacing, std::span<const SparseTileGrid::FaceTileValues> velocity,
    const LinearSolveOptions& options, LinearWorkspace& workspace)
{
    const auto active = grid.GetActiveTiles();
    if (velocity.size() != active.size() || HasValidSparseFaces(active, velocity) == false)
    {
        return std::nullopt;
    }
    const auto op = SparsePoissonOperator::Create(grid, spacing);
    if (op.has_value() == false)
    {
        return std::nullopt;
    }

    std::vector<SparseTileGrid::TileValues> divergence(active.size());
    if (grid.ApplyDivergence(spacing, velocity, divergence) == false)
    {
        return std::nullopt;
    }

    // A = -Laplacian なので右辺は -div(u)。圧力インパルスの勾配を速度から引く。
    std::vector<double> rhs;
    rhs.reserve(op->GetSize());
    for (const auto& tile : divergence)
    {
        std::ranges::transform(tile, std::back_inserter(rhs), [](double value) { return -value; });
    }
    SparseMacProjection result;
    result.m_DivergenceBefore = LinearNorm(rhs);
    result.m_PressureImpulse.resize(rhs.size());
    if (std::isfinite(result.m_DivergenceBefore) == false ||
        SolveStatic<LinearMethod::JacobiPreconditionedCG>(*op, rhs, result.m_PressureImpulse,
            options, workspace).m_Status != LinearStatus::Converged)
    {
        return std::nullopt;
    }

    // 入力のセル値は輸送するスカラーとして残し、圧力専用のコピーへ解を書き込む。
    auto pressure = grid;
    constexpr auto width = SparseTileGrid::TileWidth;
    std::size_t sample = 0;
    for (const auto& tile : active)
    {
        for (std::uint32_t z = 0; z < width; ++z)
        {
            for (std::uint32_t y = 0; y < width; ++y)
            {
                for (std::uint32_t x = 0; x < width; ++x)
                {
                    if (pressure.Set({ tile[0] * width + x, tile[1] * width + y, tile[2] * width + z },
                        result.m_PressureImpulse[sample++]) == false)
                    {
                        return std::nullopt;
                    }
                }
            }
        }
    }
    result.m_Velocity.resize(active.size());
    if (pressure.ApplyGradient(spacing, result.m_Velocity) == false)
    {
        return std::nullopt;
    }
    for (std::size_t tile = 0; tile < active.size(); ++tile)
    {
        for (std::size_t axis = 0; axis < spacing.size(); ++axis)
        {
            auto& corrected = result.m_Velocity[tile][axis];
            for (std::size_t face = 0; face < corrected.size(); ++face)
            {
                corrected[face] = velocity[tile][axis][face] - corrected[face];
                if (std::isfinite(corrected[face]) == false)
                {
                    return std::nullopt;
                }
            }
        }
    }
    if (grid.ApplyDivergence(spacing, result.m_Velocity, divergence) == false)
    {
        return std::nullopt;
    }
    result.m_DivergenceAfter = 0.0;
    for (const auto& tile : divergence)
    {
        result.m_DivergenceAfter = std::hypot(result.m_DivergenceAfter, LinearNorm(tile));
    }
    return std::isfinite(result.m_DivergenceAfter) ? std::optional(std::move(result)) : std::nullopt;
}

std::optional<MacVelocity> AdvectMacVelocity(const GridGeometry& geometry, const MacBoundary& boundary,
    const MacVelocity& velocity, double dt)
{
    const auto layouts = GetLayouts(geometry, boundary, velocity);
    if (layouts.has_value() == false || std::isfinite(dt) == false || dt < 0.0)
    {
        return std::nullopt;
    }
    auto old = velocity;
    EnforceFaces(geometry, *layouts, boundary, old);
    const auto views = AsViews(*layouts, old);
    const auto periods = SamplingPeriods(geometry, boundary);
    auto result = old;
    for (std::size_t axis = 0; axis < result.size(); ++axis)
    {
        const auto& layout = (*layouts)[axis];
        for (std::size_t i = 0; i < result[axis].size(); ++i)
        {
            const auto index = Decode(layout, i);
            auto position = layout.GetSampleOffset();
            for (std::size_t component = 0; component < position.size(); ++component)
            {
                position[component] += index[component];
            }
            GridPosition velocityAtFace{};
            for (std::size_t component = 0; component < velocityAtFace.size(); ++component)
            {
                const auto sample = SampleGridTrilinear(views[component], position, periods);
                if (sample.has_value() == false)
                {
                    return std::nullopt;
                }
                velocityAtFace[component] = *sample;
            }
            const auto departure = TraceSemiLagrangianDeparture(position, velocityAtFace, geometry.GetSpacing(), dt);
            if (departure.has_value() == false)
            {
                return std::nullopt;
            }
            const auto sample = SampleGridTrilinear(views[axis], *departure, periods);
            if (sample.has_value() == false)
            {
                return std::nullopt;
            }
            result[axis][i] = *sample;
        }
    }
    EnforceFaces(geometry, *layouts, boundary, result);
    return result;
}

bool AdvanceAMRShearDiffusion1D(numerical::AMRHierarchy1D& velocity, double kinematicViscosity, double dt)
{
    // 一様密度の横流れでは法線速度がゼロで、接線成分は動粘性係数による拡散だけで進む。
    return velocity.Advance(kinematicViscosity, dt).has_value();
}

std::optional<MacVelocity> DiffuseMacVelocity(const GridGeometry& geometry, const MacBoundary& boundary,
    const MacVelocity& velocity, double dt, double kinematicViscosity)
{
    const auto layouts = GetLayouts(geometry, boundary, velocity);
    if (layouts.has_value() == false || std::isfinite(dt) == false || dt < 0.0 ||
        std::isfinite(kinematicViscosity) == false || kinematicViscosity < 0.0)
    {
        return std::nullopt;
    }
    GridPosition weights{};
    for (std::size_t axis = 0; axis < weights.size(); ++axis)
    {
        const auto h = geometry.GetSpacing()[axis];
        weights[axis] = (dt * kinematicViscosity / h) / h;
    }
    const double sum = std::accumulate(weights.begin(), weights.end(), 0.0);
    if (std::isfinite(sum) == false || sum > 0.5)
    {
        return std::nullopt;
    }
    auto old = velocity;
    EnforceFaces(geometry, *layouts, boundary, old);
    const auto views = AsViews(*layouts, old);
    const auto periods = SamplingPeriods(geometry, boundary);
    auto result = old;
    for (std::size_t axis = 0; axis < result.size(); ++axis)
    {
        const auto& layout = (*layouts)[axis];
        for (std::size_t i = 0; i < result[axis].size(); ++i)
        {
            const auto index = Decode(layout, i);
            GridPosition center{};
            for (std::size_t d = 0; d < center.size(); ++d)
            {
                center[d] = index[d] + layout.GetSampleOffset()[d];
            }
            // 対称な陽的拡散。周期軸は重複面を除く周期長、外壁は自由すべりの一定外挿を使う。
            double value = (1.0 - 2.0 * sum) * old[axis][i];
            for (std::size_t d = 0; d < center.size(); ++d)
            {
                auto low = center;
                auto high = center;
                --low[d];
                ++high[d];
                const auto lower = SampleGridTrilinear(views[axis], low, periods);
                const auto upper = SampleGridTrilinear(views[axis], high, periods);
                if (lower.has_value() == false || upper.has_value() == false)
                {
                    return std::nullopt;
                }
                value += weights[d] * *lower;
                value += weights[d] * *upper;
            }
            if (std::isfinite(value) == false)
            {
                return std::nullopt;
            }
            result[axis][i] = value;
        }
    }
    EnforceFaces(geometry, *layouts, boundary, result);
    return result;
}

} // namespace Raven::ph
