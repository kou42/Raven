#include "Raven/Physics/Tests/PhysicsFieldSelfTests.h"

#include "Raven/Core/Jobs/JobSystem.h"

#include "Raven/Physics/Field/DenseSDF.h"
#include "Raven/Physics/Fluid/MacFluidReference.h"
#include "Raven/Physics/Numerical/Linear/PoissonOperator.h"
#include "Raven/Physics/Numerical/Linear/GeometricMultigrid.h"
#include "Raven/Physics/Numerical/Linear/MultigridKernels.h"
#include "Raven/Physics/Numerical/Grid/DenseGridView.h"
#include "Raven/Physics/Numerical/Grid/GridConcepts.h"
#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"
#include "Raven/Physics/Numerical/Interpolation/GridSampling.h"
#include "Raven/Physics/Numerical/Interpolation/Interpolation.h"
#include "Raven/Physics/Numerical/AMR/AMRFluxRegister.h"
#include "Raven/Physics/Numerical/AMR/AMRHierarchy.h"
#include "Raven/Physics/Numerical/AMR/AMRPatch.h"
#include "Raven/Physics/Numerical/AMR/AMRTransfer.h"
#include "Raven/Physics/Numerical/Transport/AMRDiffusion1D.h"
#include "Raven/Physics/Numerical/Transport/AMRDiffusion2D.h"
#include "Raven/Physics/Numerical/Transport/AMRDiffusion3D.h"
#include "Raven/Physics/Numerical/Operators/GridDifferential.h"
#include "Raven/Physics/Thermal/GridTemperatureField.h"
#include "Raven/Physics/Tests/ElectricPotentialFieldSelfTests.h"
#include "Raven/Physics/Tests/TemperatureFieldSelfTests.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <numeric>
#include <vector>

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

static_assert(ReadableGrid<FieldView<const float>>);
static_assert(WritableGrid<FieldView<float>>);
static_assert(ReadableGrid<DenseGridView<const double>>);
static_assert(WritableGrid<DenseGridView<double>>);
static_assert(WritableGrid<DenseGridView<const double>> == false);

bool VerifyGridInterpolation()
{
    if (InterpolateLinear(2.0, 6.0, 0.25) != 3.0 ||
        InterpolateBilinear({ 0.0, 2.0, 4.0, 6.0 }, 0.25, 0.5) != 2.5 ||
        InterpolateTrilinear({ 0.0, 2.0, 4.0, 6.0, 8.0, 10.0, 12.0, 14.0 }, 0.25, 0.5, 0.75) != 8.5)
    {
        return false;
    }
    const auto geometry = *GridGeometry::Create({}, { 0.5, 1.0, 2.0 }, { 2, 2, 1 });
    const auto layout = *GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::X);
    // X は周期端に重複面を持つ。余白と重複面には異なる値を置いて誤参照を検出する。
    const std::array values{ 2.0, -100.0, 6.0, -100.0, 50.0, -100.0,
        10.0, -100.0, 14.0, -100.0, 60.0 };
    const auto view = *ScalarGridView::Create(values, layout, { 2, 6, 12 });
    const double nonfinite = std::numeric_limits<double>::infinity();
    return SampleGridTrilinear(view, { -0.5, 1.0, 9.0 }, { 2, 0, 1 }) == 8.0 &&
        SampleGridTrilinear(view, { 2.0, 0.5, -9.0 }, { 2, 0, 0 }) == 2.0 &&
        SampleGridTrilinear(view, { 99.0, 1.5, 0.5 }, {}) == 60.0 &&
        SampleGridTrilinear(view, { nonfinite, 0.5, 0.5 }, {}).has_value() == false &&
        SampleGridTrilinear(view, {}, { 4, 0, 0 }).has_value() == false;
}

bool VerifyDenseView(const GridGeometry& geometry)
{
    const auto layout = GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::X);
    if (layout.has_value() == false)
    {
        return false;
    }

    std::array<double, 36> values{};
    const auto view = DenseGridView<double>::Create(values, *layout);
    const auto readOnly = DenseGridView<const double>::Create(values, *layout);
    const GridIndex last{ 2, 2, 3 };
    if (view.has_value() == false || readOnly.has_value() == false ||
        view->GetLayout().GetSampleOffset() != layout->GetSampleOffset() ||
        view->GetStrides() != GridStrides{ 1, 3, 9 } ||
        view->TryGet(last) != &values.back() || view->TryGet({ 3, 2, 3 }) != nullptr ||
        DenseGridView<double>::Create(std::span<double>(values).first(35), *layout).has_value())
    {
        return false;
    }

    // 両方のビューは同じ所有バッファを参照し、その寿命内で書き込みを観測できる。
    *view->TryGet(last) = 7.0;
    return readOnly->TryGet(last) == &values.back() && *readOnly->TryGet(last) == 7.0;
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
struct DifferentialField
{
    GridLayout m_Layout;
    std::vector<double> m_Values;

    ScalarGridView View() const { return *ScalarGridView::Create(m_Values, m_Layout); }
};

template <typename TFunction>
DifferentialField SampleField(const GridGeometry& geometry, GridPlacement placement, std::optional<GridAxis> axis,
    const TFunction& sample)
{
    const auto layout = *GridLayout::Create(geometry, placement, axis);
    DifferentialField field{ layout, std::vector<double>(layout.GetSampleCount()) };
    const auto extent = layout.GetExtent();
    const auto offset = layout.GetSampleOffset();
    for (std::uint32_t z = 0; z < extent[2]; ++z)
    {
        for (std::uint32_t y = 0; y < extent[1]; ++y)
        {
            for (std::uint32_t x = 0; x < extent[0]; ++x)
            {
                const auto world = geometry.GridToWorld({ x + offset[0], y + offset[1], z + offset[2] });
                field.m_Values[*layout.FindIndex({ x, y, z })] = sample(GridIndex{ x, y, z }, world);
            }
        }
    }
    return field;
}

bool Close(std::optional<double> actual, double expected)
{
    return actual.has_value() && std::abs(*actual - expected) <= 1.0e-11;
}

bool VerifyBoundaryStencils()
{
    const auto geometry = *GridGeometry::Create({}, { 0.5, 1.0, 2.0 }, { 4, 2, 1 });
    const auto cells = SampleField(geometry, GridPlacement::CellCentered, std::nullopt,
        [](GridIndex, GridPosition world) { return 1.0 + 3.0 * world[0]; });
    GridBoundary boundary{};
    boundary[0] = { { GridBoundaryType::Dirichlet, 1.0 }, { GridBoundaryType::Dirichlet, 7.0 } };
    if (Close(Gradient(geometry, cells.View(), boundary, GridAxis::X, {}), 3.0) == false ||
        Close(Gradient(geometry, cells.View(), boundary, GridAxis::X, { 4, 0, 0 }), 3.0) == false ||
        Close(Gradient(geometry, cells.View(), boundary, GridAxis::X, { 1, 0, 0 }, 2.0), 6.0) == false ||
        Close(Laplacian(geometry, cells.View(), boundary, {}), 0.0) == false)
    {
        return false;
    }
    boundary[0] = { { GridBoundaryType::Neumann, -3.0 }, { GridBoundaryType::Neumann, 3.0 } };
    if (Close(Gradient(geometry, cells.View(), boundary, GridAxis::X, {}, 2.0), 6.0) == false ||
        Close(Gradient(geometry, cells.View(), boundary, GridAxis::X, { 4, 0, 0 }, 2.0), 6.0) == false ||
        Close(Laplacian(geometry, cells.View(), boundary, { 3, 0, 0 }), 0.0) == false)
    {
        return false;
    }
    boundary[0] = { { GridBoundaryType::Flux, 5.0 }, { GridBoundaryType::Flux, 7.0 } };
    if (Close(Gradient(geometry, cells.View(), boundary, GridAxis::X, {}, 2.0), -5.0) == false ||
        Close(Gradient(geometry, cells.View(), boundary, GridAxis::X, { 4, 0, 0 }, 2.0), 7.0) == false)
    {
        return false;
    }
    boundary[0].m_Lower.m_Type = GridBoundaryType::Periodic;
    if (Gradient(geometry, cells.View(), boundary, GridAxis::X, {}).has_value())
    {
        return false;
    }
    boundary[0].m_Upper.m_Type = GridBoundaryType::Periodic;
    return Close(Gradient(geometry, cells.View(), boundary, GridAxis::X, {}), -9.0) &&
        Close(Gradient(geometry, cells.View(), boundary, GridAxis::X, { 4, 0, 0 }), -9.0) &&
        Gradient(geometry, cells.View(), boundary, GridAxis::X, { 5, 0, 0 }).has_value() == false;
}

bool VerifyCheckedDifferential()
{
    const auto geometry = *GridGeometry::Create({}, { 0.5, 1.0, 2.0 }, { 4, 3, 3 });
    const auto cells = SampleField(geometry, GridPlacement::CellCentered, std::nullopt,
        [](GridIndex cell, GridPosition) { return static_cast<double>(cell[0] * cell[0] + cell[1] + cell[2]); });
    constexpr GridStrides strides{ 2, 12, 40 };
    std::array<double, 112> padded{};
    auto writeView = *FieldView<double>::Create(padded, cells.m_Layout, strides);
    const auto dense = cells.View();
    for (std::uint32_t z = 0; z < 3; ++z)
    {
        for (std::uint32_t y = 0; y < 3; ++y)
        {
            for (std::uint32_t x = 0; x < 4; ++x)
            {
                const GridIndex index{ x, y, z };
                *writeView.TryGet(index) = *dense.TryGet(index);
            }
        }
    }

    const auto strided = *ScalarGridView::Create(padded, cells.m_Layout, strides);
    GridBoundary conditions{};
    conditions[0] = { { GridBoundaryType::Periodic }, { GridBoundaryType::Periodic } };
    const GridIndex interior{ 1, 1, 1 };
    const GridIndex boundary{ 3, 1, 1 };
    if (Close(Laplacian(geometry, strided, conditions, interior), 8.0) == false ||
        Laplacian(geometry, strided, conditions, interior) != Laplacian(geometry, dense, conditions, interior) ||
        Laplacian(geometry, strided, conditions, boundary) != Laplacian(geometry, dense, conditions, boundary) ||
        Gradient(geometry, strided, conditions, GridAxis::X, boundary) !=
            Gradient(geometry, dense, conditions, GridAxis::X, boundary))
    {
        return false;
    }

    conditions[0].m_Upper.m_Type = GridBoundaryType::Dirichlet;
    if (Gradient(geometry, strided, conditions, GridAxis::X, interior).has_value() ||
        Laplacian(geometry, strided, conditions, interior).has_value())
    {
        return false;
    }
    conditions[0].m_Lower = { GridBoundaryType::Dirichlet, std::numeric_limits<double>::infinity() };
    if (Gradient(geometry, strided, conditions, GridAxis::X, {}).has_value() ||
        Laplacian(geometry, strided, conditions, {}).has_value() ||
        Close(Laplacian(geometry, strided, conditions, interior), 8.0) == false)
    {
        return false;
    }

    const auto plane = *GridGeometry::Create({}, { 1.0, 1.0, 2.0 }, { 2, 2, 1 });
    const auto planeCells = SampleField(plane, GridPlacement::CellCentered, std::nullopt,
        [](GridIndex, GridPosition) { return 4.0; });
    GridBoundary planeBoundary{};
    planeBoundary[2] = { { GridBoundaryType::Periodic }, { GridBoundaryType::Periodic } };
    return Close(Laplacian(plane, planeCells.View(), planeBoundary, {}), 0.0) &&
        Close(Gradient(plane, planeCells.View(), planeBoundary, GridAxis::Z, { 0, 0, 1 }), 0.0) &&
        Gradient(geometry, strided, conditions, static_cast<GridAxis>(3), interior).has_value() == false &&
        Divergence(geometry, { dense, dense, dense }, interior).has_value() == false &&
        CurlEdgesToFace(geometry, { dense, dense, dense }, GridAxis::X, interior).has_value() == false;
}

bool VerifyDifferentialIdentities()
{
    const auto geometry = *GridGeometry::Create({}, { 0.25, 0.5, 0.75 }, { 4, 3, 2 });
    const auto cells = SampleField(geometry, GridPlacement::CellCentered, std::nullopt,
        [](GridIndex, GridPosition p) { return p[0] * p[1] * p[2] + p[0] * p[0]; });
    const GridBoundary boundary{};
    const auto getGradient = [&](GridAxis axis)
    {
        return SampleField(geometry, GridPlacement::FaceCentered, axis, [&](GridIndex index, GridPosition)
        {
            return Gradient(geometry, cells.View(), boundary, axis, index).value_or(
                std::numeric_limits<double>::quiet_NaN());
        });
    };
    const auto gx = getGradient(GridAxis::X);
    const auto gy = getGradient(GridAxis::Y);
    const auto gz = getGradient(GridAxis::Z);
    const VectorGridView gradients{ gx.View(), gy.View(), gz.View() };
    const GridIndex sample{ 1, 1, 1 };
    for (const auto axis : { GridAxis::X, GridAxis::Y, GridAxis::Z })
    {
        if (Close(CurlFacesToEdge(geometry, gradients, axis, sample), 0.0) == false)
        {
            return false;
        }
    }
    if (CurlFacesToEdge(geometry, gradients, GridAxis::Z, {}).has_value() ||
        CurlFacesToEdge(geometry, gradients, GridAxis::Z, { 4, 1, 1 }).has_value())
    {
        return false;
    }

    const auto ex = SampleField(geometry, GridPlacement::EdgeCentered, GridAxis::X,
        [](GridIndex, GridPosition p) { return p[1] * p[1] * p[2]; });
    const auto ey = SampleField(geometry, GridPlacement::EdgeCentered, GridAxis::Y,
        [](GridIndex, GridPosition p) { return p[2] * p[2] * p[0]; });
    const auto ez = SampleField(geometry, GridPlacement::EdgeCentered, GridAxis::Z,
        [](GridIndex, GridPosition p) { return p[0] * p[0] * p[1]; });
    const VectorGridView edges{ ex.View(), ey.View(), ez.View() };
    const auto getCurl = [&](GridAxis axis)
    {
        return SampleField(geometry, GridPlacement::FaceCentered, axis, [&](GridIndex index, GridPosition)
        {
            return CurlEdgesToFace(geometry, edges, axis, index).value_or(std::numeric_limits<double>::quiet_NaN());
        });
    };
    const auto cx = getCurl(GridAxis::X);
    const auto cy = getCurl(GridAxis::Y);
    const auto cz = getCurl(GridAxis::Z);
    const VectorGridView curls{ cx.View(), cy.View(), cz.View() };
    // 解析的 Curl の X 成分は x² - 2zx。Yee 配置上の中央差分ではこの多項式に対し厳密。
    const auto p = geometry.GridToWorld({ 1.0, 1.5, 1.5 });
    if (Close(CurlEdgesToFace(geometry, edges, GridAxis::X, sample), p[0] * p[0] - 2.0 * p[2] * p[0]) == false ||
        Divergence(geometry, edges, sample).has_value())
    {
        return false;
    }
    const auto extent = geometry.GetExtent();
    for (std::uint32_t z = 0; z < extent[2]; ++z)
    {
        for (std::uint32_t y = 0; y < extent[1]; ++y)
        {
            for (std::uint32_t x = 0; x < extent[0]; ++x)
            {
                const GridIndex cell{ x, y, z };
                const auto laplacian = Laplacian(geometry, cells.View(), boundary, cell);
                if (laplacian.has_value() == false || Close(Divergence(geometry, gradients, cell), *laplacian) == false ||
                    Close(Divergence(geometry, curls, cell), 0.0) == false)
                {
                    return false;
                }
            }
        }
    }
    return true;
}

struct DifferentialError
{
    double m_PeriodicLaplacian;
    double m_DirichletBoundaryGradient;
};

class TwoCellOperator final : public LinearOperator
{
public:
    TwoCellOperator(double firstDiagonal, bool isSPD) : m_FirstDiagonal(firstDiagonal), m_IsSPD(isSPD) {}

    std::size_t GetSize() const override { return 2; }
    bool IsSymmetricPositiveDefinite() const override { return m_IsSPD; }

    bool Apply(std::span<const double> input, std::span<double> output) const override
    {
        output[0] = m_FirstDiagonal * input[0] - input[1];
        output[1] = -input[0] + 3.0 * input[1];
        return true;
    }

    bool GetDiagonal(std::span<double> output) const override
    {
        output[0] = m_FirstDiagonal;
        output[1] = 3.0;
        return true;
    }

private:
    double m_FirstDiagonal;
    bool m_IsSPD;
};

// 仮想基底を持たない演算子でも同じ求解契約を利用できる。
struct StaticTwoCellOperator
{
    TwoCellOperator m_Operator{ 4.0, true };
    std::size_t m_FailOnApply = 0;
    mutable std::size_t m_ApplyCount = 0;

    std::size_t GetSize() const { return m_Operator.GetSize(); }
    bool IsSymmetricPositiveDefinite() const { return m_Operator.IsSymmetricPositiveDefinite(); }
    bool GetDiagonal(std::span<double> output) const { return m_Operator.GetDiagonal(output); }
    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        ++m_ApplyCount;
        return m_ApplyCount != m_FailOnApply && m_Operator.Apply(input, output);
    }
};

template <LinearMethod Method>
bool VerifyStaticLinearMethod()
{
    const StaticTwoCellOperator op;
    constexpr std::array rhs{ 2.0, 5.0 };
    constexpr LinearSolveOptions options{ 100, 1e-12 };
    LinearWorkspace workspace;
    std::array<double, 2> dynamicSolution{};
    std::array<double, 2> staticSolution{};
    const auto reference = Solve(op.m_Operator, Method, rhs, dynamicSolution, options, workspace);
    const auto result = SolveStatic<Method>(op, rhs, staticSolution, options, workspace);
    return result.m_Status == LinearStatus::Converged && result.m_Status == reference.m_Status &&
        result.m_Iterations == reference.m_Iterations && result.m_ResidualNorm == reference.m_ResidualNorm &&
        staticSolution == dynamicSolution;
}

bool VerifyStaticLinearFailure()
{
    constexpr std::array rhs{ 2.0, 5.0 };
    StaticTwoCellOperator op;
    LinearWorkspace workspace;
    std::array<double, 2> first{};
    const auto limited = SolveStatic<LinearMethod::Jacobi>(op, rhs, first, { 1, 1e-12 }, workspace);
    op.m_ApplyCount = 0;
    op.m_FailOnApply = 3;
    std::array<double, 2> solution{};
    const auto failed = SolveStatic<LinearMethod::Jacobi>(op, rhs, solution, { 10, 1e-12 }, workspace);
    const StaticTwoCellOperator indefinite{ TwoCellOperator(-4.0, false) };
    const StaticTwoCellOperator invalidDiagonal{ TwoCellOperator(-4.0, true) };
    return limited.m_Status == LinearStatus::IterationLimit && failed.m_Status == LinearStatus::Breakdown &&
        failed.m_Iterations == 1 && failed.m_ResidualNorm == limited.m_ResidualNorm && solution == first &&
        SolveStatic<LinearMethod::ConjugateGradient>(indefinite, rhs, solution, {}, workspace).m_Status ==
            LinearStatus::RequiresPositiveDefinite &&
        SolveStatic<LinearMethod::JacobiPreconditionedCG>(invalidDiagonal, rhs, solution, {}, workspace).m_Status ==
            LinearStatus::Breakdown && solution == first;
}

