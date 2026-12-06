#include "Raven/Physics/Numerical/Operators/GridDifferential.h"
#include "Raven/Physics/Numerical/Operators/Stencil/GridDifferentialStencil.h"

#include "Raven/Physics/Numerical/Boundary/InactiveTilePolicy.h"
#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::ph::numerical
{
namespace
{
constexpr std::size_t Dimensions = 3;

bool HasValidSparseSpacing(const GridPosition& spacing)
{
    return std::ranges::all_of(spacing, [](double width)
    {
        return width > 0.0 && std::isfinite(width) && std::isfinite(1.0 / width);
    });
}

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

stencil::GridSamples Samples(const ScalarGridView& view)
{
    // FieldView の生成時に必要なストライド範囲を検証済み。配置と添字を検証した呼び出しだけが参照する。
    return { view.TryGet({}), view.GetStrides() };
}

bool HasConsistentPeriodicity(const GridAxisBoundary& boundary)
{
    return (boundary.m_Lower.m_Type == GridBoundaryType::Periodic) ==
        (boundary.m_Upper.m_Type == GridBoundaryType::Periodic);
}

std::optional<double> GradientAtBoundary(const GridGeometry& geometry, const stencil::GridSamples& cells,
    const GridAxisBoundary& boundary, std::size_t axis, GridIndex face, double coefficient)
{
    const auto count = geometry.GetExtent()[axis];
    const auto spacing = geometry.GetSpacing()[axis];
    auto lower = face;
    if (boundary.m_Lower.m_Type == GridBoundaryType::Periodic)
    {
        // 両端の面は同じ向きで同じセル対を参照し、隣接セル間で流束が相殺される。
        lower[axis] = count - 1;
        face[axis] = 0;
        return stencil::Difference(cells, lower, face, spacing) * coefficient;
    }

    const bool isUpper = face[axis] == count;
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
        return sign * ((condition.m_Value - cells.Read(lower)) / (0.5 * spacing)) * coefficient;
    case GridBoundaryType::Neumann:
        return sign * condition.m_Value * coefficient;
    case GridBoundaryType::Flux:
        return sign * condition.m_Value;
    default:
        return std::nullopt;
    }
}

std::optional<double> GradientAtFace(const GridGeometry& geometry, const stencil::GridSamples& cells,
    const GridAxisBoundary& boundary, std::size_t axis, GridIndex face, double coefficient)
{
    if (face[axis] > 0 && face[axis] < geometry.GetExtent()[axis])
    {
        return stencil::GradientInterior(cells, axis, face, geometry.GetSpacing()[axis]) * coefficient;
    }
    return GradientAtBoundary(geometry, cells, boundary, axis, face, coefficient);
}

template <GridPlacement Input, GridPlacement Output>
std::optional<double> CheckedCurl(const GridGeometry& geometry, const VectorGridView& components,
    GridAxis axis, GridIndex index)
{
    const auto outputLayout = GridLayout::Create(geometry, Output, axis);
    if (outputLayout.has_value() == false || IsInside(index, outputLayout->GetExtent()) == false)
    {
        return std::nullopt;
    }
    const auto component = static_cast<std::size_t>(axis);
    const auto first = (component + 1) % Dimensions;
    const auto second = (component + 2) % Dimensions;
    if (Matches(geometry, components[first], Input, static_cast<GridAxis>(first)) == false ||
        Matches(geometry, components[second], Input, static_cast<GridAxis>(second)) == false)
    {
        return std::nullopt;
    }
    if constexpr (Input == GridPlacement::FaceCentered)
    {
        // 双対の差分で外側サンプルが必要になる境界辺では、外挿を行わない。
        const auto& extent = geometry.GetExtent();
        if (index[first] == 0 || index[first] >= extent[first] ||
            index[second] == 0 || index[second] >= extent[second])
        {
            return std::nullopt;
        }
    }
    return stencil::Curl<Input>(Samples(components[second]), Samples(components[first]), index,
        first, second, geometry.GetSpacing());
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
    if (HasConsistentPeriodicity(boundary[component]) == false)
    {
        return std::nullopt;
    }
    return GradientAtFace(geometry, Samples(cells), boundary[component], component, face, faceCoefficient);
}

std::optional<double> Divergence(const GridGeometry& geometry, const VectorGridView& faces, GridIndex cell)
{
    if (IsInside(cell, geometry.GetExtent()) == false)
    {
        return std::nullopt;
    }
    std::array<stencil::GridSamples, Dimensions> samples{};
    for (std::size_t axis = 0; axis < Dimensions; ++axis)
    {
        if (Matches(geometry, faces[axis], GridPlacement::FaceCentered, static_cast<GridAxis>(axis)) == false)
        {
            return std::nullopt;
        }
        samples[axis] = Samples(faces[axis]);
    }
    return stencil::Divergence(samples, cell, geometry.GetSpacing());
}

std::optional<double> CurlEdgesToFace(const GridGeometry& geometry, const VectorGridView& edges, GridAxis axis, GridIndex face)
{
    return CheckedCurl<GridPlacement::EdgeCentered, GridPlacement::FaceCentered>(geometry, edges, axis, face);
}

std::optional<double> CurlFacesToEdge(const GridGeometry& geometry, const VectorGridView& faces, GridAxis axis, GridIndex edge)
{
    return CheckedCurl<GridPlacement::FaceCentered, GridPlacement::EdgeCentered>(geometry, faces, axis, edge);
}

std::optional<double> Laplacian(const GridGeometry& geometry, const ScalarGridView& cells,
    const GridBoundary& boundary, GridIndex cell)
{
    const auto& extent = geometry.GetExtent();
    if (IsInside(cell, extent) == false || Matches(geometry, cells, GridPlacement::CellCentered) == false)
    {
        return std::nullopt;
    }
    const auto maxExtent = (std::numeric_limits<std::uint32_t>::max)();
    bool isInterior = true;
    for (std::size_t axis = 0; axis < Dimensions; ++axis)
    {
        if (extent[axis] == maxExtent || HasConsistentPeriodicity(boundary[axis]) == false)
        {
            return std::nullopt;
        }
        isInterior = isInterior && cell[axis] > 0 && cell[axis] + 1 < extent[axis];
    }
    const auto samples = Samples(cells);
    const auto& spacing = geometry.GetSpacing();
    if (isInterior)
    {
        if (cells.GetStrides() == cells.GetLayout().GetContiguousStrides())
        {
            return stencil::LaplacianInterior<true>(samples, cell, spacing);
        }
        return stencil::LaplacianInterior<false>(samples, cell, spacing);
    }

    double laplacian = 0.0;
    for (std::size_t axis = 0; axis < Dimensions; ++axis)
    {
        auto upper = cell;
        ++upper[axis];
        const auto low = GradientAtFace(geometry, samples, boundary[axis], axis, cell, 1.0);
        const auto high = GradientAtFace(geometry, samples, boundary[axis], axis, upper, 1.0);
        if (low.has_value() == false || high.has_value() == false)
        {
            return std::nullopt;
        }
        laplacian += (*high - *low) / spacing[axis];
    }
    return laplacian;
}

bool SparseTileGrid::ApplyGradient(const GridPosition& spacing, std::span<FaceTileValues> output)
{
    if (output.size() != m_ActiveSlots.size() || HasValidSparseSpacing(spacing) == false)
    {
        return false;
    }

    ExchangeHalo(ZeroSparseTileBackground::s_Value);
    constexpr std::size_t row = TileView::StorageWidth;
    for (std::size_t tile = 0; tile < output.size(); ++tile)
    {
        const stencil::GridSamples cells{ m_Tiles[m_ActiveSlots[tile]].data(), { 1, row, row * row } };
        for (std::size_t axis = 0; axis < Dimensions; ++axis)
        {
            GridIndex end{ TileWidth + 1, TileWidth + 1, TileWidth + 1 };
            ++end[axis];
            std::size_t face = 0;
            // タイル内部を 1 から数えると、両端の面も同じ差分で内側セルと面 halo を参照できる。
            for (std::uint32_t z = 1; z < end[2]; ++z)
            {
                for (std::uint32_t y = 1; y < end[1]; ++y)
                {
                    for (std::uint32_t x = 1; x < end[0]; ++x)
                    {
                        output[tile][axis][face++] = stencil::GradientInterior(cells, axis, { x, y, z }, spacing[axis]);
                    }
                }
            }
        }
    }
    return true;
}

bool SparseTileGrid::ApplyDivergence(const GridPosition& spacing, std::span<const FaceTileValues> faces,
    std::span<TileValues> output) const
{
    if (faces.size() != m_ActiveSlots.size() || output.size() != faces.size() || HasValidSparseSpacing(spacing) == false)
    {
        return false;
    }

    constexpr std::size_t width = TileWidth;
    constexpr std::size_t faceWidth = width + 1;
    for (std::size_t tile = 0; tile < faces.size(); ++tile)
    {
        const std::array<stencil::GridSamples, Dimensions> samples{{
            { faces[tile][0].data(), { 1, faceWidth, faceWidth * width } },
            { faces[tile][1].data(), { 1, width, width * faceWidth } },
            { faces[tile][2].data(), { 1, width, width * width } }
        }};
        std::size_t cell = 0;
        for (std::uint32_t z = 0; z < TileWidth; ++z)
        {
            for (std::uint32_t y = 0; y < TileWidth; ++y)
            {
                for (std::uint32_t x = 0; x < TileWidth; ++x)
                {
                    output[tile][cell++] = stencil::Divergence(samples, { x, y, z }, spacing);
                }
            }
        }
    }
    return true;
}

} // namespace Raven::ph::numerical
