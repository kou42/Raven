// Continuum Advanced Candidates CA06 のテストです（平均節点圧力。Raven_Continuum_Roadmap.md §19）。
// 判定は Check で数えるため、assert が無効になる Release でも同じ検証が有効です。
#include "ContinuumTestSupport.h"
#include "Raven/Physics/Continuum/AveragedNodalPressure.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <vector>

namespace ContinuumTest
{
namespace RavenMath = Raven::math;

// 閾値（CA06 の開始時に固定し、実施中に緩めない）。
constexpr double RigidTolerance = 1e-12;
constexpr double PatchTolerance = 1e-10;
constexpr double ConvergenceRatioMin = 3.0;
constexpr std::size_t SolveIterationLimit = 10000;

// 厳密な対称性（CSR の (p, q) と (q, p) が同じ値）を確かめます。
bool IsExactlySymmetric(const MathSparseMatrix& matrix)
{
    const auto offsets = matrix.GetRowOffsets();
    const auto columns = matrix.GetColumnIndices();
    const auto values = matrix.GetValues();
    for (std::size_t row = 0; row < matrix.GetSize(); ++row)
    {
        for (std::size_t position = offsets[row]; position < offsets[row + 1]; ++position)
        {
            const std::size_t column = columns[position];
            bool isFound = false;
            for (std::size_t other = offsets[column]; other < offsets[column + 1]; ++other)
            {
                if (columns[other] == row)
                {
                    isFound = values[other] == values[position];
                    break;
                }
            }
            if (isFound == false)
            {
                return false;
            }
        }
    }
    return true;
}

// 剛体運動（並進 3、回転 3）が K の零空間にあり、K が厳密に対称であることを確かめます。
void TestRigidModesAndSymmetry()
{
    const TetMeshData mesh = MakeBox(3, 4, 2, 0.25);
    for (const double poissonRatio : {0.3, 0.4999})
    {
        const auto stiffness = Continuum::AssembleAveragedNodalPressureStiffness(mesh.m_Points, mesh.m_Cells, MakeMaterial(1.0, poissonRatio));
        if (stiffness.HasValue() == false)
        {
            Check(false, "rigid: assembled");
            continue;
        }
        Check(IsExactlySymmetric(*stiffness), "rigid: exactly symmetric");
        double scale = 0.0;
        for (const double value : stiffness->GetValues())
        {
            scale = std::max(scale, std::abs(value));
        }
        double maxResidual = 0.0;
        for (std::size_t mode = 0; mode < 6; ++mode)
        {
            std::vector<double> motion(3 * mesh.m_Points.size(), 0.0);
            double motionScale = 0.0;
            for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
            {
                const MathDVec3& p = mesh.m_Points[node];
                std::array<double, 3> value{};
                if (mode < 3)
                {
                    value[mode] = 1.0;
                }
                else
                {
                    // 軸 mode − 3 まわりの微小回転 ω × p。
                    const std::size_t axis = mode - 3;
                    const MathDVec3 omega{axis == 0 ? 1.0 : 0.0, axis == 1 ? 1.0 : 0.0, axis == 2 ? 1.0 : 0.0};
                    const MathDVec3 cross = MathDVec3::Cross(omega, p);
                    value = {cross.x, cross.y, cross.z};
                }
                for (std::size_t i = 0; i < 3; ++i)
                {
                    motion[3 * node + i] = value[i];
                    motionScale = std::max(motionScale, std::abs(value[i]));
                }
            }
            const std::vector<double> product = Multiply(*stiffness, motion);
            maxResidual = std::max(maxResidual, MaxAbs(product) / (scale * motionScale));
        }
        std::printf("rigid modes nu=%.4f: max |K r| / (max|K| max|r|) = %.3e, nnz %zu\n", poissonRatio, maxResidual, stiffness->GetValues().size());
        Check(maxResidual <= RigidTolerance, "rigid: K r == 0");
    }
    const auto standard = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, MakeMaterial(1.0, 0.3));
    if (standard.HasValue())
    {
        std::printf("rigid modes: standard P1 nnz %zu\n", standard->GetValues().size());
    }
}

