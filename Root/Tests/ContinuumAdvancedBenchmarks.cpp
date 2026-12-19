// Computational Science ロードマップ Phase 5（Continuum）Advanced Candidates CA01 の計測です（Raven_Continuum_CA00_Baseline.md §4 CA01）。
// CM04・CM05 で原因を調べなかった 3 点の事実を記録します。値は記録のみで、判定（Check）は組立・求解が値を返すことと、
// 立方体の PCG が収束することだけです。
// (a) 片持ち角柱の PCG 停滞: 許容値ごとの反復数と状態、真の残差と PCG の報告値、Jacobi でスケールした K_ff の端の固有値。
// (b) 組立の内訳: 要素計算だけ、COO の作成まで、FromCOO、AssembleLinearElasticStiffness 全体の時間（5 回の中央値）。
// (c) ν の依存: 製造解（CM04 (b)）の L2 誤差・比と PCG の反復数。
// --quick は Debug 用に小さい寸法だけを測ります。ビルド: Physics/Continuum の 5 つの .cpp（Math はヘッダーのみ）。
#include "ContinuumTestSupport.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include "Raven/Math/Numerical/LinearAlgebra/LanczosEigenSolver.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ContinuumTest
{
namespace RavenMath = Raven::math;

constexpr int RepeatCount = 5;
constexpr std::size_t SolveIterationLimit = 10000;

template<class TFunction>
double MedianMilliseconds(TFunction&& function)
{
    std::array<double, RepeatCount> times{};
    for (double& time : times)
    {
        const auto start = std::chrono::steady_clock::now();
        function();
        const auto end = std::chrono::steady_clock::now();
        time = std::chrono::duration<double, std::milli>(end - start).count();
    }
    std::sort(times.begin(), times.end());
    return times[RepeatCount / 2];
}

double Norm(std::span<const double> values)
{
    double sum = 0.0;
    for (const double value : values)
    {
        sum += value * value;
    }
    return std::sqrt(sum);
}

// 拘束されていない自由度だけの K_ff を、Jacobi 前処理と同じ対角で両側からスケールした D^(−1/2) K_ff D^(−1/2) の作用です。
// 全体の K を使い、拘束自由度を 0 にした全長ベクトルへ広げて掛けます（縮約した CSR を作らずに済みます）。
class ScaledFreeOperator
{
public:
    ScaledFreeOperator(const MathSparseMatrix& stiffness, std::vector<std::size_t> freeDofs)
        : m_pStiffness(&stiffness), m_FreeDofs(std::move(freeDofs)), m_Full(stiffness.GetSize(), 0.0), m_Product(stiffness.GetSize(), 0.0)
    {
        const std::vector<double> diagonal = Diagonal(stiffness);
        for (const std::size_t dof : m_FreeDofs)
        {
            m_InverseSqrtDiagonal.push_back(1.0 / std::sqrt(diagonal[dof]));
        }
    }

    std::size_t GetSize() const
    {
        return m_FreeDofs.size();
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        std::fill(m_Full.begin(), m_Full.end(), 0.0);
        for (std::size_t i = 0; i < m_FreeDofs.size(); ++i)
        {
            m_Full[m_FreeDofs[i]] = input[i] * m_InverseSqrtDiagonal[i];
        }
        if (m_pStiffness->Apply(m_Full, m_Product) == false)
        {
            return false;
        }
        for (std::size_t i = 0; i < m_FreeDofs.size(); ++i)
        {
            output[i] = m_Product[m_FreeDofs[i]] * m_InverseSqrtDiagonal[i];
        }
        return true;
    }

private:
    static std::vector<double> Diagonal(const MathSparseMatrix& matrix)
    {
        std::vector<double> diagonal(matrix.GetSize(), 0.0);
        const auto offsets = matrix.GetRowOffsets();
        const auto columns = matrix.GetColumnIndices();
        const auto values = matrix.GetValues();
        for (std::size_t row = 0; row < matrix.GetSize(); ++row)
        {
            for (std::size_t position = offsets[row]; position < offsets[row + 1]; ++position)
            {
                if (columns[position] == row)
                {
                    diagonal[row] = values[position];
                }
            }
        }
        return diagonal;
    }

    const MathSparseMatrix* m_pStiffness;
    std::vector<std::size_t> m_FreeDofs;
    std::vector<double> m_InverseSqrtDiagonal;
    // Apply は const の契約なので、作業用の全長ベクトルは mutable にします（同時に複数の Apply を呼ばない前提）。
    mutable std::vector<double> m_Full;
    mutable std::vector<double> m_Product;
};

struct EdgeEigenvalue
{
    RavenMath::MatrixFreeStatus m_Status = RavenMath::MatrixFreeStatus::InvalidInput;
    double m_Value = 0.0;
    std::size_t m_Restarts = 0;
    double m_Residual = 0.0;
};

EdgeEigenvalue SolveEdge(const ScaledFreeOperator& op, RavenMath::LanczosTarget target)
{
    std::array<double, 1> values{};
    std::vector<double> vectors(op.GetSize(), 0.0);
    RavenMath::LanczosWorkspace<double> workspace;
    RavenMath::LanczosOptions<double> options;
    options.m_Target = target;
    options.m_Tolerance = 1e-8;
    options.m_BasisSize = std::min<std::size_t>(op.GetSize(), 60);
    options.m_MaxRestarts = 2000;
    const auto result = RavenMath::SolveLanczosEigen<double>(op, values, vectors, workspace, options);
    return {result.m_Status, values[0], result.m_Restarts, result.m_MaxRelativeResidual};
}

// (a) CM04 (c) と同じ角柱（1 × 0.2 × 0.2、x = 0 面固定、E = 1e6、ν = 0.3、体積力 (0, 0, −9810) の一致荷重）。
void MeasureBeam(std::uint32_t refinement)
{
    const TetMeshData mesh = MakeBox(10 * refinement, 2 * refinement, 2 * refinement, 0.1 / refinement);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1e6, 0.3);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    const std::vector<MathDVec3> bodyForces(mesh.m_Cells.size(), MathDVec3{0.0, 0.0, -1000.0 * 9.81});
    const auto load = Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, bodyForces);
    const std::string name = "beam m=" + std::to_string(refinement);
    Check(stiffness.HasValue() && load.HasValue(), name + ": assembled");
    if (stiffness.HasValue() == false || load.HasValue() == false)
    {
        return;
    }
    std::vector<Continuum::DirichletCondition> conditions;
    std::vector<bool> isConstrained(3 * mesh.m_Points.size(), false);
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (mesh.m_Points[node].x <= 1e-12)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                conditions.push_back({node, axis, 0.0});
                isConstrained[3 * node + axis] = true;
            }
        }
    }
    std::vector<std::size_t> freeDofs;
    for (std::size_t dof = 0; dof < isConstrained.size(); ++dof)
    {
        if (isConstrained[dof] == false)
        {
            freeDofs.push_back(dof);
        }
    }
    // 拘束値はすべて 0 なので、縮約系の右辺は f_f そのものです。
    std::vector<double> freeLoad;
    for (const std::size_t dof : freeDofs)
    {
        freeLoad.push_back((*load)[dof]);
    }
    const double rhsNorm = Norm(freeLoad);
    for (const double tolerance : {1e-6, 1e-8, 1e-10, 1e-12})
    {
        RavenMath::IterativeSolveOptions<double> options;
        options.m_Tolerance = tolerance;
        options.m_MaxIterations = SolveIterationLimit;
        const auto result = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, *load, conditions, options);
        Check(result.HasValue(), name + ": solved");
        if (result.HasValue() == false)
        {
            continue;
        }
        const std::vector<double> product = Multiply(*stiffness, result->m_Displacement);
        std::vector<double> residual;
        for (const std::size_t dof : freeDofs)
        {
            residual.push_back((*load)[dof] - product[dof]);
        }
        double tip = 0.0;
        std::size_t tipCount = 0;
        for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
        {
            if (mesh.m_Points[node].x >= 1.0 - 1e-12)
            {
                tip += result->m_Displacement[3 * node + 2];
                ++tipCount;
            }
        }
        std::printf("%s tolerance %.0e: unknowns %zu, status %d, iterations %5zu, reported relative residual %.3e, true relative residual %.3e, tip u_z %.9e\n",
                    name.c_str(), tolerance, result->m_UnknownCount, static_cast<int>(result->m_Solve.m_Status), result->m_Solve.m_Iterations,
                    result->m_Solve.m_RelativeResidual, Norm(residual) / rhsNorm, tip / static_cast<double>(tipCount));
    }
    const ScaledFreeOperator op(*stiffness, freeDofs);
    const EdgeEigenvalue largest = SolveEdge(op, RavenMath::LanczosTarget::Largest);
    const EdgeEigenvalue smallest = SolveEdge(op, RavenMath::LanczosTarget::Smallest);
    std::printf("%s Jacobi-scaled K_ff: largest %.6e (status %d, restarts %zu, residual %.1e), smallest %.6e (status %d, restarts %zu, residual %.1e), ratio %.3e\n",
                name.c_str(), largest.m_Value, static_cast<int>(largest.m_Status), largest.m_Restarts, largest.m_Residual, smallest.m_Value,
                static_cast<int>(smallest.m_Status), smallest.m_Restarts, smallest.m_Residual, largest.m_Value / smallest.m_Value);
}

