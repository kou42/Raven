// Continuum Advanced Candidates CA05 のテストです（Raven_Continuum_CA00_Baseline.md CA05）。
// 組立なしの剛性作用（LinearElasticStiffnessOperator）が CSR の K と一致することを確かめます。
// 判定は Check で数えるため、assert が無効になる Release でも同じ検証が有効です。
#include "ContinuumTestSupport.h"
#include "Raven/Physics/Continuum/LinearElasticMatrixFree.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>
#include <vector>

namespace ContinuumTest
{
namespace RavenMath = Raven::math;

// 閾値（CA00 Baseline CA05。開始時に固定し、実施中に緩めない）。
constexpr double ApplyTolerance = 1e-12;
// 以下は Baseline にない追加の照合です。
constexpr double DiagonalTolerance = 1e-12;
constexpr double SolutionTolerance = 1e-9;

std::vector<double> CsrDiagonal(const MathSparseMatrix& matrix)
{
    std::vector<double> diagonal(matrix.GetSize(), 0.0);
    const bool isRead = matrix.GetDiagonal(diagonal);
    Check(isRead, "precondition: CSR diagonal");
    return diagonal;
}

// 立方体（n = 4、8）で、乱数の x に対する K x と対角が CSR と一致することを確かめます。
void TestApplyMatchesCsr()
{
    for (const double poissonRatio : {0.3, 0.49})
    {
        for (const std::uint32_t n : {4u, 8u})
        {
            const TetMeshData mesh = MakeBox(n, n, n, 1.0 / n);
            const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, poissonRatio);
            const auto csr = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
            const auto op = Continuum::LinearElasticStiffnessOperator::Build(mesh.m_Points, mesh.m_Cells, material);
            if (csr.HasValue() == false || op.HasValue() == false)
            {
                Check(false, "apply: built");
                continue;
            }
            Check(op->GetSize() == csr->GetSize(), "apply: same size");
            std::mt19937 random(n + 17);
            std::uniform_real_distribution<double> distribution(-1.0, 1.0);
            double maxRelative = 0.0;
            for (int sample = 0; sample < 4; ++sample)
            {
                std::vector<double> x(op->GetSize(), 0.0);
                for (double& value : x)
                {
                    value = distribution(random);
                }
                const std::vector<double> reference = Multiply(*csr, x);
                std::vector<double> product(op->GetSize(), 0.0);
                Check(op->Apply(x, product), "apply: accepted");
                double difference = 0.0;
                for (std::size_t dof = 0; dof < product.size(); ++dof)
                {
                    difference = std::max(difference, std::abs(product[dof] - reference[dof]));
                }
                const double relative = difference / MaxAbs(reference);
                maxRelative = std::max(maxRelative, relative);
                Check(relative <= ApplyTolerance, "apply: K x == CSR K x");
            }
            const std::vector<double> csrDiagonal = CsrDiagonal(*csr);
            std::vector<double> diagonal(op->GetSize(), 0.0);
            Check(op->GetDiagonal(diagonal), "diagonal: accepted");
            double diagonalDifference = 0.0;
            for (std::size_t dof = 0; dof < diagonal.size(); ++dof)
            {
                diagonalDifference = std::max(diagonalDifference, std::abs(diagonal[dof] - csrDiagonal[dof]));
            }
            Check(diagonalDifference <= DiagonalTolerance * MaxAbs(csrDiagonal), "diagonal: == CSR diagonal");
            std::printf("apply nu=%.2f n=%u: dofs %zu, max |Kx - Kx_csr| / max|Kx_csr| = %.3e, max diagonal difference %.3e, storage matrix-free %zu B, CSR %zu B\n",
                        poissonRatio, n, op->GetSize(), maxRelative, diagonalDifference, op->GetStorageBytes(), csr->GetStorageBytes());
        }
    }
}

// 片持ち立方体（x = 0 面を全固定、体積力）を、同じ Jacobi 前処理の PCG で CSR と組立なしの両方で解き、解が一致することを確かめます。
void TestSolveMatchesCsr()
{
    const TetMeshData mesh = MakeBox(6, 6, 6, 1.0 / 6.0);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, 0.3);
    const auto csr = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    const auto op = Continuum::LinearElasticStiffnessOperator::Build(mesh.m_Points, mesh.m_Cells, material);
    const std::vector<MathDVec3> forces(mesh.m_Cells.size(), MathDVec3{0.0, 0.0, -1.0});
    const auto load = Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, forces);
    if (csr.HasValue() == false || op.HasValue() == false || load.HasValue() == false)
    {
        Check(false, "solve: built");
        return;
    }
    std::vector<std::size_t> freeDofs;
    for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (mesh.m_Points[node].x > 1e-12)
        {
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                freeDofs.push_back(3 * node + axis);
            }
        }
    }
    std::vector<double> rhs;
    std::vector<double> freeDiagonal;
    std::vector<double> diagonal(op->GetSize(), 0.0);
    Check(op->GetDiagonal(diagonal), "solve: diagonal");
    for (const std::size_t dof : freeDofs)
    {
        rhs.push_back((*load)[dof]);
        freeDiagonal.push_back(diagonal[dof]);
    }
    const auto jacobi = RavenMath::MatrixFreeJacobi<double>::FromDiagonal(freeDiagonal);
    if (jacobi.has_value() == false)
    {
        Check(false, "solve: jacobi");
        return;
    }
    RavenMath::IterativeSolveOptions<double> options;
    options.m_Tolerance = 1e-12;
    options.m_MaxIterations = 10000;
    const FreeDofOperator<MathSparseMatrix> csrFree(*csr, freeDofs);
    const FreeDofOperator<Continuum::LinearElasticStiffnessOperator> matrixFree(*op, freeDofs);
    std::vector<double> csrSolution(freeDofs.size(), 0.0);
    std::vector<double> matrixFreeSolution(freeDofs.size(), 0.0);
    const auto csrResult = RavenMath::SolveMatrixFreePCG<double>(csrFree, rhs, csrSolution, *jacobi, options);
    const auto matrixFreeResult = RavenMath::SolveMatrixFreePCG<double>(matrixFree, rhs, matrixFreeSolution, *jacobi, options);
    Check(csrResult.m_Status == RavenMath::MatrixFreeStatus::Converged && matrixFreeResult.m_Status == RavenMath::MatrixFreeStatus::Converged, "solve: both converged");
    double difference = 0.0;
    for (std::size_t i = 0; i < csrSolution.size(); ++i)
    {
        difference = std::max(difference, std::abs(csrSolution[i] - matrixFreeSolution[i]));
    }
    const double relative = difference / MaxAbs(csrSolution);
    std::printf("solve cantilever n=6: unknowns %zu, iterations CSR %zu / matrix-free %zu, max |u_mf - u_csr| / max|u_csr| = %.3e\n", freeDofs.size(),
                csrResult.m_Iterations, matrixFreeResult.m_Iterations, relative);
    Check(relative <= SolutionTolerance, "solve: matrix-free solution == CSR solution");
}