// Patch test: 境界の全節点に一様ひずみの変位 u = A x + c を与え、内部節点を解くと、内部も同じ一様変位になります。
void TestPatch()
{
    const TetMeshData mesh = MakeBox(4, 4, 4, 0.25);
    const double a[3][3] = {{1e-3, 2e-4, -3e-4}, {-1e-4, -5e-4, 4e-4}, {2.5e-4, 1e-4, 7e-4}};
    const MathDVec3 c{0.01, -0.02, 0.03};
    const auto exact = [&](const MathDVec3& p)
    {
        return std::array<double, 3>{a[0][0] * p.x + a[0][1] * p.y + a[0][2] * p.z + c.x, a[1][0] * p.x + a[1][1] * p.y + a[1][2] * p.z + c.y,
                                     a[2][0] * p.x + a[2][1] * p.y + a[2][2] * p.z + c.z};
    };
    for (const double poissonRatio : {0.3, 0.49, 0.4999})
    {
        const auto stiffness = Continuum::AssembleAveragedNodalPressureStiffness(mesh.m_Points, mesh.m_Cells, MakeMaterial(1.0, poissonRatio));
        if (stiffness.HasValue() == false)
        {
            Check(false, "patch: assembled");
            continue;
        }
        std::vector<Continuum::DirichletCondition> conditions;
        for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
        {
            if (IsOnBoxBoundary(mesh.m_Points[node], {1.0, 1.0, 1.0}) == true)
            {
                const std::array<double, 3> value = exact(mesh.m_Points[node]);
                for (std::uint32_t axis = 0; axis < 3; ++axis)
                {
                    conditions.push_back({node, axis, value[axis]});
                }
            }
        }
        const std::vector<double> load(3 * mesh.m_Points.size(), 0.0);
        RavenMath::IterativeSolveOptions<double> options;
        options.m_Tolerance = 1e-14;
        options.m_MaxIterations = SolveIterationLimit;
        const auto result = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, load, conditions, options);
        if (result.HasValue() == false)
        {
            Check(false, "patch: solved");
            continue;
        }
        double error = 0.0;
        double scale = 0.0;
        for (std::size_t node = 0; node < mesh.m_Points.size(); ++node)
        {
            const std::array<double, 3> value = exact(mesh.m_Points[node]);
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                error = std::max(error, std::abs(result->m_Displacement[3 * node + axis] - value[axis]));
                scale = std::max(scale, std::abs(value[axis]));
            }
        }
        std::printf("patch nu=%.4f: PCG status %d, iterations %zu, max |u - u_exact| / max|u_exact| = %.3e\n", poissonRatio,
                    static_cast<int>(result->m_Solve.m_Status), result->m_Solve.m_Iterations, error / scale);
        Check(error <= PatchTolerance * scale, "patch: affine displacement reproduced");
    }
}

struct ManufacturedRecord
{
    bool m_IsSolved = false;
    RavenMath::MatrixFreeStatus m_Status = RavenMath::MatrixFreeStatus::InvalidInput;
    std::size_t m_Iterations = 0;
    double m_L2Error = 0.0;
};

// CM04 (b) と同じ製造解（u = sin(πx) sin(πy) sin(πz)·(1, 1, 1)、全境界で u = 0、節点重み V_a の L2 誤差）です。
ManufacturedRecord RunManufactured(std::uint32_t n, double poissonRatio, bool isAveraged)
{
    ManufacturedRecord record;
    const TetMeshData mesh = MakeBox(n, n, n, 1.0 / n);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, poissonRatio);
    const auto stiffness = isAveraged ? Continuum::AssembleAveragedNodalPressureStiffness(mesh.m_Points, mesh.m_Cells, material)
                                      : Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    if (stiffness.HasValue() == false)
    {
        return record;
    }
    std::vector<double> load(3 * mesh.m_Points.size(), 0.0);
    std::vector<double> weight(mesh.m_Points.size(), 0.0);
    for (const ContinuumTetCell& cell : mesh.m_Cells)
    {
        const double volume = SignedVolume6(mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]) / 6.0;
        const MathDVec3 centroid = (mesh.m_Points[cell[0]] + mesh.m_Points[cell[1]] + mesh.m_Points[cell[2]] + mesh.m_Points[cell[3]]) * 0.25;
        const MathDVec3 force = ManufacturedForce(material, centroid);
        for (const std::uint32_t node : cell)
        {
            load[3 * node] += force.x * volume / 4.0;
            load[3 * node + 1] += force.y * volume / 4.0;
            load[3 * node + 2] += force.z * volume / 4.0;
            weight[node] += volume / 4.0;
        }
    }
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (IsOnBoxBoundary(mesh.m_Points[node], {1.0, 1.0, 1.0}) == true)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                conditions.push_back({node, axis, 0.0});
            }
        }
    }
    RavenMath::IterativeSolveOptions<double> options;
    options.m_Tolerance = 1e-12;
    options.m_MaxIterations = SolveIterationLimit;
    const auto result = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, load, conditions, options);
    if (result.HasValue() == false)
    {
        return record;
    }
    record.m_IsSolved = true;
    record.m_Status = result->m_Solve.m_Status;
    record.m_Iterations = result->m_Solve.m_Iterations;
    double sum = 0.0;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        const MathDVec3 exact = ManufacturedDisplacement(mesh.m_Points[node]);
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            const double difference = result->m_Displacement[3 * node + axis] - exact[axis];
            sum += weight[node] * difference * difference;
        }
    }
    record.m_L2Error = std::sqrt(sum);
    return record;
}