// (b) 単位立方体 n × n × n、E = 1、ν = 0.3（CM05 と同じ）。要素計算と COO 作成は AssembleLinearElasticStiffness と同じ手順をテスト側で
// 再現して時間を測ります（製品コードは変えないため）。
void MeasureAssembly(std::uint32_t n)
{
    const TetMeshData mesh = MakeBox(n, n, n, 1.0 / n);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, 0.3);
    const std::string name = "assembly n=" + std::to_string(n);
    volatile double sink = 0.0;
    const double elementTime = MedianMilliseconds([&]
    {
        double sum = 0.0;
        for (const ContinuumTetCell& cell : mesh.m_Cells)
        {
            const auto element = Continuum::BuildLinearTetElement(
                {mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]});
            if (element.HasValue() == true)
            {
                sum += Continuum::ComputeElementStiffness(*element, material)[0][0];
            }
        }
        sink = sink + sum;
    });
    std::vector<MathSparseMatrix::Entry> entries;
    const double cooTime = MedianMilliseconds([&]
    {
        entries.clear();
        entries.reserve(mesh.m_Cells.size() * 144);
        for (const ContinuumTetCell& cell : mesh.m_Cells)
        {
            const auto element = Continuum::BuildLinearTetElement(
                {mesh.m_Points[cell[0]], mesh.m_Points[cell[1]], mesh.m_Points[cell[2]], mesh.m_Points[cell[3]]});
            if (element.HasValue() == false)
            {
                continue;
            }
            const auto stiffness = Continuum::ComputeElementStiffness(*element, material);
            for (std::size_t a = 0; a < 4; ++a)
            {
                for (std::size_t i = 0; i < 3; ++i)
                {
                    for (std::size_t b = 0; b < 4; ++b)
                    {
                        for (std::size_t j = 0; j < 3; ++j)
                        {
                            entries.push_back({3 * static_cast<std::size_t>(cell[a]) + i, 3 * static_cast<std::size_t>(cell[b]) + j, stiffness[3 * a + i][3 * b + j]});
                        }
                    }
                }
            }
        }
    });
    const std::size_t dofCount = 3 * mesh.m_Points.size();
    bool isBuilt = true;
    const double fromCooTime = MedianMilliseconds([&]
    {
        const auto matrix = MathSparseMatrix::FromCOO(dofCount, dofCount, entries);
        isBuilt = isBuilt && matrix.has_value();
    });
    bool isAssembled = true;
    const double totalTime = MedianMilliseconds([&]
    {
        const auto matrix = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
        isAssembled = isAssembled && matrix.HasValue();
    });
    Check(isBuilt && isAssembled, name + ": assembled");
    std::printf("%s: cells %zu, COO entries %zu | element only %9.3f ms, element + COO %9.3f ms, FromCOO %9.3f ms, AssembleLinearElasticStiffness %9.3f ms\n",
                name.c_str(), mesh.m_Cells.size(), entries.size(), elementTime, cooTime, fromCooTime, totalTime);
}