void TestContracts()
{
    const TetMeshData mesh = MakeBox(1, 1, 1, 1.0);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, 0.3);
    const auto expectFailure = [&](std::span<const MathDVec3> points, std::span<const ContinuumTetCell> cells, Continuum::ContinuumStatus status,
                                   std::uint64_t element, const char* name)
    {
        const auto op = Continuum::LinearElasticStiffnessOperator::Build(points, cells, material);
        Check(op.HasValue() == false, name);
        if (op.HasValue() == false)
        {
            Check(op.GetError().m_Status == status && op.GetError().m_Element == element, name);
        }
    };
    expectFailure({}, mesh.m_Cells, Continuum::ContinuumStatus::EmptyInput, Continuum::ContinuumError::NoElement, "contract: empty points");
    expectFailure(mesh.m_Points, {}, Continuum::ContinuumStatus::EmptyInput, Continuum::ContinuumError::NoElement, "contract: empty cells");
    std::vector<ContinuumTetCell> outOfRange = mesh.m_Cells;
    outOfRange[2][3] = static_cast<std::uint32_t>(mesh.m_Points.size());
    expectFailure(mesh.m_Points, outOfRange, Continuum::ContinuumStatus::IndexOutOfRange, 2, "contract: node out of range");
    std::vector<ContinuumTetCell> inverted = mesh.m_Cells;
    std::swap(inverted[5][1], inverted[5][2]);
    expectFailure(mesh.m_Points, inverted, Continuum::ContinuumStatus::InvertedElement, 5, "contract: inverted cell");
    std::vector<MathDVec3> flat = mesh.m_Points;
    for (MathDVec3& point : flat)
    {
        point.z = 0.0;
    }
    expectFailure(flat, mesh.m_Cells, Continuum::ContinuumStatus::DegenerateElement, 0, "contract: degenerate cell");
    std::vector<MathDVec3> nan = mesh.m_Points;
    nan[mesh.m_Cells[0][0]].x = std::numeric_limits<double>::quiet_NaN();
    expectFailure(nan, mesh.m_Cells, Continuum::ContinuumStatus::NonFiniteInput, 0, "contract: NaN point");

    // どのセルにも属さない節点を加えると、その行は 0 になります（CSR と同じ）。
    std::vector<MathDVec3> withIsolated = mesh.m_Points;
    withIsolated.push_back({5.0, 5.0, 5.0});
    const auto op = Continuum::LinearElasticStiffnessOperator::Build(withIsolated, mesh.m_Cells, material);
    if (op.HasValue() == false)
    {
        Check(false, "contract: isolated node built");
        return;
    }
    std::vector<double> x(op->GetSize(), 1.0);
    std::vector<double> y(op->GetSize(), 7.0);
    Check(op->Apply(x, y) && y[y.size() - 1] == 0.0 && y[y.size() - 2] == 0.0 && y[y.size() - 3] == 0.0, "contract: isolated node row is zero");
    std::vector<double> diagonal(op->GetSize(), 0.0);
    Check(op->GetDiagonal(diagonal) && diagonal.back() == 0.0, "contract: isolated node diagonal is zero");
    // 長さの不一致・同じ領域は false で、出力を変えません。
    std::vector<double> shortOutput(op->GetSize() - 1, 7.0);
    Check(op->Apply(x, shortOutput) == false && shortOutput[0] == 7.0, "contract: short output rejected");
    std::vector<double> shortInput(op->GetSize() - 1, 1.0);
    std::vector<double> output(op->GetSize(), 7.0);
    Check(op->Apply(shortInput, output) == false && output[0] == 7.0, "contract: short input rejected");
    Check(op->Apply(x, x) == false && x[0] == 1.0, "contract: aliasing rejected");
    std::vector<double> shortDiagonal(op->GetSize() - 1, 0.0);
    Check(op->GetDiagonal(shortDiagonal) == false, "contract: short diagonal rejected");
}
}

int main()
{
    ContinuumTest::TestApplyMatchesCsr();
    ContinuumTest::TestSolveMatchesCsr();
    ContinuumTest::TestContracts();
    if (ContinuumTest::g_FailureCount != 0)
    {
        std::printf("ContinuumMatrixFreeTests: %d failure(s)\n", ContinuumTest::g_FailureCount);
        return 1;
    }
    std::printf("ContinuumMatrixFreeTests: all passed\n");
    return 0;
}
