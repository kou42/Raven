#include "Raven/Physics/Numerical/Operators/GridDifferential.h"

#include <cmath>
#include <limits>

namespace Raven::ph::numerical
{
namespace
{
constexpr std::size_t Dimensions = 3;

bool IsInside(GridIndex index, const GridIndex& extent)
{
    return index[0] < extent[0] && index[1] < extent[1] && index[2] < extent[2];
}

bool Matches(const GridGeometry& geometry, const ScalarGridView& view, GridPlacement placement,
    std::optional<GridAxis> axis = std::nullopt)
{
    const auto expected = GridLayout::Create(geometry, placement, axis);
    const auto& actual = view.GetLayout();
    return expected.has_value() && expected->GetExtent() == actual.GetExtent() &&
        expected->GetSampleOffset() == actual.GetSampleOffset();
}

std::optional<double> Difference(const ScalarGridView& view, GridIndex lower, GridIndex upper, double spacing)
{
    const auto* pLower = view.TryGet(lower);
    const auto* pUpper = view.TryGet(upper);
    if (pLower == nullptr || pUpper == nullptr)
    {
        return std::nullopt;
    }
    return (*pUpper - *pLower) / spacing;
}

std::optional<double> GradientAtFace(const GridGeometry& geometry, const ScalarGridView& cells,
    const GridAxisBoundary& boundary, std::size_t axis, GridIndex face, double coefficient)
{
    const bool isPeriodic = boundary.m_Lower.m_Type == GridBoundaryType::Periodic;
    if (isPeriodic != (boundary.m_Upper.m_Type == GridBoundaryType::Periodic))
    {
        return std::nullopt;
    }
    const auto count = geometry.GetExtent()[axis];
    const auto coordinate = face[axis];
    const auto spacing = geometry.GetSpacing()[axis];
    auto lower = face;
    auto upper = face;
    if (coordinate > 0 && coordinate < count)
    {
        --lower[axis];
        return (*cells.TryGet(upper) - *cells.TryGet(lower)) / spacing * coefficient;
    }
    if (isPeriodic)
    {
        // 両端の面は同じ向きで同じセル対を参照し、隣接セル間で流束が相殺される。
        lower[axis] = count - 1;
        upper[axis] = 0;
        return (*cells.TryGet(upper) - *cells.TryGet(lower)) / spacing * coefficient;
    }

    const bool isUpper = coordinate == count;
    const auto& condition = isUpper ? boundary.m_Upper : boundary.m_Lower;
    const double sign = isUpper ? 1.0 : -1.0;
    if (std::isfinite(condition.m_Value) == false)
    {
        return std::nullopt;
    }
    switch (condition.m_Type)
    {
    case GridBoundaryType::Dirichlet:
        lower[axis] = isUpper ? count - 1 : 0;
        return sign * ((condition.m_Value - *cells.TryGet(lower)) / (0.5 * spacing)) * coefficient;
    case GridBoundaryType::Neumann:
        return sign * condition.m_Value * coefficient;
    case GridBoundaryType::Flux:
        return sign * condition.m_Value;
    default:
        return std::nullopt;
    }
}

std::optional<double> Curl(const GridGeometry& geometry, const VectorGridView& components,
    GridAxis axis, GridIndex index, GridPlacement input, GridPlacement output)
{
    const auto outputLayout = GridLayout::Create(geometry, output, axis);
    if (outputLayout.has_value() == false || IsInside(index, outputLayout->GetExtent()) == false)
    {
        return std::nullopt;
    }
    const auto component = static_cast<std::size_t>(axis);
    const auto first = (component + 1) % Dimensions;
    const auto second = (component + 2) % Dimensions;
    if (Matches(geometry, components[first], input, static_cast<GridAxis>(first)) == false ||
        Matches(geometry, components[second], input, static_cast<GridAxis>(second)) == false)
    {
        return std::nullopt;
    }
    auto firstLower = index;
    auto firstUpper = index;
    auto secondLower = index;
    auto secondUpper = index;
    if (input == GridPlacement::EdgeCentered)
    {
        ++firstUpper[first];
        ++secondUpper[second];
    }
    else
    {
        // 双対の差分で外側サンプルが必要になる境界辺では、外挿を行わない。
        if (index[first] == 0 || index[second] == 0)
        {
            return std::nullopt;
        }
        --firstLower[first];
        --secondLower[second];
    }
    const auto firstDerivative = Difference(components[second], firstLower, firstUpper, geometry.GetSpacing()[first]);
    const auto secondDerivative = Difference(components[first], secondLower, secondUpper, geometry.GetSpacing()[second]);
    if (firstDerivative.has_value() == false || secondDerivative.has_value() == false)
    {
        return std::nullopt;
    }
    return *firstDerivative - *secondDerivative;
}
} // namespace

std::optional<double> Gradient(const GridGeometry& geometry, const ScalarGridView& cells,
    const GridBoundary& boundary, GridAxis axis, GridIndex face, double faceCoefficient)
{
    const auto layout = GridLayout::Create(geometry, GridPlacement::FaceCentered, axis);
    if (layout.has_value() == false || IsInside(face, layout->GetExtent()) == false ||
        Matches(geometry, cells, GridPlacement::CellCentered) == false || std::isfinite(faceCoefficient) == false)
    {
        return std::nullopt;
    }
    const auto component = static_cast<std::size_t>(axis);
    return GradientAtFace(geometry, cells, boundary[component], component, face, faceCoefficient);
}

std::optional<double> Divergence(const GridGeometry& geometry, const VectorGridView& faces, GridIndex cell)
{
    if (IsInside(cell, geometry.GetExtent()) == false)
    {
        return std::nullopt;
    }
    double divergence = 0.0;
    for (std::size_t axis = 0; axis < Dimensions; ++axis)
    {
        if (Matches(geometry, faces[axis], GridPlacement::FaceCentered, static_cast<GridAxis>(axis)) == false)
        {
            return std::nullopt;
        }
        auto upper = cell;
        ++upper[axis];
        divergence += (*faces[axis].TryGet(upper) - *faces[axis].TryGet(cell)) / geometry.GetSpacing()[axis];
    }
    return divergence;
}

std::optional<double> CurlEdgesToFace(const GridGeometry& geometry, const VectorGridView& edges, GridAxis axis, GridIndex face)
{
    return Curl(geometry, edges, axis, face, GridPlacement::EdgeCentered, GridPlacement::FaceCentered);
}

std::optional<double> CurlFacesToEdge(const GridGeometry& geometry, const VectorGridView& faces, GridAxis axis, GridIndex edge)
{
    return Curl(geometry, faces, axis, edge, GridPlacement::FaceCentered, GridPlacement::EdgeCentered);
}

std::optional<double> Laplacian(const GridGeometry& geometry, const ScalarGridView& cells,
    const GridBoundary& boundary, GridIndex cell)
{
    if (IsInside(cell, geometry.GetExtent()) == false || Matches(geometry, cells, GridPlacement::CellCentered) == false)
    {
        return std::nullopt;
    }
    const auto maxExtent = (std::numeric_limits<std::uint32_t>::max)();
    double laplacian = 0.0;
    for (std::size_t axis = 0; axis < Dimensions; ++axis)
    {
        if (geometry.GetExtent()[axis] == maxExtent)
        {
            return std::nullopt;
        }
        auto upper = cell;
        ++upper[axis];
        const auto low = GradientAtFace(geometry, cells, boundary[axis], axis, cell, 1.0);
        const auto high = GradientAtFace(geometry, cells, boundary[axis], axis, upper, 1.0);
        if (low.has_value() == false || high.has_value() == false)
        {
            return std::nullopt;
        }
        laplacian += (*high - *low) / geometry.GetSpacing()[axis];
    }
    return laplacian;
}

} // namespace Raven::ph::numerical