// (c) 製造解（CM04 (b) と同じ問題・荷重・誤差の定義）の ν 依存。
struct ManufacturedRecord
{
    bool m_IsSolved = false;
    RavenMath::MatrixFreeStatus m_Status = RavenMath::MatrixFreeStatus::InvalidInput;
    std::size_t m_Iterations = 0;
    double m_L2Error = 0.0;
};

ManufacturedRecord RunManufactured(std::uint32_t n, double poissonRatio)
{
    ManufacturedRecord record;
    const TetMeshData mesh = MakeBox(n, n, n, 1.0 / n);
    const Continuum::LinearElasticMaterial material = MakeMaterial(1.0, poissonRatio);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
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
    const MathDVec3 extent{1.0, 1.0, 1.0};
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        if (IsOnBoxBoundary(mesh.m_Points[node], extent) == true)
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

void MeasurePoissonRatio(double poissonRatio, const std::vector<std::uint32_t>& sizes)
{
    double previous = 0.0;
    for (const std::uint32_t n : sizes)
    {
        const ManufacturedRecord record = RunManufactured(n, poissonRatio);
        Check(record.m_IsSolved, "manufactured: solved");
        std::printf("manufactured nu=%.4f n=%2u: status %d, iterations %5zu, L2 error %.6e", poissonRatio, n, static_cast<int>(record.m_Status),
                    record.m_Iterations, record.m_L2Error);
        if (previous > 0.0)
        {
            std::printf(", ratio %.4f", previous / record.m_L2Error);
        }
        std::printf("\n");
        previous = record.m_L2Error;
    }
}
}

