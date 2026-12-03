#include "Raven/Physics/Electromagnetism/YeeFDTD.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Raven::ph
{
namespace
{
using namespace numerical;

GridIndex Decode(const GridLayout& layout, std::size_t row)
{
    const auto& extent = layout.GetExtent();
    const auto& stride = layout.GetContiguousStrides();
    return { static_cast<std::uint32_t>(row % extent[0]), static_cast<std::uint32_t>(row / stride[1] % extent[1]),
        static_cast<std::uint32_t>(row / stride[2]) };
}

std::optional<std::array<GridLayout, 3>> MakeLayouts(const GridGeometry& geometry, GridPlacement placement)
{
    const auto x = GridLayout::Create(geometry, placement, GridAxis::X);
    const auto y = GridLayout::Create(geometry, placement, GridAxis::Y);
    const auto z = GridLayout::Create(geometry, placement, GridAxis::Z);
    if (x.has_value() == false || y.has_value() == false || z.has_value() == false)
    {
        return std::nullopt;
    }
    return std::array{ *x, *y, *z };
}

VectorGridView Views(const std::array<GridLayout, 3>& layouts, const YeeField& field)
{
    return { *ScalarGridView::Create(field[0], layouts[0]), *ScalarGridView::Create(field[1], layouts[1]),
        *ScalarGridView::Create(field[2], layouts[2]) };
}
}

YeeFDTD::YeeFDTD(GridGeometry geometry, YeeMedium medium, YeeBoundarySettings boundary, Layouts edges, Layouts faces,
    double maximumTimeStep, YeeField electric, YeeField magnetic)
    : m_Geometry(geometry), m_Medium(medium), m_Boundary(boundary), m_Edges(edges), m_Faces(faces),
      m_MaximumTimeStep(maximumTimeStep), m_Electric(std::move(electric)), m_Magnetic(std::move(magnetic))
{
}

std::optional<YeeFDTD> YeeFDTD::Create(const GridGeometry& geometry, YeeMedium medium, YeeBoundarySettings boundary,
    YeeField electric, YeeField magnetic)
{
    const auto edges = MakeLayouts(geometry, GridPlacement::EdgeCentered);
    const auto faces = MakeLayouts(geometry, GridPlacement::FaceCentered);
    if (edges.has_value() == false || faces.has_value() == false ||
        std::isfinite(medium.m_Permittivity) == false || medium.m_Permittivity <= 0.0 ||
        std::isfinite(medium.m_Permeability) == false || medium.m_Permeability <= 0.0)
    {
        return std::nullopt;
    }
    double inverseWidthNorm = 0.0;
    for (std::size_t axis = 0; axis < electric.size(); ++axis)
    {
        const auto extent = geometry.GetExtent()[axis];
        const auto type = boundary.m_Axes[axis];
        if (type != YeeBoundary::Periodic && type != YeeBoundary::PerfectConductor && type != YeeBoundary::Absorbing)
        {
            return std::nullopt;
        }
        if (extent > 1)
        {
            inverseWidthNorm = std::hypot(inverseWidthNorm, 1.0 / geometry.GetSpacing()[axis]);
            if (type == YeeBoundary::Absorbing && (boundary.m_AbsorbingCells == 0 ||
                boundary.m_AbsorbingCells > (extent - 1) / 2 || std::isfinite(boundary.m_MaxDampingPerSecond) == false ||
                boundary.m_MaxDampingPerSecond <= 0.0))
            {
                return std::nullopt;
            }
        }
        if (electric[axis].size() != (*edges)[axis].GetSampleCount() ||
            magnetic[axis].size() != (*faces)[axis].GetSampleCount() ||
            std::all_of(electric[axis].begin(), electric[axis].end(), [](double v) { return std::isfinite(v); }) == false ||
            std::all_of(magnetic[axis].begin(), magnetic[axis].end(), [](double v) { return std::isfinite(v); }) == false)
        {
            return std::nullopt;
        }
    }
    const double waveSpeed = (1.0 / std::sqrt(medium.m_Permittivity)) / std::sqrt(medium.m_Permeability);
    const double maximumTimeStep = 1.0 / (waveSpeed * inverseWidthNorm);
    if (std::isfinite(maximumTimeStep) == false || maximumTimeStep <= 0.0)
    {
        return std::nullopt;
    }
    YeeFDTD solver(geometry, medium, boundary, *edges, *faces, maximumTimeStep, std::move(electric), std::move(magnetic));
    solver.NormalizeBoundaries(solver.m_Electric, solver.m_Edges, true);
    solver.NormalizeBoundaries(solver.m_Magnetic, solver.m_Faces, false);
    return solver;
}

double YeeFDTD::GetMaximumTimeStep() const { return m_MaximumTimeStep; }
double YeeFDTD::GetTime() const { return m_Time; }
const YeeField& YeeFDTD::GetElectric() const { return m_Electric; }
const YeeField& YeeFDTD::GetMagnetic() const { return m_Magnetic; }

bool YeeFDTD::IsPeriodic(std::size_t axis) const
{
    return m_Geometry.GetExtent()[axis] == 1 || m_Boundary.m_Axes[axis] == YeeBoundary::Periodic;
}

bool YeeFDTD::IsFixed(std::size_t axis, GridIndex index, bool isElectric) const
{
    for (std::size_t d = 0; d < index.size(); ++d)
    {
        if (IsPeriodic(d) == false && (isElectric ? d != axis : d == axis) &&
            (index[d] == 0 || index[d] == m_Geometry.GetExtent()[d]))
        {
            return true;
        }
    }
    return false;
}

void YeeFDTD::NormalizeBoundaries(YeeField& field, const Layouts& layouts, bool isElectric) const
{
    for (std::size_t axis = 0; axis < field.size(); ++axis)
    {
        const auto& layout = layouts[axis];
        for (std::size_t row = 0; row < field[axis].size(); ++row)
        {
            auto index = Decode(layout, row);
            if (IsFixed(axis, index, isElectric))
            {
                field[axis][row] = 0.0;
                continue;
            }
            bool isDuplicate = false;
            for (std::size_t d = 0; d < index.size(); ++d)
            {
                if (IsPeriodic(d) && index[d] == m_Geometry.GetExtent()[d])
                {
                    index[d] = 0;
                    isDuplicate = true;
                }
            }
            if (isDuplicate)
            {
                field[axis][row] = field[axis][*layout.FindIndex(index)];
            }
        }
    }
}

double YeeFDTD::Damping(const GridLayout& layout, GridIndex index, double dt) const
{
    double exponent = 0.0;
    for (std::size_t axis = 0; axis < index.size(); ++axis)
    {
        if (IsPeriodic(axis) || m_Boundary.m_Axes[axis] != YeeBoundary::Absorbing)
        {
            continue;
        }
        const double position = index[axis] + layout.GetSampleOffset()[axis];
        const double distance = std::min(position, m_Geometry.GetExtent()[axis] - position);
        const double depth = std::max(0.0, 1.0 - distance / m_Boundary.m_AbsorbingCells);
        exponent += (depth * depth * m_Boundary.m_MaxDampingPerSecond) * dt;
    }
    return std::exp(-exponent);
}

double YeeFDTD::MagneticCurl(const VectorGridView& magnetic, std::size_t axis, GridIndex index) const
{
    const auto first = (axis + 1) % 3;
    const auto second = (axis + 2) % 3;
    const auto& extent = m_Geometry.GetExtent();
    if (index[first] > 0 && index[first] < extent[first] && index[second] > 0 && index[second] < extent[second])
    {
        return *CurlFacesToEdge(m_Geometry, magnetic, static_cast<GridAxis>(axis), index);
    }
    // 周期端の両側サンプルは同じ面を巡回する。退化軸は微分がゼロ。
    const auto derivative = [&](std::size_t direction, std::size_t component)
    {
        if (extent[direction] == 1)
        {
            return 0.0;
        }
        auto upper = index;
        upper[direction] %= extent[direction];
        auto lower = upper;
        lower[direction] = upper[direction] == 0 ? extent[direction] - 1 : upper[direction] - 1;
        return (*magnetic[component].TryGet(upper) - *magnetic[component].TryGet(lower)) /
            m_Geometry.GetSpacing()[direction];
    };
    return derivative(first, second) - derivative(second, first);
}

bool YeeFDTD::Step(double dt)
{
    const double nextTime = m_Time + dt;
    if (std::isfinite(dt) == false || dt <= 0.0 || dt > m_MaximumTimeStep ||
        (m_TimeStep != 0.0 && m_TimeStep != dt) || std::isfinite(nextTime) == false || nextTime <= m_Time)
    {
        return false;
    }
    auto nextMagnetic = m_Magnetic;
    auto nextElectric = m_Electric;
    const auto electric = Views(m_Edges, m_Electric);
    for (std::size_t axis = 0; axis < nextMagnetic.size(); ++axis)
    {
        for (std::size_t row = 0; row < nextMagnetic[axis].size(); ++row)
        {
            const auto index = Decode(m_Faces[axis], row);
            const double curl = *CurlEdgesToFace(m_Geometry, electric, static_cast<GridAxis>(axis), index);
            const double value = (m_Magnetic[axis][row] - (dt / m_Medium.m_Permeability) * curl) *
                Damping(m_Faces[axis], index, dt);
            if (std::isfinite(value) == false)
            {
                return false;
            }
            nextMagnetic[axis][row] = value;
        }
    }
    NormalizeBoundaries(nextMagnetic, m_Faces, false);
    const auto magnetic = Views(m_Faces, nextMagnetic);
    for (std::size_t axis = 0; axis < nextElectric.size(); ++axis)
    {
        for (std::size_t row = 0; row < nextElectric[axis].size(); ++row)
        {
            const auto index = Decode(m_Edges[axis], row);
            if (IsFixed(axis, index, true))
            {
                continue;
            }
            const double value = (m_Electric[axis][row] + (dt / m_Medium.m_Permittivity) *
                MagneticCurl(magnetic, axis, index)) * Damping(m_Edges[axis], index, dt);
            if (std::isfinite(value) == false)
            {
                return false;
            }
            nextElectric[axis][row] = value;
        }
    }
    NormalizeBoundaries(nextElectric, m_Edges, true);
    m_Electric.swap(nextElectric);
    m_Magnetic.swap(nextMagnetic);
    m_Time = nextTime;
    m_TimeStep = dt;
    return true;
}

std::optional<YeePeriodicDiagnostics> YeeFDTD::GetPeriodicDiagnostics() const
{
    if (IsPeriodic(0) == false || IsPeriodic(1) == false || IsPeriodic(2) == false || m_TimeStep == 0.0)
    {
        return std::nullopt;
    }
    const auto cells = *GridLayout::Create(m_Geometry, GridPlacement::CellCentered);
    const auto electric = Views(m_Edges, m_Electric);
    const auto magnetic = Views(m_Faces, m_Magnetic);
    const auto& extent = m_Geometry.GetExtent();
    const auto& spacing = m_Geometry.GetSpacing();
    YeePeriodicDiagnostics result;
    for (std::size_t row = 0; row < cells.GetSampleCount(); ++row)
    {
        const auto index = Decode(cells, row);
        double divElectric = 0.0;
        for (std::size_t axis = 0; axis < extent.size(); ++axis)
        {
            auto lower = index;
            lower[axis] = index[axis] == 0 ? extent[axis] - 1 : index[axis] - 1;
            const double e = *electric[axis].TryGet(index);
            divElectric += (e - *electric[axis].TryGet(lower)) / spacing[axis];
            const double oldH = *magnetic[axis].TryGet(index);
            const double curl = *CurlEdgesToFace(m_Geometry, electric, static_cast<GridAxis>(axis), index);
            const double newH = oldH - (m_TimeStep / m_Medium.m_Permeability) * curl;
            // H の半ステップ間の積が離散エネルギーを保存する。周期端の重複点は積算しない。
            result.m_Energy += m_Medium.m_Permittivity * e * e + m_Medium.m_Permeability * oldH * newH;
        }
        const double divD = m_Medium.m_Permittivity * divElectric;
        const double divB = m_Medium.m_Permeability * *Divergence(m_Geometry, magnetic, index);
        if (std::isfinite(divD) == false || std::isfinite(divB) == false)
        {
            return std::nullopt;
        }
        result.m_MaxElectricDivergence = std::max(result.m_MaxElectricDivergence, std::abs(divD));
        result.m_MaxMagneticDivergence = std::max(result.m_MaxMagneticDivergence, std::abs(divB));
    }
    result.m_Energy *= 0.5 * spacing[0] * spacing[1] * spacing[2];
    if (std::isfinite(result.m_Energy) == false)
    {
        return std::nullopt;
    }
    return result;
}

} // namespace Raven::ph
