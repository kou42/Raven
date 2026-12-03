#include "Raven/Physics/Tests/PhysicsFieldSelfTests.h"

#include "Raven/Physics/Field/DenseSDF.h"
#include "Raven/Physics/Numerical/Linear/PoissonOperator.h"
#include "Raven/Physics/Numerical/Operators/GridDifferential.h"
#include "Raven/Physics/Tests/ElectricPotentialFieldSelfTests.h"
#include "Raven/Physics/Tests/TemperatureFieldSelfTests.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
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
    if (CurlFacesToEdge(geometry, gradients, GridAxis::Z, {}).has_value())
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

bool RunLinearSolverSelfTests()
{
    return VerifyLinearIterations() && VerifyPoisson();
}

bool RunGridDifferentialSelfTests()
{
    const auto coarse = MeasureConvergence(16);
    const auto fine = MeasureConvergence(32);
    const double periodicRatio = coarse.m_PeriodicLaplacian / fine.m_PeriodicLaplacian;
    const double dirichletRatio = coarse.m_DirichletBoundaryGradient / fine.m_DirichletBoundaryGradient;
    std::printf("periodic_laplacian_error_ratio=%.5f dirichlet_face_gradient_error_ratio=%.5f\n",
        periodicRatio, dirichletRatio);
    return VerifyBoundaryStencils() && VerifyDifferentialIdentities() &&
        periodicRatio > 3.8 && periodicRatio < 4.2 && dirichletRatio > 1.9 && dirichletRatio < 2.1;
}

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