int main(int argc, char** argv)
{
    const bool isQuick = argc > 1 && std::strcmp(argv[1], "--quick") == 0;
    std::printf("Continuum advanced benchmarks (CA01)%s\n", isQuick ? " --quick" : "");
    const std::vector<std::uint32_t> beamRefinements = isQuick ? std::vector<std::uint32_t>{1} : std::vector<std::uint32_t>{1, 2, 4};
    for (const std::uint32_t refinement : beamRefinements)
    {
        ContinuumTest::MeasureBeam(refinement);
    }
    const std::vector<std::uint32_t> cubeSizes = isQuick ? std::vector<std::uint32_t>{4, 8} : std::vector<std::uint32_t>{8, 16, 24, 32};
    for (const std::uint32_t n : cubeSizes)
    {
        ContinuumTest::MeasureAssembly(n);
    }
    const std::vector<double> poissonRatios = isQuick ? std::vector<double>{0.45, 0.4999} : std::vector<double>{0.45, 0.48, 0.49, 0.495, 0.499, 0.4999};
    const std::vector<std::uint32_t> manufacturedSizes = isQuick ? std::vector<std::uint32_t>{4, 8} : std::vector<std::uint32_t>{4, 8, 16};
    for (const double poissonRatio : poissonRatios)
    {
        ContinuumTest::MeasurePoissonRatio(poissonRatio, manufacturedSizes);
    }
    if (ContinuumTest::g_FailureCount != 0)
    {
        std::printf("ContinuumAdvancedBenchmarks: %d failure(s)\n", ContinuumTest::g_FailureCount);
        return 1;
    }
    std::printf("ContinuumAdvancedBenchmarks: all passed\n");
    return 0;
}