bool VerifyLinearIterations()
{
    const TwoCellOperator op(4.0, true);
    const std::array rhs{ 2.0, 5.0 };
    const std::array expected{ 1.0, 2.0 };
    LinearWorkspace workspace;
    for (const auto method : { LinearMethod::Jacobi, LinearMethod::ConjugateGradient, LinearMethod::JacobiPreconditionedCG })
    {
        std::array<double, 2> solution{};
        const auto result = Solve(op, method, rhs, solution, { 100, 1e-12 }, workspace);
        if (result.m_Status != LinearStatus::Converged || result.m_Iterations == 0 ||
            result.m_ResidualNorm > 6e-12 || std::abs(solution[0] - expected[0]) > 1e-11 ||
            std::abs(solution[1] - expected[1]) > 1e-11)
        {
            return false;
        }
    }

    auto exact = expected;
    const auto initial = Solve(op, LinearMethod::ConjugateGradient, rhs, exact, { 0 }, workspace);
    std::array<double, 2> solution{};
    const auto limited = Solve(op, LinearMethod::Jacobi, rhs, solution, { 1, 1e-12 }, workspace);
    const double expectedResidual = std::hypot(solution[1], solution[0]);
    const auto invalid = Solve(op, LinearMethod::Jacobi, rhs, solution, { 10, -1.0 }, workspace);
    const auto aliased = Solve(op, LinearMethod::Jacobi, solution, solution, {}, workspace);
    const TwoCellOperator indefinite(-4.0, false);
    const auto rejected = Solve(indefinite, LinearMethod::ConjugateGradient, rhs, solution, {}, workspace);
    const TwoCellOperator misdeclared(-4.0, true);
    const std::array negativeDirection{ 1.0, 0.0 };
    solution = {};
    const auto breakdown = Solve(misdeclared, LinearMethod::ConjugateGradient, negativeDirection, solution, {}, workspace);
    return initial.m_Status == LinearStatus::Converged && initial.m_Iterations == 0 &&
        limited.m_Status == LinearStatus::IterationLimit && limited.m_Iterations == 1 &&
        std::abs(limited.m_ResidualNorm - expectedResidual) < 1e-14 &&
        invalid.m_Status == LinearStatus::InvalidInput && aliased.m_Status == LinearStatus::InvalidInput &&
        rejected.m_Status == LinearStatus::RequiresPositiveDefinite &&
        breakdown.m_Status == LinearStatus::Breakdown && breakdown.m_Iterations == 0 && solution[0] == 0.0;
}

bool VerifyPoissonSolution(const PoissonOperator& op, std::span<const double> source, std::span<const double> expected)
{
    const auto rhs = op.PrepareRhs(source);
    if (rhs.has_value() == false)
    {
        return false;
    }
    std::vector<double> applied(op.GetSize());
    std::vector<double> solution(op.GetSize());
    if (op.Apply(expected, applied) == false || op.Apply(solution, solution))
    {
        return false;
    }
    for (std::size_t i = 0; i < applied.size(); ++i)
    {
        if (std::abs(applied[i] - (*rhs)[i]) > 1e-12)
        {
            return false;
        }
    }
    LinearWorkspace workspace;
    const auto result = Solve(op, LinearMethod::JacobiPreconditionedCG, *rhs, solution, { 300, 1e-12 }, workspace);
    if (result.m_Status != LinearStatus::Converged)
    {
        return false;
    }
    for (std::size_t i = 0; i < solution.size(); ++i)
    {
        if (std::abs(solution[i] - expected[i]) > 1e-9)
        {
            return false;
        }
    }
    return true;
}

bool VerifyPoisson()
{
    const auto geometry = *GridGeometry::Create({}, { 0.5, 0.25, 0.75 }, { 4, 3, 2 });
    const auto ones = [](GridIndex, GridPosition) { return 1.0; };
    const auto ax = SampleField(geometry, GridPlacement::FaceCentered, GridAxis::X,
        [](GridIndex, GridPosition p) { return 1.0 + p[0]; });
    const auto uniformX = SampleField(geometry, GridPlacement::FaceCentered, GridAxis::X, ones);
    const auto ay = SampleField(geometry, GridPlacement::FaceCentered, GridAxis::Y, ones);
    const auto az = SampleField(geometry, GridPlacement::FaceCentered, GridAxis::Z, ones);
    const VectorGridView variable{ ax.View(), ay.View(), az.View() };
    const VectorGridView uniform{ uniformX.View(), ay.View(), az.View() };
    const auto expected = SampleField(geometry, GridPlacement::CellCentered, std::nullopt,
        [](GridIndex, GridPosition p) { return 2.0 + p[0]; });
    GridBoundary boundary{};
    boundary[0] = { { GridBoundaryType::Dirichlet, 2.0 }, { GridBoundaryType::Dirichlet, 4.0 } };
    const auto variablePoisson = PoissonOperator::Create(geometry, variable, boundary);
    std::vector<double> source(expected.m_Values.size(), -1.0);
    if (variablePoisson.has_value() == false || VerifyPoissonSolution(*variablePoisson, source, expected.m_Values) == false)
    {
        return false;
    }

    boundary[0] = { { GridBoundaryType::Neumann, -1.0 }, { GridBoundaryType::Flux, 1.0 } };
    const auto neumann = PoissonOperator::Create(geometry, uniform, boundary, expected.m_Values.front());
    if (neumann.has_value() == false || neumann->PrepareRhs(source).has_value() ||
        PoissonOperator::Create(geometry, uniform, boundary).has_value())
    {
        return false;
    }
    std::fill(source.begin(), source.end(), 0.0);
    if (VerifyPoissonSolution(*neumann, source, expected.m_Values) == false)
    {
        return false;
    }

    boundary[0] = { { GridBoundaryType::Periodic }, { GridBoundaryType::Periodic } };
    const auto periodic = PoissonOperator::Create(geometry, uniform, boundary, 1.0);
    const auto periodicExpected = SampleField(geometry, GridPlacement::CellCentered, std::nullopt,
        [](GridIndex index, GridPosition) { return index[0] % 2 == 0 ? 1.0 : -1.0; });
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        source[i] = 16.0 * periodicExpected.m_Values[i];
    }
    return periodic.has_value() && VerifyPoissonSolution(*periodic, source, periodicExpected.m_Values) &&
        PoissonOperator::Create(geometry, variable, boundary, 1.0).has_value() == false;
}

DifferentialError MeasureConvergence(std::uint32_t count)
{
    constexpr double period = 2.0 * std::numbers::pi;
    const auto geometry = *GridGeometry::Create({}, { period / count, 0.5, 1.0 }, { count, 2, 1 });
    const auto cells = SampleField(geometry, GridPlacement::CellCentered, std::nullopt,
        [](GridIndex, GridPosition p) { return std::cos(p[0]); });
    GridBoundary boundary{};
    boundary[0] = { { GridBoundaryType::Periodic }, { GridBoundaryType::Periodic } };
    double maxError = 0.0;
    for (std::uint32_t x = 0; x < count; ++x)
    {
        const auto laplacian = Laplacian(geometry, cells.View(), boundary, { x, 0, 0 });
        const auto p = geometry.GridToWorld({ x + 0.5, 0.5, 0.5 });
        if (laplacian.has_value() == false)
        {
            maxError = std::numeric_limits<double>::infinity();
            break;
        }
        maxError = std::max(maxError, std::abs(*laplacian + std::cos(p[0])));
    }
    boundary[0] = { { GridBoundaryType::Dirichlet, 1.0 }, { GridBoundaryType::Dirichlet, 1.0 } };
    const auto lower = Gradient(geometry, cells.View(), boundary, GridAxis::X, {});
    const auto upper = Gradient(geometry, cells.View(), boundary, GridAxis::X, { count, 0, 0 });
    const auto infinity = std::numeric_limits<double>::infinity();
    return { maxError, std::max(std::abs(lower.value_or(infinity)), std::abs(upper.value_or(infinity))) };
}
} // namespace

namespace
{
template <typename TSample>
MacVelocity SampleMacVelocity(const GridGeometry& geometry, const TSample& sample)
{
    MacVelocity velocity;
    for (std::size_t axis = 0; axis < velocity.size(); ++axis)
    {
        const auto field = SampleField(geometry, GridPlacement::FaceCentered, static_cast<GridAxis>(axis),
            [&](GridIndex index, GridPosition position) { return sample(axis, index, position); });
        velocity[axis] = field.m_Values;
    }
    return velocity;
}

bool VerifyMacProjection()
{
    const auto geometry = *GridGeometry::Create({}, { 0.25, 0.5, 0.75 }, { 5, 4, 2 });
    const auto initial = SampleMacVelocity(geometry, [](std::size_t axis, GridIndex index, GridPosition position)
    {
        return std::sin(position[axis]) + 0.1 * index[(axis + 1) % 3];
    });
    MacBoundary boundary{};
    boundary[1] = { { MacBoundaryType::Periodic }, { MacBoundaryType::Periodic } };
    LinearWorkspace workspace;
    const auto closed = ProjectMacVelocity(geometry, boundary, initial, { 500, 1e-12 }, workspace);
    if (closed.has_value() == false || closed->m_DivergenceBefore < 1.0 || closed->m_DivergenceAfter > 1e-9 ||
        closed->m_PressureImpulse.front() != 0.0)
    {
        return false;
    }
    const auto x = *GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::X);
    const auto y = *GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::Y);
    const auto z = *GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::Z);
    for (std::uint32_t k = 0; k < 2; ++k)
    {
        for (std::uint32_t j = 0; j < 4; ++j)
        {
            if (closed->m_Velocity[0][*x.FindIndex({ 0, j, k })] != 0.0 ||
                closed->m_Velocity[0][*x.FindIndex({ 5, j, k })] != 0.0)
            {
                return false;
            }
        }
        for (std::uint32_t i = 0; i < 5; ++i)
        {
            if (closed->m_Velocity[1][*y.FindIndex({ i, 0, k })] != closed->m_Velocity[1][*y.FindIndex({ i, 4, k })])
            {
                return false;
            }
        }
    }
    for (std::uint32_t j = 0; j < 4; ++j)
    {
        for (std::uint32_t i = 0; i < 5; ++i)
        {
            if (closed->m_Velocity[2][*z.FindIndex({ i, j, 0 })] != 0.0 ||
                closed->m_Velocity[2][*z.FindIndex({ i, j, 2 })] != 0.0)
            {
                return false;
            }
        }
    }
    boundary[0].m_Upper = { MacBoundaryType::FreeSurface, 2.0 };
    const auto still = SampleMacVelocity(geometry, [](std::size_t, GridIndex, GridPosition) { return 0.0; });
    const auto open = ProjectMacVelocity(geometry, boundary, still, { 500, 1e-12 }, workspace);
    std::printf("MAC projection: divergence L2 %.9g -> %.9g\n", closed->m_DivergenceBefore, closed->m_DivergenceAfter);
    return open.has_value() && open->m_DivergenceAfter < 1e-9 &&
        std::all_of(open->m_PressureImpulse.begin(), open->m_PressureImpulse.end(),
            [](double pressure) { return std::abs(pressure - 2.0) < 1e-9; });
}

MacBoundary PeriodicMacBoundary()
{
    MacBoundary boundary{};
    boundary.fill({ { MacBoundaryType::Periodic }, { MacBoundaryType::Periodic } });
    return boundary;
}

bool VerifyMacAdvection()
{
    const auto geometry = *GridGeometry::Create({}, { 0.25, 0.5, 0.75 }, { 4, 3, 2 });
    const auto initial = SampleMacVelocity(geometry, [](std::size_t axis, GridIndex index, GridPosition)
    {
        if (axis == 0)
        {
            return 1.0;
        }
        return axis == 1 ? static_cast<double>(index[0]) : 0.0;
    });
    const auto moved = AdvectMacVelocity(geometry, PeriodicMacBoundary(), initial, 0.25);
    const auto expected = SampleMacVelocity(geometry, [](std::size_t axis, GridIndex index, GridPosition)
    {
        if (axis == 0)
        {
            return 1.0;
        }
        return axis == 1 ? static_cast<double>((index[0] + 3) % 4) : 0.0;
    });
    const auto halfStep = AdvectMacVelocity(geometry, PeriodicMacBoundary(), initial, 0.125);
    if (moved.has_value() == false || *moved != expected || halfStep.has_value() == false)
    {
        return false;
    }
    for (std::size_t axis = 0; axis < initial.size(); ++axis)
    {
        for (std::size_t i = 0; i < initial[axis].size(); ++i)
        {
            if ((*halfStep)[axis][i] != 0.5 * (initial[axis][i] + expected[axis][i]))
            {
                return false;
            }
        }
    }
    return AdvectMacVelocity(geometry, PeriodicMacBoundary(), initial, std::numeric_limits<double>::max()).has_value() == false;
}

double TaylorGreenError(std::uint32_t count)
{
    constexpr double viscosity = 0.1;
    constexpr double duration = 0.2;
    const auto geometry = *GridGeometry::Create({}, { 2.0 * std::numbers::pi / count, 2.0 * std::numbers::pi / count, 1.0 },
        { count, count, 1 });
    const auto initial = SampleMacVelocity(geometry, [](std::size_t axis, GridIndex index, GridPosition p)
    {
        const auto x = axis == 0 && index[0] == 0 ? 0.0 : p[0];
        if (axis == 0)
        {
            return std::sin(x) * std::cos(p[1]);
        }
        return axis == 1 ? -std::cos(p[0]) * std::sin(p[1]) : 0.0;
    });
    auto velocity = initial;
    const auto steps = count * count / 4;
    const auto boundary = PeriodicMacBoundary();
    if (DiffuseMacVelocity(geometry, boundary, velocity, duration, 100.0).has_value())
    {
        return std::numeric_limits<double>::infinity();
    }
    for (std::uint32_t step = 0; step < steps; ++step)
    {
        auto next = DiffuseMacVelocity(geometry, boundary, velocity, duration / steps, viscosity);
        if (next.has_value() == false)
        {
            return std::numeric_limits<double>::infinity();
        }
        velocity = std::move(*next);
    }
    const double decay = std::exp(-2.0 * viscosity * duration);
    double error = 0.0;
    for (std::size_t axis = 0; axis < velocity.size(); ++axis)
    {
        for (std::size_t i = 0; i < velocity[axis].size(); ++i)
        {
            error = std::max(error, std::abs(velocity[axis][i] - decay * initial[axis][i]));
        }
    }
    return error;
}
} // namespace