// 判定: ν = 0.3 で n = 8 → 16 の比が 3.0 以上（収束を壊さない）。ν = 0.49、0.499、0.4999 でも n = 8 → 16 の比が 3.0 以上（CA01 で標準の P1 が下回った尺度）。
// 開始時の判定「ν ≥ 0.49 で n = 16 の L2 誤差が標準の P1 より小さい」は初回実行で不成立だったため、ユーザーの選択で比の判定に変えました（Roadmap §19）。
// 標準の P1 との誤差の比較は表示と Release の計測（ContinuumAdvancedBenchmarks の n = 32）に残します。
void TestManufacturedConvergence()
{
    for (const double poissonRatio : {0.3, 0.45, 0.49, 0.499, 0.4999})
    {
        std::array<double, 3> averagedErrors{};
        std::array<double, 3> standardErrors{};
        const std::array<std::uint32_t, 3> sizes{4, 8, 16};
        for (std::size_t index = 0; index < sizes.size(); ++index)
        {
            const ManufacturedRecord averaged = RunManufactured(sizes[index], poissonRatio, true);
            const ManufacturedRecord standard = RunManufactured(sizes[index], poissonRatio, false);
            Check(averaged.m_IsSolved && standard.m_IsSolved, "manufactured: solved");
            Check(averaged.m_Status == RavenMath::MatrixFreeStatus::Converged, "manufactured: averaged PCG converged");
            averagedErrors[index] = averaged.m_L2Error;
            standardErrors[index] = standard.m_L2Error;
            std::printf("manufactured nu=%.4f n=%2u: averaged L2 %.6e (status %d, its %zu)", poissonRatio, sizes[index], averaged.m_L2Error,
                        static_cast<int>(averaged.m_Status), averaged.m_Iterations);
            if (index > 0)
            {
                std::printf(" ratio %.4f", averagedErrors[index - 1] / averagedErrors[index]);
            }
            std::printf(" | standard L2 %.6e (status %d, its %zu)", standard.m_L2Error, static_cast<int>(standard.m_Status), standard.m_Iterations);
            if (index > 0)
            {
                std::printf(" ratio %.4f", standardErrors[index - 1] / standardErrors[index]);
            }
            std::printf("\n");
        }
        if (poissonRatio == 0.3)
        {
            Check(averagedErrors[1] / averagedErrors[2] >= ConvergenceRatioMin, "manufactured: nu=0.3 ratio >= 3");
        }
        if (poissonRatio >= 0.49)
        {
            Check(averagedErrors[1] / averagedErrors[2] >= ConvergenceRatioMin, "manufactured: nu>=0.49 ratio >= 3");
        }
    }
}

void TestFailures()
{
    const TetMeshData mesh = MakeBox(1, 1, 1, 1.0);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, 0.3);
    const auto expectFailure = [&](std::span<const MathDVec3> points, std::span<const ContinuumTetCell> cells, Continuum::ContinuumStatus status,
                                   std::uint64_t element, const char* name)
    {
        const auto result = Continuum::AssembleAveragedNodalPressureStiffness(points, cells, material);
        Check(result.HasValue() == false, name);
        if (result.HasValue() == false)
        {
            Check(result.GetError().m_Status == status && result.GetError().m_Element == element, name);
        }
    };
    expectFailure({}, mesh.m_Cells, Continuum::ContinuumStatus::EmptyInput, Continuum::ContinuumError::NoElement, "failure: empty points");
    expectFailure(mesh.m_Points, {}, Continuum::ContinuumStatus::EmptyInput, Continuum::ContinuumError::NoElement, "failure: empty cells");
    std::vector<ContinuumTetCell> outOfRange = mesh.m_Cells;
    outOfRange[1][0] = static_cast<std::uint32_t>(mesh.m_Points.size());
    expectFailure(mesh.m_Points, outOfRange, Continuum::ContinuumStatus::IndexOutOfRange, 1, "failure: node out of range");
    std::vector<ContinuumTetCell> inverted = mesh.m_Cells;
    std::swap(inverted[3][1], inverted[3][2]);
    expectFailure(mesh.m_Points, inverted, Continuum::ContinuumStatus::InvertedElement, 3, "failure: inverted cell");
    // どのセルにも属さない節点の行は 0 です。
    std::vector<MathDVec3> withIsolated = mesh.m_Points;
    withIsolated.push_back({4.0, 4.0, 4.0});
    const auto isolated = Continuum::AssembleAveragedNodalPressureStiffness(withIsolated, mesh.m_Cells, material);
    Check(isolated.HasValue() && isolated->GetRowOffsets()[3 * withIsolated.size()] == isolated->GetRowOffsets()[3 * mesh.m_Points.size()],
          "failure: isolated node has empty rows");
}
}

int main()
{
    ContinuumTest::TestRigidModesAndSymmetry();
    ContinuumTest::TestPatch();
    ContinuumTest::TestManufacturedConvergence();
    ContinuumTest::TestFailures();
    if (ContinuumTest::g_FailureCount != 0)
    {
        std::printf("ContinuumLockingTests: %d failure(s)\n", ContinuumTest::g_FailureCount);
        return 1;
    }
    std::printf("ContinuumLockingTests: all passed\n");
    return 0;
}
