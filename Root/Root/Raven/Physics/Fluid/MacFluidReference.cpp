#include "Raven/Physics/Fluid/MacFluidReference.h"

#include "Raven/Physics/Numerical/Linear/PoissonOperator.h"

#include <algorithm>
#include <cmath>
#include <limits>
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

double Sample(const GridGeometry& geometry, const GridLayout& layout, const MacBoundary& boundary,
    const std::vector<double>& values, GridPosition position)
{
    GridIndex low{};
    GridIndex high{};
    GridPosition fraction{};
    for (std::size_t axis = 0; axis < low.size(); ++axis)
    {
        double coordinate = position[axis] - layout.GetSampleOffset()[axis];
        const auto count = geometry.GetExtent()[axis];
        const bool periodic = IsPeriodic(boundary, axis);
        if (periodic)
        {
            coordinate = std::fmod(coordinate, static_cast<double>(count));
            if (coordinate < 0.0)
            {
                coordinate += count;
            }
            if (coordinate >= count)
            {
                coordinate = 0.0;
            }
        }
        else
        {
            coordinate = std::clamp(coordinate, 0.0, static_cast<double>(layout.GetExtent()[axis] - 1));
        }
        low[axis] = static_cast<std::uint32_t>(coordinate);
        high[axis] = periodic ? (low[axis] + 1) % count : std::min(low[axis] + 1, layout.GetExtent()[axis] - 1);
        fraction[axis] = coordinate - low[axis];
    }
    const auto at = [&](std::uint32_t y, std::uint32_t z)
    {
        return std::lerp(values[*layout.FindIndex({ low[0], y, z })],
            values[*layout.FindIndex({ high[0], y, z })], fraction[0]);
    };
    return std::lerp(std::lerp(at(low[1], low[2]), at(high[1], low[2]), fraction[1]),
        std::lerp(at(low[1], high[2]), at(high[1], high[2]), fraction[1]), fraction[2]);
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
    if (rhs.has_value() == false || Solve(*op, LinearMethod::JacobiPreconditionedCG, *rhs,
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
            auto departure = position;
            for (std::size_t component = 0; component < departure.size(); ++component)
            {
                departure[component] -= dt * Sample(geometry, (*layouts)[component], boundary, old[component], position) /
                    geometry.GetSpacing()[component];
                if (std::isfinite(departure[component]) == false)
                {
                    return std::nullopt;
                }
            }
            result[axis][i] = Sample(geometry, layout, boundary, old[axis], departure);
        }
    }
    EnforceFaces(geometry, *layouts, boundary, result);
    return result;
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
                value += weights[d] * Sample(geometry, layout, boundary, old[axis], low);
                value += weights[d] * Sample(geometry, layout, boundary, old[axis], high);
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