namespace
{
bool VerifySparseHalo()
{
    constexpr std::array tiles{ GridIndex{ 0, 0, 0 }, GridIndex{ 1, 0, 0 } };
    constexpr std::array duplicates{ GridIndex{}, GridIndex{} };
    auto grid = SparseTileGrid::Create({ 24, 8, 8 }, tiles);
    std::array<SparseTileGrid::TileValues, 2> laplacian{};
    const std::size_t lastX = 7;
    if (grid.has_value() == false || SparseTileGrid::Create({ 24, 8, 8 }, duplicates).has_value() ||
        grid->Set({ 16, 0, 0 }, 1.0) || grid->Sample({ 16, 0, 0 }) != 0.0 ||
        grid->Set({ 8, 0, 0 }, 3.0) == false || grid->ApplyLaplacian({ 1.0, 2.0, 4.0 }, laplacian) == false ||
        laplacian[0][lastX] != 3.0 || laplacian[1][0] != -7.875 ||
        grid->Set({ 8, 0, 0 }, 0.0) == false || grid->ApplyLaplacian({ 1.0, 2.0, 4.0 }, laplacian) == false)
    {
        return false;
    }
    return laplacian[0][lastX] == 0.0;
}

bool VerifySparseTileMutation()
{
    constexpr auto width = SparseTileGrid::TileWidth;
    constexpr GridIndex left{};
    constexpr GridIndex right{ 1, 0, 0 };
    constexpr GridIndex outside{ 2, 0, 0 };
    constexpr GridIndex firstRightCell{ width, 0, 0 };
    constexpr GridIndex lastLeftCell{ width - 1, 0, 0 };
    constexpr std::array initial{ right, left };
    auto sparse = SparseTileGrid::Create({ 2 * width, width, width }, initial);
    if (sparse.has_value() == false || sparse->Set(firstRightCell, 3.0) == false ||
        sparse->Set(lastLeftCell, 2.0) == false || sparse->AddTile(right) || sparse->AddTile(outside) ||
        sparse->RemoveTile(outside) || std::ranges::equal(sparse->GetActiveTiles(), initial) == false ||
        sparse->Sample(firstRightCell) != 3.0 || sparse->Sample(lastLeftCell) != 2.0)
    {
        return false;
    }

    constexpr GridPosition spacing{ 1.0, 1.0, 1.0 };
    std::array<SparseTileGrid::TileValues, 2> output{};
    // 右タイルを削除する前に halo を埋め、次の演算で古い右隣の値が消えることを確認する。
    if (sparse->ApplyLaplacian(spacing, output) == false || output[1][width - 1] != -9.0 ||
        sparse->RemoveTile(right) == false || sparse->RemoveTile(right) ||
        std::ranges::equal(sparse->GetActiveTiles(), std::array<GridIndex, 1>{ left }) == false ||
        sparse->Sample(firstRightCell) != 0.0 || sparse->Sample(lastLeftCell) != 2.0 ||
        sparse->ApplyLaplacian(spacing, std::span(output).first(1)) == false || output[0][width - 1] != -12.0 ||
        sparse->AddTile(right) == false ||
        std::ranges::equal(sparse->GetActiveTiles(), std::array{ left, right }) == false ||
        sparse->Sample(firstRightCell) != 0.0 || sparse->ApplyLaplacian(spacing, output) == false ||
        output[0][width - 1] != -12.0 || output[1][0] != 2.0)
    {
        return false;
    }
    return sparse->RemoveTile(left) && sparse->RemoveTile(right) && sparse->GetActiveTiles().empty() &&
        sparse->ApplyLaplacian(spacing, {}) && sparse->AddTile(left) && sparse->Sample(lastLeftCell) == 0.0;
}

bool VerifySparseTilePool()
{
    constexpr GridIndex first{};
    constexpr GridIndex distant{ 124999, 124999, 124999 };
    constexpr GridIndex last{ 999999, 999999, 999999 };
    const std::array tiles{ first, distant };
    auto grid = SparseTileGrid::Create({ 1000000, 1000000, 1000000 }, tiles);
    if (grid.has_value() == false || grid->Set(last, 9.0) == false ||
        grid->Set(first, 3.0) == false || grid->GetIndexStorageBytes() > 4096)
    {
        return false;
    }
    const auto bytes = grid->GetTileStorageBytes();
    for (std::size_t i = 0; i < 32; ++i)
    {
        if (grid->RemoveTile(distant) == false || grid->AddTile(distant) == false ||
            grid->GetTileStorageBytes() != bytes || grid->Sample(last) != 0.0 ||
            grid->Sample(first) != 3.0 || grid->Set(last, 9.0) == false)
        {
            return false;
        }
    }

    // コピーは独立した索引とプールを持ち、移動後も索引が借りる Allocator のアドレスは変わらない。
    auto copy = *grid;
    auto moved = std::move(copy);
    std::array<SparseTileGrid::TileValues, 2> output{};
    return moved.RemoveTile(first) && moved.Sample(last) == 9.0 &&
        moved.ApplyLaplacian({ 1.0, 1.0, 1.0 }, std::span(output).first(1)) &&
        output[0].back() == -54.0 && grid->Sample(first) == 3.0 && grid->Sample(last) == 9.0;
}

bool VerifySparseMacProjection()
{
    constexpr auto width = SparseTileGrid::TileWidth;
    constexpr GridPosition spacing{ 0.5, 1.0, 2.0 };
    constexpr GridPosition flow{ 0.5, -0.25, 0.125 };
    constexpr GridIndex centerTile{};
    constexpr std::array<GridIndex, 4> tiles{{ { 1, 0, 0 }, centerTile, { 0, 1, 0 }, { 0, 0, 1 } }};
    auto grid = SparseTileGrid::Create({ 2 * width, 2 * width, 2 * width }, tiles);
    if (grid.has_value() == false)
    {
        return false;
    }
    const auto verify = [&](bool hasSharedFaces)
    {
        const auto active = grid->GetActiveTiles();
        auto pressure = *grid;
        std::vector<double> expectedPressure;
        for (const auto& tile : active)
        {
            for (std::uint32_t z = 0; z < width; ++z)
            {
                for (std::uint32_t y = 0; y < width; ++y)
                {
                    for (std::uint32_t x = 0; x < width; ++x)
                    {
                        const GridIndex cell{ tile[0] * width + x, tile[1] * width + y, tile[2] * width + z };
                        const double impulse = 0.125 * (1.0 + cell[0] + 2.0 * cell[1] + 3.0 * cell[2]);
                        expectedPressure.push_back(impulse);
                        if (pressure.Set(cell, impulse) == false ||
                            grid->Set(cell, 1.0 + cell[0] + 2.0 * cell[1] + 3.0 * cell[2]) == false)
                        {
                            return false;
                        }
                    }
                }
            }
        }
        std::vector<SparseTileGrid::FaceTileValues> predicted(active.size());
        std::vector<SparseTileGrid::FaceTileValues> uniform(active.size());
        if (pressure.ApplyGradient(spacing, predicted) == false)
        {
            return false;
        }
        for (std::size_t tile = 0; tile < active.size(); ++tile)
        {
            for (std::size_t axis = 0; axis < flow.size(); ++axis)
            {
                uniform[tile][axis].fill(flow[axis]);
                for (auto& value : predicted[tile][axis])
                {
                    value += flow[axis];
                }
            }
        }
        const auto original = predicted;
        LinearWorkspace workspace;
        constexpr LinearSolveOptions options{ 500, 1e-11 };
        const auto projected = ProjectSparseMacVelocity(*grid, spacing, predicted, options, workspace);
        if (projected.has_value() == false || predicted != original ||
            projected->m_DivergenceBefore <= 1.0 || projected->m_DivergenceAfter > 1e-8 ||
            projected->m_PressureImpulse.size() != expectedPressure.size())
        {
            return false;
        }
        for (std::size_t i = 0; i < expectedPressure.size(); ++i)
        {
            if (std::abs(projected->m_PressureImpulse[i] - expectedPressure[i]) > 1e-8)
            {
                return false;
            }
        }
        for (std::size_t tile = 0; tile < active.size(); ++tile)
        {
            for (std::size_t axis = 0; axis < flow.size(); ++axis)
            {
                if (std::ranges::any_of(projected->m_Velocity[tile][axis],
                    [target = flow[axis]](double value) { return std::abs(value - target) > 1e-8; }))
                {
                    return false;
                }
            }
        }
        std::printf("Sparse MAC projection: tiles=%zu divergence L2 %.9g -> %.9g\n", active.size(),
            projected->m_DivergenceBefore, projected->m_DivergenceAfter);

        // 再投影の入力検証が、補正後の共有面が両側で一致することも確認する。
        if (ProjectSparseMacVelocity(*grid, spacing, projected->m_Velocity, { 500, 1e-8, 1e-8 }, workspace).has_value() == false ||
            ProjectSparseMacVelocity(*grid, spacing, predicted, { 1, 1e-14 }, workspace).has_value() ||
            ProjectSparseMacVelocity(*grid, spacing, std::span(predicted).first(active.size() - 1), options, workspace).has_value())
        {
            return false;
        }
        if (hasSharedFaces)
        {
            // 最初のタイルは {1,0,0}。その負側 X 面には原点タイルの正側面が接する。
            predicted.front()[0][0] += 1.0;
            if (ProjectSparseMacVelocity(*grid, spacing, predicted, options, workspace).has_value())
            {
                return false;
            }
            predicted = original;
        }
        predicted.back()[2].back() = std::numeric_limits<double>::infinity();
        if (ProjectSparseMacVelocity(*grid, spacing, predicted, options, workspace).has_value())
        {
            return false;
        }

        std::vector<SparseTileGrid::TileValues> actual(active.size());
        std::vector<SparseTileGrid::TileValues> expected(active.size());
        if (grid->AdvectScalar(spacing, 0.5, projected->m_Velocity, actual) == false ||
            grid->AdvectScalar(spacing, 0.5, uniform, expected) == false)
        {
            return false;
        }
        for (std::size_t tile = 0; tile < active.size(); ++tile)
        {
            for (std::size_t cell = 0; cell < actual[tile].size(); ++cell)
            {
                if (std::abs(actual[tile][cell] - expected[tile][cell]) > 1e-7)
                {
                    return false;
                }
            }
        }
        return true;
    };

    return verify(true) && grid->RemoveTile(centerTile) && verify(false) &&
        grid->AddTile(centerTile) && verify(true);
}

bool VerifySparsePoisson()
{
    constexpr auto width = SparseTileGrid::TileWidth;
    constexpr auto size = 3 * width;
    constexpr GridPosition spacing{ 0.5, 1.0, 2.0 };
    constexpr GridIndex removed{ 0, 0, 0 };
    constexpr std::array<GridIndex, 5> tiles{{ { 1, 0, 0 }, removed, { 0, 1, 0 }, { 0, 0, 1 }, { 2, 2, 2 } }};
    auto grid = SparseTileGrid::Create({ size, size, size }, tiles);
    const auto geometry = GridGeometry::Create({}, spacing, { size + 2, size + 2, size + 2 });
    if (grid.has_value() == false || geometry.has_value() == false)
    {
        return false;
    }
    const auto original = SparsePoissonOperator::Create(*grid, spacing);
    if (original.has_value() == false || SparsePoissonOperator::Create(*grid, { 0.0, 1.0, 2.0 }).has_value() ||
        SparsePoissonOperator::Create(*grid, { std::numeric_limits<double>::min(), 1.0, 2.0 }).has_value())
    {
        return false;
    }

    const auto verify = [&](const SparsePoissonOperator& op)
    {
        const auto active = op.GetActiveTiles();
        if (op.IsSymmetricPositiveDefinite() == false || op.GetSize() != active.size() * SparseTileGrid::SamplesPerTile)
        {
            return false;
        }

        // Dense 参照にゼロの1セル層を足し、Sparse の外周面も隣接セルによる内部差分と比較する。
        const auto field = SampleField(*geometry, GridPlacement::CellCentered, std::nullopt,
            [&](GridIndex cell, GridPosition)
            {
                if (std::ranges::any_of(cell, [](std::uint32_t value) { return value == 0 || value > size; }))
                {
                    return 0.0;
                }
                const GridIndex tile{ (cell[0] - 1) / width, (cell[1] - 1) / width, (cell[2] - 1) / width };
                return std::ranges::find(active, tile) != active.end() ? 1.0 + cell[0] - 2.0 * cell[1] + 3.0 * cell[2] : 0.0;
            });
        const auto view = field.View();
        std::vector<double> expected(op.GetSize());
        std::vector<double> rhs(op.GetSize());
        std::size_t cell = 0;
        for (const auto& tile : active)
        {
            for (std::uint32_t z = 0; z < width; ++z)
            {
                for (std::uint32_t y = 0; y < width; ++y)
                {
                    for (std::uint32_t x = 0; x < width; ++x)
                    {
                        const GridIndex index{ tile[0] * width + x + 1, tile[1] * width + y + 1, tile[2] * width + z + 1 };
                        const auto laplacian = Laplacian(*geometry, view, {}, index);
                        if (laplacian.has_value() == false)
                        {
                            return false;
                        }
                        expected[cell] = *view.TryGet(index);
                        rhs[cell++] = -*laplacian;
                    }
                }
            }
        }

        std::vector<double> product(op.GetSize());
        if (op.GetDiagonal(product) == false ||
            std::ranges::any_of(product, [](double value) { return value != 10.5; }) ||
            op.Apply(expected, product) == false || product != rhs ||
            op.Apply(product, product) || product != rhs)
        {
            return false;
        }

        std::vector<double> probe(op.GetSize());
        for (std::size_t i = 0; i < probe.size(); ++i)
        {
            probe[i] = static_cast<double>(i % 19) - 9.0;
        }
        if (op.Apply(probe, product) == false ||
            std::inner_product(expected.begin(), expected.end(), product.begin(), 0.0) !=
            std::inner_product(probe.begin(), probe.end(), rhs.begin(), 0.0) ||
            std::inner_product(probe.begin(), probe.end(), product.begin(), 0.0) <= 0.0)
        {
            return false;
        }

        std::vector<double> solution(op.GetSize());
        LinearWorkspace workspace;
        constexpr LinearSolveOptions options{ 500, 1e-11 };
        const auto solved = SolveStatic<LinearMethod::JacobiPreconditionedCG>(op, rhs, solution, options, workspace);
        if (solved.m_Status != LinearStatus::Converged || op.Apply(solution, product) == false)
        {
            return false;
        }
        for (std::size_t i = 0; i < solution.size(); ++i)
        {
            if (std::abs(solution[i] - expected[i]) > 1e-7)
            {
                return false;
            }
            product[i] = rhs[i] - product[i];
        }
        return LinearNorm(product) <= options.m_RelativeTolerance * LinearNorm(rhs);
    };

    if (verify(*original) == false || grid->RemoveTile(removed) == false)
    {
        return false;
    }
    const auto reduced = SparsePoissonOperator::Create(*grid, spacing);
    if (reduced.has_value() == false || std::ranges::equal(reduced->GetActiveTiles(), grid->GetActiveTiles()) == false ||
        verify(*reduced) == false || grid->AddTile(removed) == false)
    {
        return false;
    }
    const auto reordered = SparsePoissonOperator::Create(*grid, spacing);
    return reordered.has_value() && std::ranges::equal(reordered->GetActiveTiles(), grid->GetActiveTiles()) &&
        std::ranges::equal(original->GetActiveTiles(), tiles) && reordered->GetActiveTiles().back() == removed &&
        verify(*reordered) && verify(*original);
}

bool VerifySparseAdvection()
{
    constexpr auto width = SparseTileGrid::TileWidth;
    constexpr auto extent = 2 * width;
    constexpr GridPosition spacing{ 0.5, 1.0, 2.0 };
    // 最初の出力セルを3軸の共有境界に置き、斜め隣接タイルの角を読む。
    constexpr std::array<GridIndex, 8> tiles{{ { 1, 1, 1 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 },
        { 1, 1, 0 }, { 0, 1, 1 }, { 1, 0, 1 }, { 0, 0, 0 } }};
    auto sparse = SparseTileGrid::Create({ extent, extent, extent }, tiles);
    const auto geometry = GridGeometry::Create({}, spacing, { extent + 2, extent + 2, extent + 2 });
    if (sparse.has_value() == false || geometry.has_value() == false)
    {
        return false;
    }
    const auto initial = [](GridIndex cell)
    {
        return 1.0 + cell[0] + 2.0 * cell[1] + 3.0 * cell[2];
    };
    for (std::uint32_t z = 0; z < extent; ++z)
    {
        for (std::uint32_t y = 0; y < extent; ++y)
        {
            for (std::uint32_t x = 0; x < extent; ++x)
            {
                const GridIndex cell{ x, y, z };
                if (sparse->Set(cell, initial(cell)) == false)
                {
                    return false;
                }
            }
        }
    }

    const auto verify = [&](bool hasOriginalCorner, double speedScale, double dt)
    {
        const auto active = sparse->GetActiveTiles();
        std::vector<SparseTileGrid::FaceTileValues> velocity(active.size());
        for (auto& faces : velocity)
        {
            for (std::size_t axis = 0; axis < spacing.size(); ++axis)
            {
                GridIndex end{ width, width, width };
                ++end[axis];
                std::size_t face = 0;
                // 向かい合う面に逆符号のずれを足し、中心平均が既知の速度に戻ることを確認する。
                for (std::uint32_t z = 0; z < end[2]; ++z)
                {
                    for (std::uint32_t y = 0; y < end[1]; ++y)
                    {
                        for (std::uint32_t x = 0; x < end[0]; ++x)
                        {
                            const GridIndex local{ x, y, z };
                            const double offset = local[axis] % 2 == 0 ? 0.25 : -0.25;
                            faces[axis][face++] = (speedScale + offset) * spacing[axis];
                        }
                    }
                }
            }
        }
        std::vector<SparseTileGrid::TileValues> output(active.size());
        if (sparse->AdvectScalar(spacing, dt, velocity, output) == false)
        {
            return false;
        }

        // Dense の端クランプをゼロ背景に合わせるため、外周にゼロの1セル層を持つ。
        const auto dense = SampleField(*geometry, GridPlacement::CellCentered, std::nullopt,
            [&](GridIndex index, GridPosition)
            {
                if (std::ranges::any_of(index, [](std::uint32_t i) { return i == 0 || i > extent; }))
                {
                    return 0.0;
                }
                const GridIndex cell{ index[0] - 1, index[1] - 1, index[2] - 1 };
                if (hasOriginalCorner == false && cell[0] < width && cell[1] < width && cell[2] < width)
                {
                    return 0.0;
                }
                return initial(cell);
            });
        const auto view = dense.View();
        const double shift = speedScale * dt;
        for (std::size_t tile = 0; tile < active.size(); ++tile)
        {
            const auto& position = active[tile];
            const GridPosition start{ position[0] * width + 1.5 - shift, position[1] * width + 1.5 - shift,
                position[2] * width + 1.5 - shift };
            std::size_t cell = 0;
            for (std::uint32_t z = 0; z < width; ++z)
            {
                for (std::uint32_t y = 0; y < width; ++y)
                {
                    for (std::uint32_t x = 0; x < width; ++x)
                    {
                        const auto expected = SampleGridTrilinear(view, { start[0] + x, start[1] + y, start[2] + z }, {});
                        if (expected.has_value() == false || output[tile][cell++] != *expected)
                        {
                            return false;
                        }
                    }
                }
            }
        }

        const auto expected = output;
        const GridPosition invalidSpacing{ 0.5, 0.0, 2.0 };
        if (sparse->AdvectScalar(invalidSpacing, dt, velocity, output) ||
            sparse->AdvectScalar(spacing, -1.0, velocity, output) ||
            sparse->AdvectScalar(spacing, dt, std::span(velocity).first(velocity.size() - 1), output) ||
            sparse->AdvectScalar(spacing, dt, velocity, std::span(output).first(output.size() - 1)))
        {
            return false;
        }
        // 最終セルの上側 Z 面で出発点をオーバーフローさせ、途中の結果が公開されないことを確認する。
        velocity.back()[2].back() = std::numeric_limits<double>::max();
        return sparse->AdvectScalar(spacing, 8.0, velocity, output) == false && output == expected;
    };

    return verify(true, 1.0, 0.0) && verify(true, 1.0, 0.5) && verify(true, -1.0, 0.5) &&
        verify(true, 1.0, 9.5) && sparse->RemoveTile(tiles.back()) && verify(false, 1.0, 0.5) &&
        sparse->AddTile(tiles.back()) && verify(false, 1.0, 0.5);
}

bool VerifySparseDifferential()
{
    constexpr auto width = SparseTileGrid::TileWidth;
    constexpr GridPosition spacing{ 0.5, 1.0, 2.0 };
    constexpr GridIndex extent{ 2 * width, 2 * width, 2 * width };
    constexpr std::array<GridIndex, 4> tiles{{ { 1, 0, 0 }, { 0, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }};
    auto sparse = SparseTileGrid::Create(extent, tiles);
    // Dense の比較格子にゼロのセルを1層足し、外周面も内部差分で比較する。
    const auto geometry = GridGeometry::Create({}, spacing, { 2 * width + 2, 2 * width + 2, 2 * width + 2 });
    if (sparse.has_value() == false || geometry.has_value() == false)
    {
        return false;
    }

    for (const auto& tile : tiles)
    {
        for (std::uint32_t z = 0; z < width; ++z)
        {
            for (std::uint32_t y = 0; y < width; ++y)
            {
                for (std::uint32_t x = 0; x < width; ++x)
                {
                    const GridIndex cell{ tile[0] * width + x, tile[1] * width + y, tile[2] * width + z };
                    if (sparse->Set(cell, 1.0 + cell[0] * cell[0] + 2.0 * cell[1] + 3.0 * cell[2]) == false)
                    {
                        return false;
                    }
                }
            }
        }
    }

    const auto verify = [&]()
    {
        const auto active = sparse->GetActiveTiles();
        const auto scalar = SampleField(*geometry, GridPlacement::CellCentered, std::nullopt,
            [&](GridIndex cell, GridPosition)
            {
                if (std::ranges::any_of(cell, [](std::uint32_t value) { return value == 0; }))
                {
                    return 0.0;
                }
                return sparse->Sample({ cell[0] - 1, cell[1] - 1, cell[2] - 1 });
            });
        const auto scalarView = scalar.View();
        const GridBoundary boundary{};
        const auto makeFaces = [&](GridAxis axis)
        {
            return SampleField(*geometry, GridPlacement::FaceCentered, axis,
                [&](GridIndex face, GridPosition)
                {
                    return Gradient(*geometry, scalarView, boundary, axis, face)
                        .value_or(std::numeric_limits<double>::quiet_NaN());
                });
        };
        const auto xFaces = makeFaces(GridAxis::X);
        const auto yFaces = makeFaces(GridAxis::Y);
        const auto zFaces = makeFaces(GridAxis::Z);
        const VectorGridView denseFaces{ xFaces.View(), yFaces.View(), zFaces.View() };

        std::vector<SparseTileGrid::FaceTileValues> faces(active.size());
        std::vector<SparseTileGrid::TileValues> divergence(active.size());
        if (sparse->ApplyGradient(spacing, faces) == false || sparse->ApplyDivergence(spacing, faces, divergence) == false)
        {
            return false;
        }

        double volumeIntegral = 0.0;
        double boundaryFlux = 0.0;
        const double volume = spacing[0] * spacing[1] * spacing[2];
        for (std::size_t tile = 0; tile < active.size(); ++tile)
        {
            const auto& position = active[tile];
            const GridIndex start{ position[0] * width + 1, position[1] * width + 1, position[2] * width + 1 };
            for (std::size_t axis = 0; axis < spacing.size(); ++axis)
            {
                GridIndex end{ width, width, width };
                ++end[axis];
                auto lower = position;
                auto upper = position;
                --lower[axis]; // unsigned の領域外座標は active に存在しない。
                ++upper[axis];
                const bool hasLower = std::ranges::find(active, lower) != active.end();
                const bool hasUpper = std::ranges::find(active, upper) != active.end();
                const double area = volume / spacing[axis];
                std::size_t sample = 0;
                for (std::uint32_t z = 0; z < end[2]; ++z)
                {
                    for (std::uint32_t y = 0; y < end[1]; ++y)
                    {
                        for (std::uint32_t x = 0; x < end[0]; ++x)
                        {
                            const GridIndex local{ x, y, z };
                            const GridIndex face{ start[0] + x, start[1] + y, start[2] + z };
                            const double actual = faces[tile][axis][sample++];
                            // 共有面の両方のコピーを同じ Dense 面と比較する。
                            if (actual != *denseFaces[axis].TryGet(face))
                            {
                                return false;
                            }
                            if (local[axis] == 0 && hasLower == false)
                            {
                                boundaryFlux -= actual * area;
                            }
                            if (local[axis] == width && hasUpper == false)
                            {
                                boundaryFlux += actual * area;
                            }
                        }
                    }
                }
            }
            std::size_t sample = 0;
            for (std::uint32_t z = 0; z < width; ++z)
            {
                for (std::uint32_t y = 0; y < width; ++y)
                {
                    for (std::uint32_t x = 0; x < width; ++x)
                    {
                        const auto expected = Divergence(*geometry, denseFaces, { start[0] + x, start[1] + y, start[2] + z });
                        const double actual = divergence[tile][sample++];
                        if (expected.has_value() == false || actual != *expected)
                        {
                            return false;
                        }
                        volumeIntegral += actual * volume;
                    }
                }
            }
        }

        const auto originalFaces = faces;
        const auto originalDivergence = divergence;
        const GridPosition invalidSpacing{ 0.5, std::numeric_limits<double>::infinity(), 2.0 };
        return volumeIntegral == boundaryFlux &&
            sparse->ApplyGradient(invalidSpacing, faces) == false &&
            sparse->ApplyGradient(spacing, std::span(faces).first(faces.size() - 1)) == false &&
            sparse->ApplyDivergence(invalidSpacing, faces, divergence) == false &&
            sparse->ApplyDivergence(spacing, std::span(faces).first(faces.size() - 1), divergence) == false &&
            sparse->ApplyDivergence(spacing, faces, std::span(divergence).first(divergence.size() - 1)) == false &&
            faces == originalFaces && divergence == originalDivergence;
    };

    return verify() && sparse->Set({ width, 1, 1 }, 7.0) && verify() &&
        sparse->RemoveTile(tiles[0]) && verify() && sparse->AddTile(tiles[0]) && verify();
}

bool VerifySparseDenseAgreement(bool useDynamicTiles)
{
    constexpr std::uint32_t width = SparseTileGrid::TileWidth;
    constexpr GridIndex extent{ 3 * width, 2 * width, 2 * width };
    constexpr GridPosition spacing{ 0.5, 1.0, 2.0 };
    // 座標順と異なる並びで、出力が activeTiles の入力順になることも確認する。
    constexpr std::array tiles{ GridIndex{ 0, 0, 1 }, GridIndex{ 1, 0, 0 },
        GridIndex{ 0, 1, 0 }, GridIndex{ 0, 0, 0 } };
    auto sparse = SparseTileGrid::Create(extent, useDynamicTiles ? std::span<const GridIndex>{} :
        std::span<const GridIndex>(tiles));
    const auto geometry = GridGeometry::Create({}, spacing, extent);
    if (sparse.has_value() == false || geometry.has_value() == false)
    {
        return false;
    }
    const auto layout = GridLayout::Create(*geometry, GridPlacement::CellCentered);
    if (layout.has_value() == false)
    {
        return false;
    }
    std::vector<double> values(layout->GetSampleCount(), 0.0);
    const auto dense = DenseGridView<double>::Create(values, *layout);
    if (dense.has_value() == false)
    {
        return false;
    }

    const auto visitTile = [&](const GridIndex& tile, const auto& visit)
    {
        std::size_t sample = 0;
        for (std::uint32_t z = 0; z < width; ++z)
        {
            for (std::uint32_t y = 0; y < width; ++y)
            {
                for (std::uint32_t x = 0; x < width; ++x)
                {
                    const GridIndex cell{ tile[0] * width + x, tile[1] * width + y, tile[2] * width + z };
                    if (visit(cell, sample) == false)
                    {
                        return false;
                    }
                    ++sample;
                }
            }
        }
        return true;
    };

    if (useDynamicTiles)
    {
        constexpr GridIndex removed{ 2, 0, 0 };
        if (sparse->AddTile(removed) == false)
        {
            return false;
        }
        for (const auto& tile : tiles)
        {
            if (sparse->AddTile(tile) == false)
            {
                return false;
            }
        }
        if (sparse->Set({ 2 * width, 0, 0 }, 9.0) == false || sparse->RemoveTile(removed) == false ||
            std::ranges::equal(sparse->GetActiveTiles(), tiles) == false)
        {
            return false;
        }
    }

    for (const auto& tile : tiles)
    {
        if (visitTile(tile, [&](const GridIndex& cell, std::size_t)
        {
            const double value = 1.0 + cell[0] + 2.0 * cell[1] + 3.0 * cell[2];
            *dense->TryGet(cell) = value;
            return sparse->Set(cell, value);
        }) == false)
        {
            return false;
        }
    }

    std::array<SparseTileGrid::TileValues, tiles.size()> output{};
    if (sparse->ApplyLaplacian(spacing, output) == false)
    {
        return false;
    }

    // Dense の inactive セルと領域外は、Sparse と同じゼロ背景を使う。
    const auto sample = [&](const GridIndex& cell)
    {
        const auto* pValue = dense->TryGet(cell);
        return pValue != nullptr ? *pValue : 0.0;
    };
    const auto matchesDense = [&]
    {
        for (std::size_t tile = 0; tile < tiles.size(); ++tile)
        {
            if (visitTile(tiles[tile], [&](const GridIndex& cell, std::size_t index)
            {
                double expected = 0.0;
                for (std::size_t axis = 0; axis < spacing.size(); ++axis)
                {
                    auto upper = cell;
                    ++upper[axis];
                    auto lower = cell;
                    double lowerValue = 0.0;
                    if (lower[axis] > 0)
                    {
                        --lower[axis];
                        lowerValue = sample(lower);
                    }
                    expected += (lowerValue + sample(upper) - 2.0 * sample(cell)) / (spacing[axis] * spacing[axis]);
                }
                return output[tile][index] == expected;
            }) == false)
            {
                return false;
            }
        }
        return true;
    };
    if (matchesDense() == false)
    {
        return false;
    }

    // 3軸の両側から境界値を変え、角の複数面と内部セルだけの更新も比較する。
    constexpr std::array changes{
        GridIndex{ width - 1, 1, 1 }, GridIndex{ width, 1, 1 },
        GridIndex{ 1, width - 1, 1 }, GridIndex{ 1, width, 1 },
        GridIndex{ 1, 1, width - 1 }, GridIndex{ 1, 1, width },
        GridIndex{ width - 1, width - 1, width - 1 }, GridIndex{ 2, 2, 2 } };
    for (const auto& cell : changes)
    {
        auto* pValue = dense->TryGet(cell);
        *pValue += 17.0;
        if (sparse->Set(cell, *pValue) == false || sparse->ApplyLaplacian(spacing, output) == false ||
            matchesDense() == false || sparse->ApplyLaplacian(spacing, output) == false || matchesDense() == false)
        {
            return false;
        }
    }

    const auto before = output;
    const double nonfinite = std::numeric_limits<double>::infinity();
    return sparse->ApplyLaplacian({ 0.0, 1.0, 2.0 }, output) == false &&
        sparse->ApplyLaplacian({ 0.5, nonfinite, 2.0 }, output) == false &&
        sparse->ApplyLaplacian(spacing, std::span(output).first(output.size() - 1)) == false &&
        output == before;
}

double AdaptiveMass(std::span<const double> coarse, std::span<const double> fine, std::size_t first, double width)
{
    const double before = std::accumulate(coarse.begin(), coarse.begin() + first, 0.0);
    const double after = std::accumulate(coarse.begin() + first + fine.size() / 2, coarse.end(), 0.0);
    return width * (before + after + 0.5 * std::accumulate(fine.begin(), fine.end(), 0.0));
}

bool VerifyAMRFluxRegister()
{
    AMRFluxRegister fluxRegister;
    std::array coarse{ 10.0, 30.0, 50.0 };
    const auto original = coarse;
    constexpr double volume = 2.0;

    // 各粗面の既適用流束を1回だけ記録し、細面とサブステップの寄与を複数回加える。
    if (fluxRegister.Accumulate(0, AMRInterfaceSide::Lower, 3.0, 2.0) == false ||
        fluxRegister.Accumulate(0, AMRInterfaceSide::Lower, 5.0) == false ||
        fluxRegister.Accumulate(2, AMRInterfaceSide::Upper, 4.0, 3.0) == false ||
        fluxRegister.Accumulate(2, AMRInterfaceSide::Upper, 6.0) == false ||
        fluxRegister.Accumulate(2, AMRInterfaceSide::Lower, 1.0) == false)
    {
        return false;
    }
    if (fluxRegister.Accumulate(0, AMRInterfaceSide::Lower, std::numeric_limits<double>::infinity()) ||
        fluxRegister.Reflux(coarse, 0.0) ||
        fluxRegister.Reflux(std::span(coarse).first(2), volume) || coarse != original)
    {
        return false;
    }
    constexpr std::array corrected{ 7.0, 30.0, 53.0 };
    if (fluxRegister.Reflux(coarse, volume) == false || coarse != corrected ||
        fluxRegister.Reflux(coarse, volume) == false || coarse != corrected)
    {
        return false;
    }

    // 後続セルの補正でオーバーフローしたときも、先行セルと蓄積を保持する。
    const double maxValue = std::numeric_limits<double>::max();
    if (fluxRegister.Accumulate(0, AMRInterfaceSide::Upper, 2.0) == false ||
        fluxRegister.Accumulate(2, AMRInterfaceSide::Upper, maxValue) == false ||
        fluxRegister.Accumulate(2, AMRInterfaceSide::Upper, maxValue))
    {
        return false;
    }
    return fluxRegister.Reflux(coarse, 0.5) == false && coarse == corrected &&
        fluxRegister.Reflux(coarse, volume) && coarse[0] == 8.0 && coarse[1] == 30.0 &&
        coarse[2] == 53.0 + maxValue / volume;
}

bool VerifyAMRFlux()
{
    const std::array linear{ 1.0, 2.0, 3.0 };
    std::array<double, 6> prolonged{};
    if (ProlongateAMR1D(linear, prolonged) == false ||
        prolonged != std::array{ 0.75, 1.25, 1.75, 2.25, 2.75, 3.25 })
    {
        return false;
    }
    std::array coarse{ 2.0, 0.0, 0.0 };
    std::array fine{ 0.0, 0.0 };
    const auto flux = AdvanceAMRDiffusion1D(coarse, fine, 1, 1.0, 1.0, 0.1);
    if (flux.has_value() == false || flux->m_Left <= 0.0 ||
        std::abs((fine[0] + fine[1]) * 0.5 - (flux->m_Left - flux->m_Right)) > 1e-12 ||
        std::abs(coarse[0] - (2.0 - flux->m_Left)) > 1e-12 ||
        std::abs(coarse[2] - flux->m_Right) > 1e-12 || std::abs(AdaptiveMass(coarse, fine, 1, 1.0) - 2.0) > 1e-12)
    {
        return false;
    }
    const auto oldCoarse = coarse;
    const auto oldFine = fine;
    return AdvanceAMRDiffusion1D(coarse, fine, 1, 1.0, 1.0, 0.3).has_value() == false &&
        coarse == oldCoarse && fine == oldFine;
}

bool VerifyAMRTransfer()
{
    constexpr std::array original{ 4.0, 1.0, 3.0 };
    std::array<double, 6> fine{};
    std::array<double, 3> coarse{};
    if (ProlongateAMR1D(original, fine) == false || RestrictAMR1D(fine, coarse) == false || coarse != original)
    {
        return false;
    }

    const auto initialFine = fine;
    const auto initialCoarse = coarse;
    auto nonfinite = fine;
    nonfinite.back() = std::numeric_limits<double>::infinity();
    const double maxValue = std::numeric_limits<double>::max();
    const std::array overflowing{ maxValue, -maxValue };
    if (ProlongateAMR1D(original, std::span(fine).first(5)) ||
        ProlongateAMR1D(overflowing, std::span(fine).first(4)) ||
        RestrictAMR1D(std::span(fine).first(4), coarse) ||
        RestrictAMR1D(nonfinite, coarse) || fine != initialFine || coarse != initialCoarse)
    {
        return false;
    }

    const auto patch = AMRPatch::Create(coarse, std::span(fine).first(4), 1);
    if (patch.has_value() == false || patch->GetFirstCoarseCell() != 1 || patch->GetPastCoarseCell() != coarse.size() ||
        AMRPatch::Create(coarse, std::span(fine).first(4), 2).has_value())
    {
        return false;
    }

    std::array shared{ 1.0, 2.0, 3.0, 4.0, 5.0 };
    const auto initialShared = shared;
    const auto sharedCoarse = std::span(shared).first(2);
    const auto sharedFine = std::span(shared).subspan(1, 4);
    return ProlongateAMR1D(sharedCoarse, sharedFine) == false &&
        RestrictAMR1D(sharedFine, sharedCoarse) == false && shared == initialShared;
}

bool VerifyAMRPatchFlux()
{
    constexpr double width = 0.5;
    constexpr double diffusivity = 0.5;
    constexpr double dt = 0.04;
    constexpr double tolerance = 1e-12;

    // 左端・内部・右端をそれぞれ検証する。被覆粗セルには古い値を残しておき、
    // 総量から除外され、更新後に対応する細セル平均で上書きされることを確認する。
    for (const std::size_t first : { 0, 1, 2 })
    {
        std::array coarse{ 0.0, 0.0, 0.0, 0.0 };
        std::array fine{ 1.0, 2.0, 3.0, 4.0 };
        const auto past = first + fine.size() / 2;
        std::fill(coarse.begin() + first, coarse.begin() + past, 100.0);
        const double initialMass = AdaptiveMass(coarse, fine, first, width);
        const double initialFineMass = width * 0.5 * std::accumulate(fine.begin(), fine.end(), 0.0);

        const auto flux = AdvanceAMRDiffusion1D(coarse, fine, first, width, diffusivity, dt);
        if (flux.has_value() == false)
        {
            return false;
        }
        const bool hasLeft = first > 0;
        const bool hasRight = past < coarse.size();
        // 細側から粗側への流れは左で負、右で正。物理端の流束はゼロ。
        if ((hasLeft ? flux->m_Left >= 0.0 : flux->m_Left != 0.0) ||
            (hasRight ? flux->m_Right <= 0.0 : flux->m_Right != 0.0))
        {
            return false;
        }
        if ((hasLeft && std::abs(coarse[first - 1] * width + flux->m_Left) > tolerance) ||
            (hasRight && std::abs(coarse[past] * width - flux->m_Right) > tolerance))
        {
            return false;
        }

        for (std::size_t cell = first; cell < past; ++cell)
        {
            const auto local = 2 * (cell - first);
            if (std::abs(coarse[cell] - 0.5 * (fine[local] + fine[local + 1])) > tolerance)
            {
                return false;
            }
        }
        const double fineMass = width * 0.5 * std::accumulate(fine.begin(), fine.end(), 0.0);
        if (std::abs(fineMass - initialFineMass - (flux->m_Left - flux->m_Right)) > tolerance ||
            std::abs(AdaptiveMass(coarse, fine, first, width) - initialMass) > tolerance)
        {
            return false;
        }

        const auto savedCoarse = coarse;
        const auto savedFine = fine;
        if (AdvanceAMRDiffusion1D(coarse, fine, first, width, diffusivity, 0.2).has_value() ||
            AdvanceAMRDiffusion1D(coarse, fine, coarse.size() - 1, width, diffusivity, dt).has_value() ||
            AdvanceAMRDiffusion1D(coarse, fine, std::numeric_limits<std::size_t>::max(), width, diffusivity, dt).has_value() ||
            AdvanceAMRDiffusion1D(coarse, std::span(fine).first(3), first, width, diffusivity, dt).has_value() ||
            coarse != savedCoarse || fine != savedFine)
        {
            return false;
        }
    }
    return true;
}

bool VerifyAMRDiffusion2D()
{
    constexpr AMRIndex2D extent{ 5, 4 };
    constexpr AMRIndex2D fineExtent{ 4, 4 };
    constexpr std::array width{ 0.5, 0.75 };
    constexpr double coarseArea = width[0] * width[1];
    constexpr double fineArea = coarseArea * 0.25;
    constexpr double tolerance = 1e-12;
    for (const AMRIndex2D first : { AMRIndex2D{ 1, 1 }, AMRIndex2D{ 0, 0 }, AMRIndex2D{ 3, 2 } })
    {
        std::array<double, 20> coarse{};
        std::array<double, 16> fine{};
        std::iota(fine.begin(), fine.end(), 1.0);
        const auto patch = AMRPatch2D::Create(coarse, extent, fine, fineExtent, first);
        if (patch.has_value() == false)
        {
            return false;
        }
        const auto past = patch->GetPastCoarseCell();
        for (std::size_t y = first[1]; y < past[1]; ++y)
        {
            for (std::size_t x = first[0]; x < past[0]; ++x)
            {
                coarse[x + extent[0] * y] = 100.0;
            }
        }
        const double initialMass = fineArea * std::accumulate(fine.begin(), fine.end(), 0.0);
        const auto flux = AdvanceAMRDiffusion2D(coarse, extent, fine, fineExtent, first, width, 0.5, 0.04);
        if (flux.has_value() == false)
        {
            return false;
        }
        double expectedFineChange = 0.0;
        for (std::size_t axis = 0; axis < extent.size(); ++axis)
        {
            const auto tangent = 1 - axis;
            const auto& direction = flux->m_Axes[axis];
            expectedFineChange += direction.m_Lower - direction.m_Upper;
            for (const bool isUpper : { false, true })
            {
                const bool isExterior = isUpper ? past[axis] == extent[axis] : first[axis] == 0;
                const double transfer = isUpper ? direction.m_Upper : -direction.m_Lower;
                if (isExterior ? transfer != 0.0 : transfer <= 0.0)
                {
                    return false;
                }
                if (isExterior)
                {
                    continue;
                }
                double gain = 0.0;
                AMRIndex2D neighbor{};
                neighbor[axis] = isUpper ? past[axis] : first[axis] - 1;
                for (std::size_t i = first[tangent]; i < past[tangent]; ++i)
                {
                    neighbor[tangent] = i;
                    gain += coarse[neighbor[0] + extent[0] * neighbor[1]] * coarseArea;
                }
                if (std::abs(gain - transfer) > tolerance)
                {
                    return false;
                }
            }
        }
        const double fineMass = fineArea * std::accumulate(fine.begin(), fine.end(), 0.0);
        double totalMass = fineMass;
        for (std::size_t y = 0; y < extent[1]; ++y)
        {
            for (std::size_t x = 0; x < extent[0]; ++x)
            {
                const double value = coarse[x + extent[0] * y];
                if (patch->Contains({ x, y }))
                {
                    const auto low = 2 * (x - first[0]) + 2 * (y - first[1]) * fineExtent[0];
                    const auto high = low + fineExtent[0];
                    const double mean = 0.25 * (fine[low] + fine[low + 1] + fine[high] + fine[high + 1]);
                    if (std::abs(value - mean) > tolerance)
                    {
                        return false;
                    }
                }
                else
                {
                    totalMass += value * coarseArea;
                }
            }
        }
        const auto savedCoarse = coarse;
        const auto savedFine = fine;
        if (std::abs(totalMass - initialMass) > tolerance || std::abs(fineMass - initialMass - expectedFineChange) > tolerance ||
            AdvanceAMRDiffusion2D(coarse, extent, fine, fineExtent, first, width, 0.5, 1.0).has_value() ||
            AdvanceAMRDiffusion2D(coarse, extent, fine, fineExtent, { extent[0], 0 }, width, 0.5, 0.04).has_value() ||
            AdvanceAMRDiffusion2D(coarse, extent, fine, { 3, 4 }, first, width, 0.5, 0.04).has_value() ||
            coarse != savedCoarse || fine != savedFine)
        {
            return false;
        }
    }
    return true;
}

double MeasureAMRDiffusion2D(std::size_t count)
{
    constexpr double duration = 0.02;
    const AMRIndex2D extent{ count, count };
    const AMRIndex2D first{ count / 4, count / 4 };
    const std::array width{ 1.0 / count, 2.0 / count };
    const auto steps = count * count / 4;
    const auto sample = [](double x, double y, double hx, double hy, double time)
    {
        const double thetaX = std::numbers::pi * hx * 0.5;
        const double thetaY = std::numbers::pi * hy * 0.25;
        return 2.0 + std::cos(std::numbers::pi * x) * std::cos(std::numbers::pi * y * 0.5) *
            (std::sin(thetaX) / thetaX) * (std::sin(thetaY) / thetaY) *
            std::exp(-1.25 * std::numbers::pi * std::numbers::pi * time);
    };
    std::vector<double> coarse(count * count);
    std::vector<double> fine(count * count);
    for (std::size_t y = 0; y < count; ++y)
    {
        for (std::size_t x = 0; x < count; ++x)
        {
            coarse[x + y * count] = sample((x + 0.5) * width[0], (y + 0.5) * width[1], width[0], width[1], 0.0);
            fine[x + y * count] = sample((first[0] + (x + 0.5) * 0.5) * width[0],
                (first[1] + (y + 0.5) * 0.5) * width[1], width[0] * 0.5, width[1] * 0.5, 0.0);
        }
    }
    const auto patch = AMRPatch2D::Create(coarse, extent, fine, extent, first);
    if (patch.has_value() == false)
    {
        return std::numeric_limits<double>::infinity();
    }
    for (std::size_t step = 0; step < steps; ++step)
    {
        if (AdvanceAMRDiffusion2D(coarse, extent, fine, extent, first, width, 1.0, duration / steps).has_value() == false)
        {
            return std::numeric_limits<double>::infinity();
        }
    }
    double error = 0.0;
    for (std::size_t y = 0; y < count; ++y)
    {
        for (std::size_t x = 0; x < count; ++x)
        {
            const auto idx = x + y * count;
            if (patch->Contains({ x, y }) == false)
            {
                error = std::max(error, std::abs(coarse[idx] -
                    sample((x + 0.5) * width[0], (y + 0.5) * width[1], width[0], width[1], duration)));
            }
            error = std::max(error, std::abs(fine[idx] -
                sample((first[0] + (x + 0.5) * 0.5) * width[0], (first[1] + (y + 0.5) * 0.5) * width[1],
                    width[0] * 0.5, width[1] * 0.5, duration)));
        }
    }
    return error;
}

bool VerifyAMRDiffusion3D()
{
    constexpr AMRIndex3D extent{ 5, 4, 4 };
    constexpr AMRIndex3D fineExtent{ 4, 4, 4 };
    constexpr auto coarsePlane = extent[0] * extent[1];
    constexpr auto finePlane = fineExtent[0] * fineExtent[1];
    constexpr std::array width{ 0.5, 0.75, 1.0 };
    constexpr double coarseVolume = width[0] * width[1] * width[2];
    constexpr double fineVolume = coarseVolume / 8.0;
    constexpr double tolerance = 1e-12;
    for (const AMRIndex3D first : { AMRIndex3D{ 1, 1, 1 }, AMRIndex3D{}, AMRIndex3D{ 3, 2, 2 } })
    {
        std::array<double, coarsePlane * extent[2]> coarse{};
        std::array<double, finePlane * fineExtent[2]> fine{};
        std::iota(fine.begin(), fine.end(), 1.0);
        const auto patch = AMRPatch3D::Create(coarse, extent, fine, fineExtent, first);
        if (patch.has_value() == false)
        {
            return false;
        }
        const auto past = patch->GetPastCoarseCell();
        for (std::size_t i = 0; i < coarse.size(); ++i)
        {
            if (patch->Contains({ i % extent[0], (i / extent[0]) % extent[1], i / coarsePlane }))
            {
                coarse[i] = 100.0;
            }
        }
        const double initialMass = fineVolume * std::accumulate(fine.begin(), fine.end(), 0.0);
        const auto flux = AdvanceAMRDiffusion3D(coarse, extent, fine, fineExtent, first, width, 0.5, 0.035);
        if (flux.has_value() == false)
        {
            return false;
        }
        double expectedFineChange = 0.0;
        for (std::size_t axis = 0; axis < extent.size(); ++axis)
        {
            const auto tangent = (axis + 1) % 3;
            const auto otherTangent = (axis + 2) % 3;
            const auto& direction = flux->m_Axes[axis];
            expectedFineChange += direction.m_Lower - direction.m_Upper;
            for (const bool isUpper : { false, true })
            {
                const bool isExterior = isUpper ? past[axis] == extent[axis] : first[axis] == 0;
                const double transfer = isUpper ? direction.m_Upper : -direction.m_Lower;
                if (isExterior ? transfer != 0.0 : transfer <= 0.0)
                {
                    return false;
                }
                if (isExterior)
                {
                    continue;
                }
                double gain = 0.0;
                AMRIndex3D neighbor{};
                neighbor[axis] = isUpper ? past[axis] : first[axis] - 1;
                for (auto j = first[otherTangent]; j < past[otherTangent]; ++j)
                {
                    neighbor[otherTangent] = j;
                    for (auto i = first[tangent]; i < past[tangent]; ++i)
                    {
                        neighbor[tangent] = i;
                        gain += coarse[neighbor[0] + extent[0] * neighbor[1] + coarsePlane * neighbor[2]] * coarseVolume;
                    }
                }
                if (std::abs(gain - transfer) > tolerance)
                {
                    return false;
                }
            }
        }

        const double fineMass = fineVolume * std::accumulate(fine.begin(), fine.end(), 0.0);
        double totalMass = fineMass;
        constexpr std::array<std::size_t, 8> childOffsets{
            0, 1, fineExtent[0], fineExtent[0] + 1,
            finePlane, finePlane + 1, finePlane + fineExtent[0], finePlane + fineExtent[0] + 1
        };
        for (std::size_t i = 0; i < coarse.size(); ++i)
        {
            const AMRIndex3D cell{ i % extent[0], (i / extent[0]) % extent[1], i / coarsePlane };
            if (patch->Contains(cell))
            {
                const auto low = 2 * ((cell[0] - first[0]) + fineExtent[0] * (cell[1] - first[1]) + finePlane * (cell[2] - first[2]));
                double average = 0.0;
                for (const auto offset : childOffsets)
                {
                    average += fine[low + offset] / 8.0;
                }
                if (std::abs(coarse[i] - average) > tolerance)
                {
                    return false;
                }
            }
            else
            {
                totalMass += coarse[i] * coarseVolume;
            }
        }

        const auto savedCoarse = coarse;
        const auto savedFine = fine;
        if (std::abs(totalMass - initialMass) > tolerance || std::abs(fineMass - initialMass - expectedFineChange) > tolerance ||
            AdvanceAMRDiffusion3D(coarse, extent, fine, fineExtent, first, width, 0.5, 1.0).has_value() ||
            AdvanceAMRDiffusion3D(coarse, extent, fine, fineExtent, { 0, 0, extent[2] }, width, 0.5, 0.035).has_value() ||
            AdvanceAMRDiffusion3D(coarse, extent, fine, { 3, 4, 4 }, first, width, 0.5, 0.035).has_value() ||
            coarse != savedCoarse || fine != savedFine)
        {
            return false;
        }
    }
    return true;
}

double MeasureAMRDiffusion3D(std::size_t count)
{
    constexpr double duration = 0.015;
    constexpr std::array length{ 1.0, 1.5, 2.0 };
    const AMRIndex3D extent{ count, count, count };
    const AMRIndex3D first{ count / 4, count / 4, count / 4 };
    const std::array width{ length[0] / count, length[1] / count, length[2] / count };
    const auto steps = count * count / 4;
    const auto sample = [&](const AMRIndex3D& cell, double scale, const AMRIndex3D& origin, double time)
    {
        double mode = 1.0;
        double eigenvalue = 0.0;
        for (std::size_t axis = 0; axis < extent.size(); ++axis)
        {
            const double wave = std::numbers::pi / length[axis];
            const double center = (origin[axis] + (cell[axis] + 0.5) * scale) * width[axis];
            const double angle = wave * width[axis] * scale * 0.5;
            mode *= std::cos(wave * center) * (std::sin(angle) / angle);
            eigenvalue += wave * wave;
        }
        return 2.0 + mode * std::exp(-eigenvalue * time);
    };

    const auto plane = count * count;
    std::vector<double> coarse(plane * count);
    std::vector<double> fine(coarse.size());
    for (std::size_t i = 0; i < coarse.size(); ++i)
    {
        const AMRIndex3D cell{ i % count, (i / count) % count, i / plane };
        coarse[i] = sample(cell, 1.0, {}, 0.0);
        fine[i] = sample(cell, 0.5, first, 0.0);
    }
    const auto patch = AMRPatch3D::Create(coarse, extent, fine, extent, first);
    if (patch.has_value() == false)
    {
        return std::numeric_limits<double>::infinity();
    }
    for (std::size_t step = 0; step < steps; ++step)
    {
        if (AdvanceAMRDiffusion3D(coarse, extent, fine, extent, first, width, 1.0, duration / steps).has_value() == false)
        {
            return std::numeric_limits<double>::infinity();
        }
    }
    double error = 0.0;
    for (std::size_t i = 0; i < coarse.size(); ++i)
    {
        const AMRIndex3D cell{ i % count, (i / count) % count, i / plane };
        if (patch->Contains(cell) == false)
        {
            error = std::max(error, std::abs(coarse[i] - sample(cell, 1.0, {}, duration)));
        }
        error = std::max(error, std::abs(fine[i] - sample(cell, 0.5, first, duration)));
    }
    return error;
}

double AMRHierarchyMass(std::span<const AMRLevel1D> levels, double cellWidth)
{
    double mass = 0.0;
    while (levels.size() > 1)
    {
        const auto& parent = levels[0].m_Values;
        const auto& child = levels[1];
        const auto first = child.m_FirstParentCell;
        const auto past = first + child.m_Values.size() / 2;
        mass += cellWidth * (std::accumulate(parent.begin(), parent.begin() + first, 0.0) +
            std::accumulate(parent.begin() + past, parent.end(), 0.0));
        levels = levels.subspan(1);
        cellWidth *= 0.5;
    }
    const auto& finest = levels.front().m_Values;
    return mass + cellWidth * std::accumulate(finest.begin(), finest.end(), 0.0);
}

bool VerifyAMRHierarchy()
{
    constexpr double width = 0.5;
    constexpr double dt = 0.01;
    constexpr double diffusivity = 0.75;
    const std::array<AMRLevel1D, 3> input{{
        { 0, { 2.0, 0.0, 0.0, 0.0, 0.0, 3.0 } },
        { 1, { 1.0, 2.0, 0.0, 0.0, 0.0, 0.0, 3.0, 4.0 } },
        { 2, { 2.0, 3.0, 4.0, 5.0, 4.0, 3.0, 2.0, 1.0 } }
    }};
    auto hierarchy = AMRHierarchy1D::Create(input, width);
    if (hierarchy.has_value() == false)
    {
        return false;
    }

    // 2階層の既存ステップと比較し、境界流束と更新値が同じになることを確認する。
    auto pair = AMRHierarchy1D::Create(std::span(input).first(2), width);
    if (pair.has_value() == false)
    {
        return false;
    }
    auto coarse = pair->GetLevels()[0].m_Values;
    auto fine = pair->GetLevels()[1].m_Values;
    const auto reference = AdvanceAMRDiffusion1D(coarse, fine, input[1].m_FirstParentCell, width, diffusivity, dt);
    const auto pairResult = pair->Advance(diffusivity, dt);
    constexpr double tolerance = 1e-12;
    const auto near = [](double a, double b) { return std::abs(a - b) < tolerance; };
    if (reference.has_value() == false || pairResult.has_value() == false ||
        near(reference->m_Left, (*pairResult)[1].m_LeftFlux) == false ||
        near(reference->m_Right, (*pairResult)[1].m_RightFlux) == false ||
        std::ranges::equal(coarse, pair->GetLevels()[0].m_Values, near) == false ||
        std::ranges::equal(fine, pair->GetLevels()[1].m_Values, near) == false)
    {
        return false;
    }

    std::array<double, input.size()> previous{};
    for (int step = 0; step < 3; ++step)
    {
        const auto before = hierarchy->GetLevels();
        double cellWidth = width;
        for (std::size_t level = 0; level < before.size(); ++level)
        {
            previous[level] = AMRHierarchyMass(before.subspan(level), cellWidth);
            cellWidth *= 0.5;
        }
        const auto result = hierarchy->Advance(diffusivity, dt);
        if (result.has_value() == false || near(hierarchy->GetTime(), (step + 1) * dt) == false)
        {
            return false;
        }
        const auto after = hierarchy->GetLevels();
        cellWidth = width;
        for (std::size_t level = 0; level < after.size(); ++level)
        {
            const auto& report = (*result)[level];
            if (report.m_Substeps != (std::size_t{ 1 } << level) ||
                near(AMRHierarchyMass(after.subspan(level), cellWidth) - previous[level],
                    report.m_LeftFlux - report.m_RightFlux) == false)
            {
                return false;
            }
            if (level > 0)
            {
                const auto& child = after[level];
                const auto& parent = after[level - 1].m_Values;
                for (std::size_t i = 0; i < child.m_Values.size() / 2; ++i)
                {
                    if (near(parent[child.m_FirstParentCell + i], std::midpoint(child.m_Values[2 * i],
                        child.m_Values[2 * i + 1])) == false)
                    {
                        return false;
                    }
                }
            }
            cellWidth *= 0.5;
        }
    }

    const auto save = [](const AMRHierarchy1D& grid)
    {
        const auto levels = grid.GetLevels();
        return std::vector<AMRLevel1D>(levels.begin(), levels.end());
    };
    const auto isSame = [](const AMRLevel1D& a, const AMRLevel1D& b)
    {
        return a.m_FirstParentCell == b.m_FirstParentCell && a.m_Values == b.m_Values;
    };
    const auto saved = save(*hierarchy);
    const double savedTime = hierarchy->GetTime();
    auto invalid = input;
    invalid[2].m_FirstParentCell = 0;
    if (AMRHierarchy1D::Create(invalid, width).has_value() || hierarchy->Advance(diffusivity, 1.0).has_value() ||
        hierarchy->GetTime() != savedTime || std::ranges::equal(saved, hierarchy->GetLevels(), isSame) == false)
    {
        return false;
    }

    // 最細階層で差分がオーバーフローしても、途中の階層と時刻を公開しない。
    const double largest = std::numeric_limits<double>::max();
    auto extreme = input;
    extreme[2].m_Values[0] = largest;
    extreme[2].m_Values[1] = -largest;
    auto rejected = AMRHierarchy1D::Create(extreme, width);
    if (rejected.has_value() == false)
    {
        return false;
    }
    const auto beforeFailure = save(*rejected);
    return rejected->Advance(diffusivity, dt).has_value() == false && rejected->GetTime() == 0.0 &&
        std::ranges::equal(beforeFailure, rejected->GetLevels(), isSame);
}

bool VerifyAMRRefinement()
{
    constexpr double width = 0.5;
    constexpr double dt = 0.01;
    constexpr double tolerance = 1e-12;
    const std::array<AMRLevel1D, 1> input{{ { 0, { 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0 } } }};
    auto hierarchy = AMRHierarchy1D::Create(input, width);
    if (hierarchy.has_value() == false || hierarchy->Advance(0.0, dt).has_value() == false)
    {
        return false;
    }

    const auto currentMass = [&]() { return AMRHierarchyMass(hierarchy->GetLevels(), width); };
    const double mass = currentMass();
    const double time = hierarchy->GetTime();
    const auto preserved = [&](double expectedTime)
    {
        return hierarchy->GetTime() == expectedTime && std::abs(currentMass() - mass) < tolerance;
    };
    const auto rootBefore = hierarchy->GetLevels().front().m_Values;
    const auto* pOriginal = hierarchy->GetLevels().data();
    if (hierarchy->CoarsenFinest() ||
        hierarchy->RefineFinest(0, 2) ||
        hierarchy->RefineFinest(1, 0) ||
        hierarchy->RefineFinest(1, rootBefore.size() - 1) ||
        hierarchy->RefineFinest(1, std::numeric_limits<std::size_t>::max()) ||
        hierarchy->GetLevels().data() != pOriginal || hierarchy->GetLevels().front().m_Values != rootBefore ||
        preserved(time) == false)
    {
        return false;
    }
    if (hierarchy->RefineFinest(1, 6) == false || hierarchy->GetLevels().size() != 2 || preserved(time) == false)
    {
        return false;
    }
    for (std::size_t j = 0; j < 6; ++j)
    {
        // 線形場の子セル中心は親セル中心から粗幅の1/4だけ離れる。
        const auto& initialized = hierarchy->GetLevels().back().m_Values;
        if (initialized[2 * j] != rootBefore[j + 1] - 0.25 || initialized[2 * j + 1] != rootBefore[j + 1] + 0.25)
        {
            return false;
        }
    }

    if (hierarchy->RefineFinest(1, 4) == false || hierarchy->GetLevels().size() != 3 || preserved(time) == false)
    {
        return false;
    }
    const auto initialized = hierarchy->GetLevels().back().m_Values;
    double evolvedTime = time;
    // 閉境界で生じた変化が最細パッチに届くまで、数ステップ進める。
    for (int step = 0; step < 3; ++step)
    {
        const auto advanced = hierarchy->Advance(0.5, dt);
        evolvedTime += dt;
        if (advanced.has_value() == false || (*advanced)[2].m_Substeps != 4 || preserved(evolvedTime) == false)
        {
            return false;
        }
    }
    if (hierarchy->GetLevels().back().m_Values == initialized)
    {
        return false;
    }

    for (std::size_t count = 3; count > 1; --count)
    {
        const auto before = hierarchy->GetLevels();
        const auto removed = before.back();
        auto expected = before[count - 2].m_Values;
        for (std::size_t i = 0; i < removed.m_Values.size() / 2; ++i)
        {
            expected[removed.m_FirstParentCell + i] = std::midpoint(removed.m_Values[2 * i], removed.m_Values[2 * i + 1]);
        }
        if (hierarchy->CoarsenFinest() == false || hierarchy->GetLevels().size() != count - 1 ||
            hierarchy->GetLevels().back().m_Values != expected || preserved(evolvedTime) == false)
        {
            return false;
        }
    }

    const auto resumed = hierarchy->Advance(0.5, dt);
    if (resumed.has_value() == false || resumed->size() != 1 || resumed->front().m_Substeps != 1 ||
        preserved(evolvedTime + dt) == false)
    {
        return false;
    }

    // 有限な親セルから補間候補があふれても、階層を追加せず元の値を保持する。
    const double largest = std::numeric_limits<double>::max();
    const std::array<AMRLevel1D, 1> extreme{{ { 0, { 0.0, largest, -largest, 0.0 } } }};
    auto rejected = AMRHierarchy1D::Create(extreme, width);
    return rejected.has_value() && rejected->RefineFinest(1, 2) == false &&
        rejected->GetLevels().size() == 1 && rejected->GetTime() == 0.0 &&
        rejected->GetLevels().front().m_Values == extreme.front().m_Values;
}

bool VerifyAMRRegrid()
{
    constexpr double width = 1.0;
    constexpr double dt = 0.02;
    constexpr double tolerance = 1e-12;
    const std::array<AMRLevel1D, 2> input{{
        { 0, { 3.0, 4.0, 0.0, 0.0, 0.0, 0.0, 2.0, 5.0, 6.0, 7.0, 8.0, 9.0 } },
        { 2, { 5.0, 7.0, 8.0, 4.0, 2.0, 5.0, 3.0, 7.0 } }
    }};
    auto hierarchy = AMRHierarchy1D::Create(input, width);
    if (hierarchy.has_value() == false || hierarchy->Advance(0.5, dt).has_value() == false)
    {
        return false;
    }
    const auto verifyMove = [&](std::size_t first, std::size_t count)
    {
        const auto before = hierarchy->GetLevels();
        const auto oldFine = before.back();
        const auto oldParent = before.front().m_Values;
        const double mass = AMRHierarchyMass(before, width);
        const double time = hierarchy->GetTime();
        if (hierarchy->RegridFinest(first, count) == false)
        {
            return false;
        }
        const auto after = hierarchy->GetLevels();
        const auto& fine = after.back();
        const auto& parent = after.front().m_Values;
        if (fine.m_FirstParentCell != first || fine.m_Values.size() != 2 * count || hierarchy->GetTime() != time ||
            std::abs(AMRHierarchyMass(after, width) - mass) > tolerance)
        {
            return false;
        }
        const auto oldPast = oldFine.m_FirstParentCell + oldFine.m_Values.size() / 2;
        for (std::size_t cell = 0; cell < parent.size(); ++cell)
        {
            if (std::abs(parent[cell] - oldParent[cell]) > tolerance)
            {
                return false;
            }
            if (cell >= first && cell < first + count)
            {
                const auto j = 2 * (cell - first);
                if (cell >= oldFine.m_FirstParentCell && cell < oldPast)
                {
                    const auto old = 2 * (cell - oldFine.m_FirstParentCell);
                    if (fine.m_Values[j] != oldFine.m_Values[old] || fine.m_Values[j + 1] != oldFine.m_Values[old + 1])
                    {
                        return false;
                    }
                }
                if (std::abs(std::midpoint(fine.m_Values[j], fine.m_Values[j + 1]) - oldParent[cell]) > tolerance)
                {
                    return false;
                }
            }
        }
        return true;
    };

    if (verifyMove(3, 4) == false || verifyMove(1, 7) == false || verifyMove(4, 2) == false ||
        verifyMove(8, 2) == false || hierarchy->Advance(0.5, dt).has_value() == false)
    {
        return false;
    }

    // 既存範囲は低いしきい値で保持される。十分に下回る場合は子を除去する。
    const std::array<AMRLevel1D, 1> jump{{ { 0, { 0.0, 0.0, 0.0, 0.0, 4.0, 4.0, 4.0, 4.0 } } }};
    auto automatic = AMRHierarchy1D::Create(jump, width);
    if (automatic.has_value() == false || automatic->RegridByGradient(0, 3.0, 1.0) == false ||
        automatic->GetLevels().size() != 2 || automatic->GetLevels().back().m_FirstParentCell != 3 ||
        automatic->GetLevels().back().m_Values.size() != 4)
    {
        return false;
    }
    const auto* pUnchanged = automatic->GetLevels().data();
    if (automatic->RegridByGradient(0, 5.0, 1.0) == false ||
        automatic->RegridByGradient(0, 1.0, 1.0) ||
        automatic->GetLevels().data() != pUnchanged ||
        automatic->RegridByGradient(0, 6.0, 5.0) == false ||
        automatic->GetLevels().size() != 1 || automatic->GetLevels().front().m_Values != jump.front().m_Values)
    {
        return false;
    }

    const double largest = std::numeric_limits<double>::max();
    const std::array<AMRLevel1D, 2> extreme{{
        { 0, { 0.0, 1.0, 2.0, 0.0, 0.0, largest, -largest, 0.0, 0.0, 0.0 } },
        { 1, { 1.0, 1.0, 2.0, 2.0 } }
    }};
    auto rejected = AMRHierarchy1D::Create(extreme, width);
    if (rejected.has_value() == false)
    {
        return false;
    }
    const auto before = rejected->GetLevels();
    return rejected->RegridFinest(0, 2) == false && rejected->RegridFinest(5, 2) == false &&
        rejected->RegridByGradient(0, 3.0, 1.0) == false && rejected->GetTime() == 0.0 &&
        rejected->GetLevels().data() == before.data() &&
        before.front().m_Values == extreme.front().m_Values &&
        before.back().m_Values == extreme.back().m_Values;
}

bool VerifyAMRDomainDiffusion()
{
    constexpr std::size_t count = 16;
    constexpr double width = 1.0 / count;
    constexpr double duration = 0.02;
    constexpr std::size_t steps = 64;
    constexpr double dt = duration / steps;
    constexpr double heatCapacity = 4.0;
    constexpr double conductivity = 2.0;
    constexpr double density = 1.25;
    constexpr double viscosity = 0.75;

    const auto run = [&](const char* pDomain, double offset, double amplitude, double diffusivity, double weight,
        double errorTolerance, const auto& advance, const auto& invalid)
    {
        const auto sample = [&](double x, double cellWidth, double time)
        {
            const double angle = std::numbers::pi * cellWidth * 0.5;
            return offset + amplitude * std::cos(std::numbers::pi * x) * (std::sin(angle) / angle) *
                std::exp(-diffusivity * std::numbers::pi * std::numbers::pi * time);
        };

        AMRLevel1D initial;
        for (std::size_t i = 0; i < count; ++i)
        {
            initial.m_Values.push_back(sample((i + 0.5) * width, width, 0.0));
        }
        auto hierarchy = AMRHierarchy1D::Create(std::span(&initial, 1), width);
        if (hierarchy.has_value() == false || hierarchy->RefineFinest(4, 8) == false)
        {
            return false;
        }
        const double total = weight * AMRHierarchyMass(hierarchy->GetLevels(), width);
        double maxDrift = 0.0;
        for (std::size_t step = 0; step < steps; ++step)
        {
            if (step == steps / 2)
            {
                const double time = hierarchy->GetTime();
                if (hierarchy->RegridFinest(7, 7) == false || hierarchy->GetTime() != time)
                {
                    return false;
                }
                maxDrift = std::max(maxDrift, std::abs(weight * AMRHierarchyMass(hierarchy->GetLevels(), width) - total));
            }
            if (advance(*hierarchy, dt) == false)
            {
                return false;
            }
            maxDrift = std::max(maxDrift, std::abs(weight * AMRHierarchyMass(hierarchy->GetLevels(), width) - total));
        }

        const auto levels = hierarchy->GetLevels();
        const auto& fine = levels.back();
        const auto past = fine.m_FirstParentCell + fine.m_Values.size() / 2;
        double error = 0.0;
        for (std::size_t i = 0; i < count; ++i)
        {
            if (i < fine.m_FirstParentCell || i >= past)
            {
                error = std::max(error, std::abs(levels.front().m_Values[i] - sample((i + 0.5) * width, width, duration)));
            }
        }
        for (std::size_t i = 0; i < fine.m_Values.size(); ++i)
        {
            const double center = (fine.m_FirstParentCell + (i + 0.5) * 0.5) * width;
            error = std::max(error, std::abs(fine.m_Values[i] - sample(center, 0.5 * width, duration)));
        }

        const auto saved = std::vector<AMRLevel1D>(levels.begin(), levels.end());
        const double time = hierarchy->GetTime();
        std::printf("AMR %s: max error %.9g, max integral drift %.9g\n", pDomain, error, maxDrift);
        return error < errorTolerance && maxDrift < 2e-12 * std::max(1.0, std::abs(total)) &&
            std::abs(time - duration) < 1e-12 &&
            invalid(*hierarchy) == false && advance(*hierarchy, 1.0) == false && hierarchy->GetTime() == time &&
            std::ranges::equal(saved, hierarchy->GetLevels(), [](const AMRLevel1D& before, const AMRLevel1D& after)
            {
                return before.m_FirstParentCell == after.m_FirstParentCell && before.m_Values == after.m_Values;
            });
    };

    const std::array<AMRLevel1D, 1> negativeTemperature{{ { 0, { 300.0, -1.0, 290.0 } } }};
    auto invalidTemperature = AMRHierarchy1D::Create(negativeTemperature, width);
    return invalidTemperature.has_value() &&
        AdvanceAMRThermalConduction1D(*invalidTemperature, heatCapacity, conductivity, dt) == false &&
        invalidTemperature->GetTime() == 0.0 &&
        invalidTemperature->GetLevels().front().m_Values == negativeTemperature.front().m_Values &&
        run("thermal", 300.0, 4.0, conductivity / heatCapacity, heatCapacity, 0.04,
            [=](AMRHierarchy1D& grid, double step) { return AdvanceAMRThermalConduction1D(grid, heatCapacity, conductivity, step); },
            [=](AMRHierarchy1D& grid) { return AdvanceAMRThermalConduction1D(grid, 0.0, conductivity, dt); }) &&
        run("fluid shear", -0.4, 1.0, viscosity, density, 0.015,
            [=](AMRHierarchy1D& grid, double step) { return AdvanceAMRShearDiffusion1D(grid, viscosity, step); },
            [=](AMRHierarchy1D& grid) { return AdvanceAMRShearDiffusion1D(grid, -viscosity, dt); });
}

double MeasureAMRHierarchy(std::size_t count)
{
    constexpr double duration = 0.012;
    const double rootWidth = 1.0 / count;
    const auto steps = count * count / 4;
    const auto average = [](double center, double width, double time)
    {
        const double angle = std::numbers::pi * width * 0.5;
        return 2.0 + std::cos(std::numbers::pi * center) * std::sin(angle) / angle *
            std::exp(-std::numbers::pi * std::numbers::pi * time);
    };

    std::array<AMRLevel1D, 3> levels{};
    std::array<double, levels.size()> origins{};
    std::array<double, levels.size()> widths{};
    double width = rootWidth;
    for (std::size_t level = 0; level < levels.size(); ++level)
    {
        widths[level] = width;
        if (level > 0)
        {
            levels[level].m_FirstParentCell = count / 4;
            origins[level] = origins[level - 1] + levels[level].m_FirstParentCell * widths[level - 1];
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            levels[level].m_Values.push_back(average(origins[level] + (i + 0.5) * width, width, 0.0));
        }
        width *= 0.5;
    }
    auto hierarchy = AMRHierarchy1D::Create(levels, rootWidth);
    if (hierarchy.has_value() == false)
    {
        return std::numeric_limits<double>::infinity();
    }
    for (std::size_t step = 0; step < steps; ++step)
    {
        if (hierarchy->Advance(1.0, duration / steps).has_value() == false)
        {
            return std::numeric_limits<double>::infinity();
        }
    }
    const auto result = hierarchy->GetLevels();
    double error = 0.0;
    for (std::size_t level = 0; level < result.size(); ++level)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            if (level + 1 < result.size() && i >= count / 4 && i < 3 * count / 4)
            {
                continue;
            }
            const double expected = average(origins[level] + (i + 0.5) * widths[level], widths[level], duration);
            error = std::max(error, std::abs(result[level].m_Values[i] - expected));
        }
    }
    return error;
}

