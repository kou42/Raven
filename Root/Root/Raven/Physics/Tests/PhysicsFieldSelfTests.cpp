#include "Raven/Physics/Tests/PhysicsFieldSelfTests.h"

#include "Raven/Physics/Field/DenseSDF.h"
#include "Raven/Physics/Tests/ElectricPotentialFieldSelfTests.h"
#include "Raven/Physics/Tests/TemperatureFieldSelfTests.h"

#include <cmath>
#include <limits>

namespace Raven::ph::tests
{
namespace
{
using namespace numerical;

bool VerifyGeometry(const GridGeometry& geometry)
{
    const GridPosition location{ 1.5, 2.5, 3.5 };
    const auto world = geometry.GridToWorld(location);
    const auto upper = geometry.GridToWorld({ 2.0, 3.0, 4.0 });
    auto inside = upper;
    inside[0] = std::nextafter(upper[0], -std::numeric_limits<double>::infinity());
    inside[1] = world[1];
    inside[2] = world[2];
    auto boundary = geometry.GridToWorld({ 1.0, 0.5, 0.5 });
    const auto right = geometry.FindCell(boundary);
    boundary[0] = std::nextafter(boundary[0], -std::numeric_limits<double>::infinity());
    const auto roundtrip = geometry.WorldToGrid(world);
    for (std::size_t axis = 0; axis < roundtrip.size(); ++axis)
    {
        if (std::abs(roundtrip[axis] - location[axis]) > 1.0e-12)
        {
            return false;
        }
    }
    return geometry.GetOrigin() == GridPosition{ -2.0, 1.0, 4.0 } &&
        geometry.GetSpacing() == GridPosition{ 0.1, 0.5, 2.0 } && geometry.FindCell(world) == GridIndex{ 1, 2, 3 } &&
        geometry.FindCell(geometry.GridToWorld({})) == GridIndex{} &&
        right == GridIndex{ 1, 0, 0 } && geometry.FindCell(boundary) == GridIndex{} &&
        geometry.FindCell(inside) == GridIndex{ 1, 2, 3 } && geometry.FindCell(upper).has_value() == false &&
        geometry.FindCell({ -3.0, 1.0, 4.0 }).has_value() == false &&
        geometry.FindCell({ std::numeric_limits<double>::quiet_NaN(), 1.0, 4.0 }).has_value() == false &&
        GridGeometry::Create({}, { 1.0, 0.0, 1.0 }, { 2, 3, 4 }).has_value() == false &&
        GridGeometry::Create({}, { 1.0, 1.0, 1.0 }, { 2, 0, 4 }).has_value() == false &&
        GridGeometry::Create({ 1.0e30, 0.0, 0.0 }, { 1.0, 1.0, 1.0 }, { 2, 3, 4 }).has_value() == false;
}

bool VerifyLayouts(const GridGeometry& geometry)
{
    const auto cells = GridLayout::Create(geometry, GridPlacement::CellCentered);
    if (cells.has_value() == false || cells->GetExtent() != GridIndex{ 2, 3, 4 } ||
        cells->GetContiguousStrides() != GridStrides{ 1, 2, 6 } || cells->GetSampleCount() != 24 ||
        cells->GetSampleOffset() != GridPosition{ 0.5, 0.5, 0.5 } ||
        cells->FindIndex({ 1, 2, 3 }) != 23 || cells->FindIndex({ 2, 0, 0 }).has_value() ||
        GridLayout::Create(geometry, GridPlacement::FaceCentered).has_value() ||
        GridLayout::Create(geometry, GridPlacement::CellCentered, GridAxis::X).has_value())
    {
        return false;
    }

    const std::array faceExtents{ GridIndex{ 3, 3, 4 }, GridIndex{ 2, 4, 4 }, GridIndex{ 2, 3, 5 } };
    const std::array edgeExtents{ GridIndex{ 2, 4, 5 }, GridIndex{ 3, 3, 5 }, GridIndex{ 3, 4, 4 } };
    const std::array<std::size_t, 3> faceCounts{ 36, 32, 30 };
    const std::array<std::size_t, 3> edgeCounts{ 40, 45, 48 };
    for (std::size_t axis = 0; axis < faceExtents.size(); ++axis)
    {
        const auto component = static_cast<GridAxis>(axis);
        const auto face = GridLayout::Create(geometry, GridPlacement::FaceCentered, component);
        const auto edge = GridLayout::Create(geometry, GridPlacement::EdgeCentered, component);
        GridPosition faceOffset{ 0.5, 0.5, 0.5 };
        faceOffset[axis] = 0.0;
        GridPosition edgeOffset{};
        edgeOffset[axis] = 0.5;
        if (face.has_value() == false || edge.has_value() == false || face->GetExtent() != faceExtents[axis] ||
            edge->GetExtent() != edgeExtents[axis] || face->GetSampleCount() != faceCounts[axis] ||
            edge->GetSampleCount() != edgeCounts[axis] || face->GetSampleOffset() != faceOffset ||
            edge->GetSampleOffset() != edgeOffset)
        {
            return false;
        }
    }

    constexpr auto maxExtent = std::numeric_limits<std::uint32_t>::max();
    const auto huge = GridGeometry::Create({}, { 1.0, 1.0, 1.0 }, { maxExtent, maxExtent, maxExtent });
    return huge.has_value() && GridLayout::Create(*huge, GridPlacement::FaceCentered, GridAxis::X).has_value() == false &&
        GridLayout::Create(*huge, GridPlacement::CellCentered).has_value() == false;
}

bool VerifyViews(const GridGeometry& geometry)
{
    const auto cells = GridLayout::Create(geometry, GridPlacement::CellCentered);
    if (cells.has_value() == false)
    {
        return false;
    }
    std::array<double, 60> padded{};
    const GridStrides strides{ 2, 4, 16 };
    const auto view = FieldView<double>::Create(padded, *cells, strides);
    if (view.has_value() == false || view->GetStrides() != strides || view->TryGet({ 0, 0, 4 }) != nullptr ||
        view->TryGet({ 1, 2, 3 }) != &padded[58] ||
        FieldView<double>::Create(std::span<double>(padded).first(58), *cells, strides).has_value() ||
        FieldView<double>::Create(padded, *cells, { 2, 2, 16 }).has_value() ||
        FieldView<double>::Create(padded, *cells, { 1, 2, std::numeric_limits<std::size_t>::max() }).has_value())
    {
        return false;
    }
    *view->TryGet({ 1, 2, 3 }) = 6.25;

    const DenseSDFGrid dense{ { -2.0f, 1.0f, 4.0f }, { 0.25f, 0.5f, 2.0f }, { 2, 3, 4 } };
    std::array<float, 24> distances{};
    const auto adaptedGeometry = dense.TryGetNumericalGeometry();
    const auto adaptedView = dense.TryGetDistanceView(distances);
    const auto center = dense.GetCellCenter(1, 2, 3);
    return padded[58] == 6.25 && adaptedGeometry.has_value() && adaptedView.has_value() &&
        adaptedGeometry->GridToWorld({ 1.5, 2.5, 3.5 }) == GridPosition{ center.x, center.y, center.z } &&
        adaptedView->GetLayout().GetSampleCount() == dense.GetVoxelCount() &&
        adaptedView->TryGet({ 1, 2, 3 }) == &distances[23] &&
        dense.TryGetDistanceView(std::span<const float>(distances).first(23)).has_value() == false &&
        DenseSDFGrid{}.TryGetNumericalGeometry().has_value() == false;
}
} // namespace

bool RunNumericalGridSelfTests()
{
    const auto geometry = GridGeometry::Create({ -2.0, 1.0, 4.0 }, { 0.1, 0.5, 2.0 }, { 2, 3, 4 });
    return geometry.has_value() && VerifyGeometry(*geometry) && VerifyLayouts(*geometry) && VerifyViews(*geometry);
}

void RunPhysicsFieldSelfTests()
{
    // ScalarFieldの具体型を同じ入口へ集約し、Field追加時のStartup接続漏れを防ぎます。
    RunElectricPotentialFieldSelfTests();
    RunTemperatureFieldSelfTests();
}

} // namespace Raven::ph::tests