double AMRReferenceAverage(double x, double h, double time)
{
    const double angle = std::numbers::pi * h * 0.5;
    return 2.0 + std::cos(std::numbers::pi * x) * (std::sin(angle) / angle) *
        std::exp(-std::numbers::pi * std::numbers::pi * time);
}

void AdvanceUniformDiffusion1D(std::vector<double>& current, std::vector<double>& next, double weight)
{
    for (std::size_t i = 0; i < current.size(); ++i)
    {
        const auto left = i == 0 ? i : i - 1;
        const auto right = i + 1 == current.size() ? i : i + 1;
        next[i] = current[i] + weight * (current[left] + current[right] - 2.0 * current[i]);
    }
    current.swap(next);
}

struct AdaptiveErrors
{
    double m_AMR;
    double m_Fine;
    double m_MassDrift;
};

AdaptiveErrors MeasureAMR(int count)
{
    constexpr double duration = 0.025;
    const double width = 1.0 / count;
    const auto stepCount = count * count / 4;
    const double dt = duration / stepCount;
    const auto first = static_cast<std::size_t>(count / 4);
    std::vector<double> coarse(count);
    std::vector<double> fine(count);
    std::vector<double> uniformFine(2 * count);
    std::vector<double> nextUniform(uniformFine.size());
    for (std::size_t i = 0; i < coarse.size(); ++i)
    {
        coarse[i] = AMRReferenceAverage((i + 0.5) * width, width, 0.0);
        fine[i] = AMRReferenceAverage((first + (i + 0.5) * 0.5) * width, width * 0.5, 0.0);
    }
    for (std::size_t i = 0; i < uniformFine.size(); ++i)
    {
        uniformFine[i] = AMRReferenceAverage((i + 0.5) * width * 0.5, width * 0.5, 0.0);
    }
    const double initial = AdaptiveMass(coarse, fine, first, width);
    const double weight = dt * 2.0 / (width * width);
    for (int step = 0; step < stepCount; ++step)
    {
        if (AdvanceAMRDiffusion1D(coarse, fine, first, width, 1.0, dt).has_value() == false)
        {
            const double infinity = std::numeric_limits<double>::infinity();
            return { infinity, infinity, infinity };
        }
        for (int substep = 0; substep < 2; ++substep)
        {
            AdvanceUniformDiffusion1D(uniformFine, nextUniform, weight);
        }
    }
    AdaptiveErrors result{ 0.0, 0.0, std::abs(AdaptiveMass(coarse, fine, first, width) - initial) };
    for (std::size_t i = 0; i < coarse.size(); ++i)
    {
        if (i < first || i >= first + fine.size() / 2)
        {
            result.m_AMR = std::max(result.m_AMR, std::abs(coarse[i] - AMRReferenceAverage((i + 0.5) * width, width, duration)));
        }
        const double fineCenter = (first + (i + 0.5) * 0.5) * width;
        result.m_AMR = std::max(result.m_AMR, std::abs(fine[i] - AMRReferenceAverage(fineCenter, width * 0.5, duration)));
    }
    for (std::size_t i = 0; i < uniformFine.size(); ++i)
    {
        result.m_Fine = std::max(result.m_Fine,
            std::abs(uniformFine[i] - AMRReferenceAverage((i + 0.5) * width * 0.5, width * 0.5, duration)));
    }
    return result;
}
} // namespace

bool RunAdaptiveGridSelfTests()
{
    const auto coarse = MeasureAMR(16);
    const auto fine = MeasureAMR(32);
    const auto coarse2D = MeasureAMRDiffusion2D(12);
    const auto fine2D = MeasureAMRDiffusion2D(24);
    const auto coarse3D = MeasureAMRDiffusion3D(8);
    const auto fine3D = MeasureAMRDiffusion3D(16);
    const double coarseHierarchy = MeasureAMRHierarchy(12);
    const double fineHierarchy = MeasureAMRHierarchy(24);
    std::printf("AMR multilevel 1D: max error %.9g -> %.9g\n", coarseHierarchy, fineHierarchy);
    std::printf("AMR 3D diffusion: max error %.9g -> %.9g\n", coarse3D, fine3D);
    std::printf("AMR 2D diffusion: max error %.9g -> %.9g\n", coarse2D, fine2D);
    std::printf("AMR diffusion: error=%.9g -> %.9g, uniform-fine=%.9g, mass_drift=%.9g\n",
        coarse.m_AMR, fine.m_AMR, fine.m_Fine, fine.m_MassDrift);
    std::printf("AMR 1D mass drift: N=16 %.9g, N=32 %.9g\n", coarse.m_MassDrift, fine.m_MassDrift);
    return VerifySparseHalo() && VerifySparseTileMutation() && VerifySparseTilePool() && VerifySparseDenseAgreement(false) &&
        VerifySparseDenseAgreement(true) && VerifySparseAdvection() && VerifyAMRFluxRegister() && VerifyAMRFlux() && VerifyAMRTransfer() && VerifyAMRPatchFlux() &&
        VerifyAMRDiffusion2D() && coarse2D < 0.035 && fine2D < coarse2D &&
        VerifyAMRDiffusion3D() && coarse3D < 0.06 && fine3D < coarse3D &&
        VerifyAMRHierarchy() && VerifyAMRRefinement() && VerifyAMRRegrid() && VerifyAMRDomainDiffusion() && coarseHierarchy < 0.02 && fineHierarchy < coarseHierarchy &&
        coarse.m_AMR < 0.02 && fine.m_AMR < coarse.m_AMR &&
        fine.m_Fine < 0.001 && coarse.m_MassDrift < 1e-12 && fine.m_MassDrift < 1e-12;
}

int RunAMRGridBenchmark()
{
    using Clock = std::chrono::steady_clock;
    constexpr double duration = 0.025;
    constexpr double targetError = 3e-4;
    constexpr double massTolerance = 1e-12;
    struct Measurement
    {
        double m_Error = 0.0;
        double m_Drift = 0.0;
        double m_Milliseconds = 0.0;
    };
    const auto measure = [](std::size_t count, bool isAdaptive) -> std::optional<Measurement>
    {
        const double width = 1.0 / static_cast<double>(count);
        const auto steps = count * count / 4;
        const double dt = duration / static_cast<double>(steps);
        const auto first = count / 4;
        std::vector<double> coarse(count);
        std::vector<double> fine(isAdaptive ? count : 0);
        std::vector<double> next(isAdaptive ? 0 : count);
        for (std::size_t i = 0; i < count; ++i)
        {
            coarse[i] = AMRReferenceAverage((i + 0.5) * width, width, 0.0);
        }
        for (std::size_t i = 0; i < fine.size(); ++i)
        {
            fine[i] = AMRReferenceAverage((first + (i + 0.5) * 0.5) * width, width * 0.5, 0.0);
        }
        const auto mass = [&]()
        {
            return isAdaptive ? AdaptiveMass(coarse, fine, first, width) :
                width * std::accumulate(coarse.begin(), coarse.end(), 0.0);
        };
        const auto initialMass = mass();
        const double weight = dt / (width * width);

        const auto start = Clock::now();
        for (std::size_t step = 0; step < steps; ++step)
        {
            if (isAdaptive)
            {
                if (AdvanceAMRDiffusion1D(coarse, fine, first, width, 1.0, dt).has_value() == false)
                {
                    return std::nullopt;
                }
            }
            else
            {
                AdvanceUniformDiffusion1D(coarse, next, weight);
            }
        }
        const auto end = Clock::now();

        Measurement measured;
        measured.m_Milliseconds = std::chrono::duration<double, std::milli>(end - start).count();
        measured.m_Drift = std::abs(mass() - initialMass);
        for (std::size_t i = 0; i < count; ++i)
        {
            if (isAdaptive == false || i < first || i >= first + fine.size() / 2)
            {
                measured.m_Error = std::max(measured.m_Error,
                    std::abs(coarse[i] - AMRReferenceAverage((i + 0.5) * width, width, duration)));
            }
        }
        for (std::size_t i = 0; i < fine.size(); ++i)
        {
            measured.m_Error = std::max(measured.m_Error, std::abs(fine[i] -
                AMRReferenceAverage((first + (i + 0.5) * 0.5) * width, width * 0.5, duration)));
        }
        return measured;
    };

    std::printf("amr_grid_reference duration=%.6f target_max_error=%.9g\n", duration, targetError);
    for (const bool isAdaptive : { true, false })
    {
        std::size_t selected = 0;
        for (std::size_t count = 4; count <= 128; count += 4)
        {
            const auto trial = measure(count, isAdaptive);
            if (trial.has_value() == false)
            {
                return 1;
            }
            if (trial->m_Error <= targetError && trial->m_Drift <= massTolerance)
            {
                selected = count;
                break;
            }
        }
        if (selected == 0 || measure(selected, isAdaptive).has_value() == false)
        {
            return 1;
        }

        std::array<double, 7> samples{};
        Measurement result;
        for (auto& sample : samples)
        {
            const auto run = measure(selected, isAdaptive);
            if (run.has_value() == false || run->m_Error > targetError || run->m_Drift > massTolerance)
            {
                return 1;
            }
            result = *run;
            sample = run->m_Milliseconds;
        }
        std::ranges::sort(samples);
        // 格子値の論理容量。AMR は保持する両格子と拡散ステップの3つの作業配列を数える。
        const auto gridBytes = selected * (isAdaptive ? 2 : 1) * sizeof(double);
        const auto gridAndScratchBytes = selected * (isAdaptive ? 5 : 2) * sizeof(double);
        std::printf("amr_grid method=%s coarse_cells=%zu fine_cells=%zu steps=%zu max_error=%.9g "
            "mass_drift=%.9g median_ms=%.9g grid_bytes=%zu grid_and_scratch_bytes=%zu\n",
            isAdaptive ? "amr" : "uniform", selected, isAdaptive ? selected : 0, selected * selected / 4,
            result.m_Error, result.m_Drift, samples[samples.size() / 2], gridBytes, gridAndScratchBytes);
    }
    return 0;
}

int RunSparseTileBenchmark()
{
    using Clock = std::chrono::steady_clock;
    constexpr std::uint32_t width = 96;
    constexpr std::uint32_t tileWidth = SparseTileGrid::TileWidth;
    constexpr std::uint32_t tilesPerAxis = width / tileWidth;
    constexpr std::size_t row = width + 2;
    constexpr std::size_t plane = row * row;
    for (const std::uint32_t interval : { 64, 8, 1 })
    {
        std::vector<GridIndex> active;
        for (std::uint32_t z = 0; z < tilesPerAxis; ++z)
        {
            for (std::uint32_t y = 0; y < tilesPerAxis; ++y)
            {
                for (std::uint32_t x = 0; x < tilesPerAxis; ++x)
                {
                    if ((x + tilesPerAxis * (y + tilesPerAxis * z)) % interval == 0)
                    {
                        active.push_back({ x, y, z });
                    }
                }
            }
        }
        std::array<double, 5> denseSetup{};
        std::array<double, 5> sparseSetup{};
        std::array<double, 5> denseWork{};
        std::array<double, 5> sparseWork{};
        std::size_t denseBytes = 0;
        std::size_t sparseBytes = 0;
        for (std::size_t trial = 0; trial <= denseWork.size(); ++trial)
        {
            const auto visitInterior = [&](const auto& visit)
            {
                for (const auto& tile : active)
                {
                    for (std::uint32_t z = 1; z + 1 < tileWidth; ++z)
                    {
                        for (std::uint32_t y = 1; y + 1 < tileWidth; ++y)
                        {
                            for (std::uint32_t x = 1; x + 1 < tileWidth; ++x)
                            {
                                visit(GridIndex{ tile[0] * tileWidth + x, tile[1] * tileWidth + y,
                                    tile[2] * tileWidth + z }, 1.0 + x + 2.0 * y + 3.0 * z);
                            }
                        }
                    }
                }
            };
            const auto denseStart = Clock::now();
            std::vector<double> dense(row * plane);
            std::vector<double> expected(width * width * width);
            visitInterior([&](GridIndex i, double value) { dense[(i[2] + 1) * plane + (i[1] + 1) * row + i[0] + 1] = value; });
            const auto densePrepared = Clock::now();
            std::size_t cell = 0;
            for (std::size_t z = 1; z <= width; ++z)
            {
                for (std::size_t y = 1; y <= width; ++y)
                {
                    for (std::size_t x = 1; x <= width; ++x)
                    {
                        const auto i = z * plane + y * row + x;
                        const double c = 2.0 * dense[i];
                        expected[cell++] = (dense[i - 1] + dense[i + 1] - c) +
                            (dense[i - row] + dense[i + row] - c) + (dense[i - plane] + dense[i + plane] - c);
                    }
                }
            }
            const auto denseFinished = Clock::now();
            const auto sparseStart = Clock::now();
            auto sparse = SparseTileGrid::Create({ width, width, width }, active);
            if (sparse.has_value() == false)
            {
                return 1;
            }
            std::vector<SparseTileGrid::TileValues> actual(active.size());
            visitInterior([&](GridIndex i, double value) { sparse->Set(i, value); });
            const auto sparsePrepared = Clock::now();
            if (sparse->ApplyLaplacian({ 1.0, 1.0, 1.0 }, actual) == false)
            {
                return 1;
            }
            const auto sparseFinished = Clock::now();
            std::size_t nonzero = 0;
            for (std::size_t tile = 0; tile < active.size(); ++tile)
            {
                const auto origin = active[tile];
                for (std::size_t i = 0; i < actual[tile].size(); ++i)
                {
                    const auto x = origin[0] * tileWidth + i % tileWidth;
                    const auto y = origin[1] * tileWidth + i / tileWidth % tileWidth;
                    const auto z = origin[2] * tileWidth + i / (tileWidth * tileWidth);
                    if (actual[tile][i] != expected[x + width * (y + width * z)])
                    {
                        return 1;
                    }
                    nonzero += actual[tile][i] != 0.0 ? 1u : 0u;
                }
            }
            if (nonzero != static_cast<std::size_t>(std::count_if(expected.begin(), expected.end(),
                [](double value) { return value != 0.0; })))
            {
                return 1;
            }
            denseBytes = (dense.capacity() + expected.capacity()) * sizeof(double);
            sparseBytes = sparse->GetStorageBytes() + actual.capacity() * sizeof(SparseTileGrid::TileValues);
            if (trial > 0)
            {
                using Ms = std::chrono::duration<double, std::milli>;
                denseSetup[trial - 1] = Ms(densePrepared - denseStart).count();
                sparseSetup[trial - 1] = Ms(sparsePrepared - sparseStart).count();
                denseWork[trial - 1] = Ms(denseFinished - densePrepared).count();
                sparseWork[trial - 1] = Ms(sparseFinished - sparsePrepared).count();
            }
        }
        std::sort(denseSetup.begin(), denseSetup.end());
        std::sort(sparseSetup.begin(), sparseSetup.end());
        std::sort(denseWork.begin(), denseWork.end());
        std::sort(sparseWork.begin(), sparseWork.end());
        std::printf("sparse_tiles active=%zu/%u dense_setup_ms=%.6f sparse_setup_ms=%.6f dense_apply_ms=%.6f "
            "sparse_apply_ms=%.6f dense_bytes=%zu sparse_bytes=%zu\n", active.size(),
            tilesPerAxis * tilesPerAxis * tilesPerAxis, denseSetup[2], sparseSetup[2], denseWork[2], sparseWork[2],
            denseBytes, sparseBytes);

        auto mutableGrid = SparseTileGrid::Create({ width, width, width }, active);
        if (mutableGrid.has_value() == false)
        {
            return 1;
        }
        std::array<double, 64> addTimes{};
        std::array<double, 64> removeTimes{};
        for (std::size_t i = 0; i < addTimes.size(); ++i)
        {
            const auto tile = mutableGrid->GetActiveTiles().front();
            const auto start = Clock::now();
            if (mutableGrid->RemoveTile(tile) == false)
            {
                return 1;
            }
            const auto removed = Clock::now();
            if (mutableGrid->AddTile(tile) == false)
            {
                return 1;
            }
            const auto added = Clock::now();
            using Microseconds = std::chrono::duration<double, std::micro>;
            removeTimes[i] = Microseconds(removed - start).count();
            addTimes[i] = Microseconds(added - removed).count();
        }
        std::sort(addTimes.begin(), addTimes.end());
        std::sort(removeTimes.begin(), removeTimes.end());
        std::printf("sparse_pool active=%zu index_bytes=%zu pool_bytes=%zu remove_us=%.3f add_us=%.3f\n",
            active.size(), mutableGrid->GetIndexStorageBytes(), mutableGrid->GetTileStorageBytes(),
            removeTimes[removeTimes.size() / 2], addTimes[addTimes.size() / 2]);

        if (interval == 8)
        {
            constexpr GridPosition poissonSpacing{ 0.5, 1.0, 2.0 };
            const auto op = SparsePoissonOperator::Create(*mutableGrid, poissonSpacing);
            if (op.has_value() == false)
            {
                return 1;
            }
            std::vector<double> exact(op->GetSize(), 1.0);
            std::vector<double> rhs(op->GetSize());
            std::vector<double> solution(op->GetSize());
            if (op->Apply(exact, rhs) == false)
            {
                return 1;
            }

            LinearWorkspace workspace;
            constexpr LinearSolveOptions options{ 500, 1e-8 };
            std::array<double, 5> solveTimes{};
            LinearSolveResult solved{};
            for (std::size_t pass = 0; pass <= solveTimes.size(); ++pass)
            {
                std::ranges::fill(solution, 0.0);
                const auto start = Clock::now();
                solved = SolveStatic<LinearMethod::JacobiPreconditionedCG>(*op, rhs, solution, options, workspace);
                const auto end = Clock::now();
                if (solved.m_Status != LinearStatus::Converged ||
                    std::ranges::any_of(solution, [](double value) { return std::abs(value - 1.0) > 1e-6; }))
                {
                    return 1;
                }
                if (pass > 0)
                {
                    solveTimes[pass - 1] = std::chrono::duration<double, std::milli>(end - start).count();
                }
            }
            std::ranges::sort(solveTimes);
            std::printf("sparse_poisson active=%zu cells=%zu solve_ms=%.6f iterations=%zu relative_residual=%.9g\n",
                active.size(), rhs.size(), solveTimes[solveTimes.size() / 2], solved.m_Iterations, solved.m_ResidualNorm / LinearNorm(rhs));
        }

        if (interval == 1)
        {
            std::array<double, 5> firstApply{};
            std::array<double, 5> unchangedApply{};
            std::array<double, 5> changedApply{};
            std::vector<SparseTileGrid::TileValues> haloOutput(active.size());
            constexpr GridPosition spacing{ 1.0, 1.0, 1.0 };
            const auto timedApply = [&](SparseTileGrid& grid, double& elapsed)
            {
                const auto start = Clock::now();
                const bool isValid = grid.ApplyLaplacian(spacing, haloOutput);
                elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
                return isValid;
            };
            for (std::size_t i = 0; i <= firstApply.size(); ++i)
            {
                auto grid = SparseTileGrid::Create({ width, width, width }, active);
                double first = 0.0;
                double unchanged = 0.0;
                double changed = 0.0;
                if (grid.has_value() == false || timedApply(*grid, first) == false ||
                    timedApply(*grid, unchanged) == false || grid->Set({ tileWidth - 1, 1, 1 }, 1.0) == false ||
                    timedApply(*grid, changed) == false || haloOutput[1][tileWidth + tileWidth * tileWidth] != 1.0)
                {
                    return 1;
                }
                if (i > 0)
                {
                    firstApply[i - 1] = first;
                    unchangedApply[i - 1] = unchanged;
                    changedApply[i - 1] = changed;
                }
            }
            std::sort(firstApply.begin(), firstApply.end());
            std::sort(unchangedApply.begin(), unchangedApply.end());
            std::sort(changedApply.begin(), changedApply.end());
            std::printf("sparse_halo active=%zu first_apply_ms=%.6f unchanged_apply_ms=%.6f boundary_change_apply_ms=%.6f\n",
                active.size(), firstApply[2], unchangedApply[2], changedApply[2]);
            constexpr GridPosition advectionSpacing{ 0.5, 1.0, 2.0 };
            std::vector<SparseTileGrid::FaceTileValues> velocity(active.size());
            for (auto& faces : velocity)
            {
                for (std::size_t axis = 0; axis < advectionSpacing.size(); ++axis)
                {
                    faces[axis].fill(advectionSpacing[axis]);
                }
            }
            std::array<double, 5> advection{};
            auto advectionGrid = SparseTileGrid::Create({ width, width, width }, active);
            if (advectionGrid.has_value() == false || advectionGrid->Set({}, 1.0) == false)
            {
                return 1;
            }
            for (std::size_t i = 0; i <= advection.size(); ++i)
            {
                const auto start = Clock::now();
                const bool succeeded = advectionGrid->AdvectScalar(advectionSpacing, 0.5, velocity, haloOutput);
                const auto end = Clock::now();
                if (succeeded == false || haloOutput.front().front() != 0.125)
                {
                    return 1;
                }
                if (i > 0)
                {
                    advection[i - 1] = std::chrono::duration<double, std::milli>(end - start).count();
                }
            }
            std::ranges::sort(advection);
            std::printf("sparse_advection active=%zu apply_ms=%.6f\n", active.size(), advection[advection.size() / 2]);
        }
    }
    return 0;
}

bool RunMacFluidSelfTests()
{
    const auto coarse = TaylorGreenError(8);
    const auto fine = TaylorGreenError(16);
    const auto ratio = coarse / fine;
    std::printf("Taylor-Green diffusion: coarse %.9g, fine %.9g, ratio %.5f\n", coarse, fine, ratio);
    return VerifyMacProjection() && VerifyMacAdvection() && VerifySparseMacProjection() && fine < 1e-3 && ratio > 3.5 && ratio < 4.3;
}

bool RunLinearSolverSelfTests()
{
    return VerifyLinearIterations() && VerifyPoisson() && VerifySparsePoisson() &&
        VerifyStaticLinearMethod<LinearMethod::Jacobi>() && VerifyStaticLinearMethod<LinearMethod::ConjugateGradient>() &&
        VerifyStaticLinearMethod<LinearMethod::JacobiPreconditionedCG>() && VerifyStaticLinearFailure();
}

namespace
{
struct MultigridFixture
{
    PoissonOperator m_Operator;
    std::vector<double> m_Rhs;
    std::vector<double> m_Expected;
};

std::optional<MultigridFixture> MakeMultigridFixture(GridIndex extent, bool isClosed)
{
    const auto geometry = *GridGeometry::Create({}, { 1.0 / extent[0], 1.5 / extent[1], 2.0 / extent[2] }, extent);
    const auto x = SampleField(geometry, GridPlacement::FaceCentered, GridAxis::X,
        [](GridIndex, GridPosition p) { return p[1] < 0.75 ? 1.0 : 2.0; });
    const auto y = SampleField(geometry, GridPlacement::FaceCentered, GridAxis::Y,
        [](GridIndex, GridPosition p) { return 1.0 + p[1]; });
    const auto z = SampleField(geometry, GridPlacement::FaceCentered, GridAxis::Z,
        [](GridIndex, GridPosition p) { return 1.0 + p[0]; });
    GridBoundary boundary{};
    if (isClosed)
    {
        boundary[0] = { { GridBoundaryType::Periodic }, { GridBoundaryType::Periodic } };
    }
    else
    {
        boundary[0] = { { GridBoundaryType::Dirichlet }, { GridBoundaryType::Dirichlet } };
    }
    auto op = PoissonOperator::Create(geometry, { x.View(), y.View(), z.View() }, boundary,
        isClosed ? std::optional<double>(0.0) : std::nullopt);
    if (op.has_value() == false)
    {
        return std::nullopt;
    }
    auto exact = SampleField(geometry, GridPlacement::CellCentered, std::nullopt,
        [](GridIndex, GridPosition p) { return std::sin(std::numbers::pi * p[0]) * std::cos(std::numbers::pi * p[1]); });
    if (isClosed)
    {
        const double reference = exact.m_Values.front();
        for (auto& value : exact.m_Values)
        {
            value -= reference;
        }
    }
    std::vector<double> rhs(op->GetSize());
    // 同じ離散系に対し既知解を製造し、PCG と Multigrid の誤差を直接比較する。
    if (op->Apply(exact.m_Values, rhs) == false)
    {
        return std::nullopt;
    }
    return MultigridFixture{ std::move(*op), std::move(rhs), std::move(exact.m_Values) };
}

bool VerifyMultigridResult(const MultigridFixture& fixture, const std::vector<double>& solution)
{
    std::vector<double> residual(solution.size());
    if (fixture.m_Operator.Apply(solution, residual) == false)
    {
        return false;
    }
    for (std::size_t i = 0; i < solution.size(); ++i)
    {
        if (std::isfinite(solution[i]) == false || std::abs(solution[i] - fixture.m_Expected[i]) > 1e-6)
        {
            return false;
        }
        residual[i] -= fixture.m_Rhs[i];
    }
    return LinearNorm(residual) <= 1.001e-9 * LinearNorm(fixture.m_Rhs);
}
} // namespace

bool VerifyMultigridKernels()
{
    // 2/-1 の行列で交互符号の誤差は固有値 3。重み付き Jacobi の1掃引で除去される。
    const double high = multigrid::SmoothJacobiValue(1.0, -3.0, 1.0 / 3.0);
    const double low = multigrid::SmoothJacobiValue(-1.0, 3.0, 1.0 / 3.0);
    constexpr std::array<std::uint32_t, 5> parent{ 0, 0, 1, 1, 2 };
    constexpr std::array fine{ 1.0, -3.0, 4.0, 1.0, 2.0 };
    constexpr std::array coarseCorrection{ 2.0, -1.0, 3.0 };
    std::array coarse{ 100.0, 100.0, 100.0 };
    std::array<double, 5> prolongated{};
    multigrid::RestrictResidual(parent, fine, coarse);
    multigrid::ProlongateCorrection(parent, coarseCorrection, prolongated);
    const double restrictedProduct = std::inner_product(coarse.begin(), coarse.end(), coarseCorrection.begin(), 0.0);
    const double prolongedProduct = std::inner_product(fine.begin(), fine.end(), prolongated.begin(), 0.0);
    auto corrected = fine;
    multigrid::ProlongateCorrection(parent, coarseCorrection, corrected);
    return std::abs(high) < 1e-15 && std::abs(low) < 1e-15 &&
        coarse == std::array{ -2.0, 5.0, 2.0 } && restrictedProduct == prolongedProduct &&
        corrected == std::array{ 3.0, -1.0, 3.0, 0.0, 5.0 };
}

bool RunMultigridSelfTests()
{
    if (VerifyMultigridKernels() == false)
    {
        return false;
    }
    const std::array large{ 1e300, 1e300 };
    const std::array tiny{ 1e-310, 1e-310 };
    if (std::abs(LinearNorm(large) / large[0] - std::numbers::sqrt2) > 1e-14 ||
        std::abs(LinearNorm(tiny) / tiny[0] - std::numbers::sqrt2) > 1e-12)
    {
        return false;
    }
    for (const bool isClosed : { false, true })
    {
        const auto fixture = MakeMultigridFixture({ 9, 5, 3 }, isClosed);
        if (fixture.has_value() == false)
        {
            return false;
        }
        auto multigrid = GeometricMultigrid::Create(fixture->m_Operator);
        std::vector<double> solution(fixture->m_Rhs.size());
        if (multigrid.has_value() == false || multigrid->Solve(fixture->m_Rhs, solution, { 1, 1e-9 }).m_Status !=
                LinearStatus::IterationLimit ||
            multigrid->Solve(fixture->m_Rhs, solution, { 1000, 1e-9 }).m_Status != LinearStatus::Converged ||
            VerifyMultigridResult(*fixture, solution) == false)
        {
            return false;
        }
    }
    return true;
}

bool RunCpuExecutionSelfTests()
{
    JobSystem jobs(4);
    DotWorkspace dot;
    const CpuExecution simd{ CpuExecutionMode::Simd };
    const CpuExecution parallel{ CpuExecutionMode::Jobs, &jobs };
    const CpuExecution graph{ CpuExecutionMode::JobGraph, &jobs };
    alignas(16) const std::array left{ 0.0, 1.0, -2.0, 3.0, 4.0, -5.0, 6.0, -7.0 };
    alignas(16) const std::array right{ 0.0, -4.0, 1.0, 2.0, -3.0, 4.0, 5.0, 6.0 };
    // 先頭を1要素ずらし、非整列ポインタで空・1要素・SIMD 端数・不均等分割を通す。
    for (std::size_t size = 0; size < left.size(); ++size)
    {
        const auto a = std::span(left).subspan(1, size);
        const auto b = std::span(right).subspan(1, size);
        const auto expected = DotProduct(a, b, {}, dot);
        if (DotProduct(a, b, simd, dot) != expected || DotProduct(a, b, parallel, dot) != expected ||
            DotProduct(a, b, parallel, dot) != expected ||
            DotProduct(a, b, { CpuExecutionMode::Jobs }, dot) != expected ||
            DotProduct(a, b, graph, dot) != expected ||
            DotProduct(a, b, { CpuExecutionMode::JobGraph }, dot) != expected)
        {
            return false;
        }
    }
    if (std::isnan(DotProduct(left, std::span(right).first(1), parallel, dot)) == false ||
        std::isnan(DotProduct(left, std::span(right).first(1), graph, dot)) == false)
    {
        return false;
    }

    // 桁落ちを含む入力で、区画境界や縮約順が変わっていないことをビット単位で確認する。
    const std::array mixed{ 1e16, 1.0, -1e16, 3.0, 0.1, -0.2, 1.0, 1e-12, -1.0, 0.3, 0.2 };
    std::array<double, mixed.size()> ones{};
    ones.fill(1.0);
    for (std::size_t size = 2; size <= mixed.size(); ++size)
    {
        const auto a = std::span(mixed).first(size);
        const auto b = std::span(ones).first(size);
        const auto expected = DotProduct(a, b, parallel, dot);
        const auto actual = DotProduct(a, b, graph, dot);
        if (std::bit_cast<std::uint64_t>(actual) != std::bit_cast<std::uint64_t>(expected))
        {
            return false;
        }
    }

    const auto serial = DotProduct(mixed, ones, {}, dot);
    JobSystem single(1);
    if (DotProduct(mixed, ones, { CpuExecutionMode::JobGraph, &single }, dot) != serial ||
        single.GetStatistics().m_Accepted != 0)
    {
        return false;
    }
    auto nested = jobs.Submit([&] { return DotProduct(mixed, ones, graph, dot); });
    if (nested.get() != serial)
    {
        return false;
    }
    JobSystem stopped(2);
    stopped.Stop();
    for (const auto mode : { CpuExecutionMode::Jobs, CpuExecutionMode::JobGraph })
    {
        if (DotProduct(mixed, ones, { mode, &stopped }, dot) != serial ||
            stopped.GetStatistics().m_Accepted != 0)
        {
            return false;
        }
    }

    const auto fixture = MakeMultigridFixture({ 9, 5, 3 }, false);
    if (fixture.has_value() == false)
    {
        return false;
    }
    LinearWorkspace workspace;
    constexpr LinearSolveOptions options{ 1000, 1e-9 };
    std::vector<double> expected(fixture->m_Rhs.size());
    const auto reference = SolveStatic<LinearMethod::JacobiPreconditionedCG>(
        fixture->m_Operator, fixture->m_Rhs, expected, options, workspace);
    if (reference.m_Status != LinearStatus::Converged || VerifyMultigridResult(*fixture, expected) == false)
    {
        return false;
    }
    for (const auto& execution : { simd, parallel, parallel, graph })
    {
        std::vector<double> actual(expected.size());
        const auto result = SolveStatic<LinearMethod::JacobiPreconditionedCG>(
            fixture->m_Operator, fixture->m_Rhs, actual, options, workspace, execution);
        if (result.m_Status != LinearStatus::Converged || VerifyMultigridResult(*fixture, actual) == false)
        {
            return false;
        }
        for (std::size_t i = 0; i < actual.size(); ++i)
        {
            if (std::abs(actual[i] - expected[i]) > 1e-8)
            {
                return false;
            }
        }
    }
    return true;
}

int RunCpuExecutionBenchmark()
{
    using Clock = std::chrono::steady_clock;
    using Microseconds = std::chrono::duration<double, std::micro>;
    JobSystem jobs(4);
    DotWorkspace workspace;
    constexpr std::array labels{ "serial", "simd", "jobs", "job_graph" };
    const std::array paths{ CpuExecution{}, CpuExecution{ CpuExecutionMode::Simd },
        CpuExecution{ CpuExecutionMode::Jobs, &jobs }, CpuExecution{ CpuExecutionMode::JobGraph, &jobs } };
    constexpr std::size_t warmup = 5;
    constexpr std::size_t samples = 100;
    for (const std::size_t count : { 4, 1024, 65536, 1048576 })
    {
        std::vector<double> left(count);
        std::vector<double> right(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            left[i] = static_cast<double>(i % 13) * 0.25;
            right[i] = 2.0 - static_cast<double>(i % 7) * 0.5;
        }
        const double reference = DotProduct(left, right, {}, workspace);
        std::array<std::array<double, samples>, paths.size()> timings{};
        for (std::size_t run = 0; run < warmup + samples; ++run)
        {
            // 測定順とキャッシュの影響が特定の経路に偏らないよう開始位置をずらす。
            for (std::size_t offset = 0; offset < paths.size(); ++offset)
            {
                const auto path = (run + offset) % paths.size();
                const auto start = Clock::now();
                const double actual = DotProduct(left, right, paths[path], workspace);
                const auto duration = Clock::now() - start;
                if (actual != reference)
                {
                    return 1;
                }
                if (run >= warmup)
                {
                    timings[path][run - warmup] = Microseconds(duration).count();
                }
            }
        }
        for (std::size_t path = 0; path < paths.size(); ++path)
        {
            auto& measured = timings[path];
            std::ranges::sort(measured);
            const double median = (measured[samples / 2 - 1] + measured[samples / 2]) * 0.5;
            constexpr std::size_t p95Index = (samples * 95 + 99) / 100 - 1;
            std::printf("cpu_dot_count=%zu path=%s median_us=%.6f p95_us=%.6f dot=%.9g\n",
                count, labels[path], median, measured[p95Index], reference);
        }
    }
    return 0;
}

int RunLinearDispatchBenchmark()
{
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;
    constexpr LinearSolveOptions options{ 2000, 1e-9 };
    constexpr std::size_t repetitions = 3;
    for (const std::uint32_t size : { 8, 32 })
    {
        const auto fixture = MakeMultigridFixture({ size, size, size }, false);
        if (fixture.has_value() == false)
        {
            return 1;
        }
        std::array<LinearWorkspace, 2> workspaces;
        std::array<std::array<double, repetitions>, 2> samples{};
        std::array<LinearSolveResult, 2> results{};
        std::array<double, 2> errors{};
        std::vector<double> values(fixture->m_Rhs.size());
        for (std::size_t run = 0; run <= repetitions; ++run)
        {
            // 実行順を交互にし、初回は Workspace の確保を含むウォームアップとする。
            for (std::size_t pass = 0; pass < results.size(); ++pass)
            {
                const auto path = (run + pass) % results.size();
                std::fill(values.begin(), values.end(), 0.0);
                const auto start = Clock::now();
                results[path] = path == 0 ?
                    Solve(fixture->m_Operator, LinearMethod::JacobiPreconditionedCG, fixture->m_Rhs, values, options, workspaces[path]) :
                    SolveStatic<LinearMethod::JacobiPreconditionedCG>(fixture->m_Operator, fixture->m_Rhs, values, options, workspaces[path]);
                const auto elapsed = Clock::now() - start;
                if (results[path].m_Status != LinearStatus::Converged || VerifyMultigridResult(*fixture, values) == false)
                {
                    return 1;
                }
                for (std::size_t i = 0; i < values.size(); ++i)
                {
                    errors[path] = std::max(errors[path], std::abs(values[i] - fixture->m_Expected[i]));
                }
                if (run > 0)
                {
                    samples[path][run - 1] = Milliseconds(elapsed).count();
                }
            }
        }
        for (std::size_t path = 0; path < results.size(); ++path)
        {
            std::ranges::sort(samples[path]);
            std::printf("linear_grid=%u path=%s median_ms=%.6f iterations=%zu residual_l2=%.9g max_error=%.9g\n",
                size, path == 0 ? "compatible" : "static", samples[path][repetitions / 2],
                results[path].m_Iterations, results[path].m_ResidualNorm, errors[path]);
        }
    }
    return 0;
}

int RunMultigridBenchmark()
{
    using Clock = std::chrono::steady_clock;
    for (const std::uint32_t size : { 8, 32, 64 })
    {
        const auto fixture = MakeMultigridFixture({ size, size, size }, false);
        if (fixture.has_value() == false)
        {
            return 1;
        }
        for (const bool useMultigrid : { false, true })
        {
            std::array<double, 3> setup{};
            std::array<double, 3> solve{};
            std::array<double, 3> total{};
            LinearSolveResult result;
            for (std::size_t sample = 0; sample <= setup.size(); ++sample)
            {
                const auto start = Clock::now();
                LinearWorkspace workspace;
                auto multigrid = useMultigrid ? GeometricMultigrid::Create(fixture->m_Operator) : std::nullopt;
                if (useMultigrid && multigrid.has_value() == false)
                {
                    return 1;
                }
                std::vector<double> values(fixture->m_Rhs.size());
                const auto prepared = Clock::now();
                const LinearSolveOptions options{ 2000, 1e-9 };
                result = useMultigrid ? multigrid->Solve(fixture->m_Rhs, values, options) :
                    Solve(fixture->m_Operator, LinearMethod::JacobiPreconditionedCG, fixture->m_Rhs, values, options, workspace);
                const auto finished = Clock::now();
                if (result.m_Status != LinearStatus::Converged || VerifyMultigridResult(*fixture, values) == false)
                {
                    std::fprintf(stderr, "Multigrid comparison failed: size=%u method=%s steps=%zu residual=%.9g\n",
                        size, useMultigrid ? "MG" : "PCG", result.m_Iterations, result.m_ResidualNorm);
                    return 1;
                }
                if (sample > 0)
                {
                    setup[sample - 1] = std::chrono::duration<double, std::milli>(prepared - start).count();
                    solve[sample - 1] = std::chrono::duration<double, std::milli>(finished - prepared).count();
                    total[sample - 1] = std::chrono::duration<double, std::milli>(finished - start).count();
                }
            }
            std::sort(setup.begin(), setup.end());
            std::sort(solve.begin(), solve.end());
            std::sort(total.begin(), total.end());
            std::printf("grid=%u method=%s setup_ms=%.6f solve_ms=%.6f total_ms=%.6f steps=%zu relative_residual=%.9g\n",
                size, useMultigrid ? "MG" : "PCG", setup[1], solve[1], total[1], result.m_Iterations,
                result.m_ResidualNorm / LinearNorm(fixture->m_Rhs));
        }
    }
    return 0;
}

int RunGridDifferentialBenchmark()
{
    using Clock = std::chrono::steady_clock;
    using Nanoseconds = std::chrono::duration<double, std::nano>;
    constexpr std::uint32_t width = 48;
    constexpr std::uint32_t tileWidth = SparseTileGrid::TileWidth;
    constexpr std::uint32_t axisTiles = width / tileWidth;
    constexpr GridPosition spacing{ 0.5, 1.0, 2.0 };
    constexpr std::size_t repetitions = 5;
    const auto geometry = *GridGeometry::Create({}, spacing, { width, width, width });
    const auto isInterior = [](const GridIndex& cell)
    {
        return std::ranges::all_of(cell, [](std::uint32_t i) { return i > 0 && i < width - 1; });
    };
    // 外周セルの中心値をゼロにすると、ゼロ Dirichlet の鏡像セルもゼロになる。
    // この入力では Dense の外周境界と Sparse のゼロ背景を同じ値で比較できる。
    const auto field = SampleField(geometry, GridPlacement::CellCentered, std::nullopt,
        [&](GridIndex cell, GridPosition)
        {
            return isInterior(cell) ? static_cast<double>(cell[0] * cell[0] + cell[1] + 2 * cell[2]) : 0.0;
        });
    const auto view = field.View();
    GridBoundary boundary{};
    for (auto& axis : boundary)
    {
        axis = { { GridBoundaryType::Dirichlet, 0.0 }, { GridBoundaryType::Dirichlet, 0.0 } };
    }

    std::vector<GridIndex> interiorCells;
    std::vector<GridIndex> boundaryCells;
    std::vector<GridIndex> tiles;
    for (std::uint32_t z = 0; z < width; ++z)
    {
        for (std::uint32_t y = 0; y < width; ++y)
        {
            for (std::uint32_t x = 0; x < width; ++x)
            {
                const GridIndex cell{ x, y, z };
                auto& group = isInterior(cell) ? interiorCells : boundaryCells;
                group.push_back(cell);
                if (x % tileWidth == 0 && y % tileWidth == 0 && z % tileWidth == 0)
                {
                    tiles.push_back({ x / tileWidth, y / tileWidth, z / tileWidth });
                }
            }
        }
    }
    auto sparse = SparseTileGrid::Create({ width, width, width }, tiles);
    if (sparse.has_value() == false)
    {
        return 1;
    }
    for (const auto& group : { std::span<const GridIndex>(interiorCells), std::span<const GridIndex>(boundaryCells) })
    {
        for (const auto& cell : group)
        {
            if (sparse->Set(cell, *view.TryGet(cell)) == false)
            {
                return 1;
            }
        }
    }

    std::vector<double> interiorOutput(interiorCells.size());
    std::vector<double> boundaryOutput(boundaryCells.size());
    std::vector<SparseTileGrid::TileValues> sparseOutput(tiles.size());
    std::array<double, repetitions> interiorTimes{};
    std::array<double, repetitions> boundaryTimes{};
    std::array<double, repetitions> sparseTimes{};
    const auto runDense = [&](std::span<const GridIndex> group, std::span<double> output)
    {
        for (std::size_t i = 0; i < group.size(); ++i)
        {
            output[i] = Laplacian(geometry, view, boundary, group[i]).value_or(std::numeric_limits<double>::quiet_NaN());
        }
    };
    for (std::size_t pass = 0; pass <= repetitions; ++pass)
    {
        const auto start = Clock::now();
        runDense(interiorCells, interiorOutput);
        const auto interiorEnd = Clock::now();
        runDense(boundaryCells, boundaryOutput);
        const auto boundaryEnd = Clock::now();
        if (sparse->ApplyLaplacian(spacing, sparseOutput) == false)
        {
            return 1;
        }
        const auto sparseEnd = Clock::now();
        if (pass > 0)
        {
            interiorTimes[pass - 1] = Nanoseconds(interiorEnd - start).count() / static_cast<double>(interiorCells.size());
            boundaryTimes[pass - 1] = Nanoseconds(boundaryEnd - interiorEnd).count() / static_cast<double>(boundaryCells.size());
            sparseTimes[pass - 1] = Nanoseconds(sparseEnd - boundaryEnd).count() / static_cast<double>(field.m_Values.size());
        }
    }

    double maximumError = 0.0;
    const auto compare = [&](std::span<const GridIndex> group, std::span<const double> output)
    {
        for (std::size_t i = 0; i < group.size(); ++i)
        {
            const auto& cell = group[i];
            const auto tile = cell[0] / tileWidth + axisTiles * (cell[1] / tileWidth + axisTiles * (cell[2] / tileWidth));
            const auto sample = cell[0] % tileWidth + tileWidth * (cell[1] % tileWidth + tileWidth * (cell[2] % tileWidth));
            const double error = std::abs(output[i] - sparseOutput[tile][sample]);
            if (std::isfinite(error) == false)
            {
                return false;
            }
            maximumError = std::max(maximumError, error);
        }
        return true;
    };
    if (compare(interiorCells, interiorOutput) == false || compare(boundaryCells, boundaryOutput) == false)
    {
        return 1;
    }
    std::ranges::sort(interiorTimes);
    std::ranges::sort(boundaryTimes);
    std::ranges::sort(sparseTimes);
    std::printf("differential_grid=%u dense_interior_cells=%zu dense_boundary_cells=%zu sparse_tiles=%zu "
        "dense_interior_ns_per_cell=%.3f dense_boundary_ns_per_cell=%.3f sparse_ns_per_cell=%.3f max_error=%.9g\n",
        width, interiorCells.size(), boundaryCells.size(), tiles.size(), interiorTimes[repetitions / 2],
        boundaryTimes[repetitions / 2], sparseTimes[repetitions / 2], maximumError);
    return maximumError <= 1e-12 ? 0 : 1;
}

bool RunGridDifferentialSelfTests()
{
    const auto coarse = MeasureConvergence(16);
    const auto fine = MeasureConvergence(32);
    const double periodicRatio = coarse.m_PeriodicLaplacian / fine.m_PeriodicLaplacian;
    const double dirichletRatio = coarse.m_DirichletBoundaryGradient / fine.m_DirichletBoundaryGradient;
    std::printf("periodic_laplacian_error_ratio=%.5f dirichlet_face_gradient_error_ratio=%.5f\n",
        periodicRatio, dirichletRatio);
    return VerifyBoundaryStencils() && VerifyCheckedDifferential() && VerifyDifferentialIdentities() &&
        VerifySparseDifferential() && periodicRatio > 3.8 && periodicRatio < 4.2 && dirichletRatio > 1.9 && dirichletRatio < 2.1;
}

bool RunNumericalGridSelfTests()
{
    const auto geometry = GridGeometry::Create({ -2.0, 1.0, 4.0 }, { 0.1, 0.5, 2.0 }, { 2, 3, 4 });
    return geometry.has_value() && VerifyGeometry(*geometry) && VerifyLayouts(*geometry) && VerifyViews(*geometry) &&
        VerifyDenseView(*geometry) && VerifyGridInterpolation();
}

void RunPhysicsFieldSelfTests()
{
    // ScalarFieldの具体型を同じ入口へ集約し、Field追加時のStartup接続漏れを防ぎます。
    RunElectricPotentialFieldSelfTests();
    RunTemperatureFieldSelfTests();
}

} // namespace Raven::ph::tests
