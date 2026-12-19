// Computational Science ロードマップ Phase 5（Continuum）CM05 の計測です（Raven_Continuum_CM00_Baseline.md §9、§11 CM05）。
// 全体剛性の組立、体積力の一致荷重、Dirichlet 消去と Jacobi PCG による静的求解の時間、PCG の反復数、CSR の保持容量を記録します。
// 問題: (1) 単位立方体 n × n × n（全境界固定、一様体積力）、(2) 角柱 1 × 0.2 × 0.2（x = 0 面固定、自重相当の体積力。CM04 (c) と同じ寸法・材料）。
// 時間は 5 回の中央値（参考値）。--quick は Debug 用に小さい寸法だけを測ります。結果の妥当性（組立・求解が値を返すこと、立方体の
// PCG が収束すること）は Check で判定します。角柱の PCG の状態は記録のみです（CM04 Record §12 で細かい格子が反復上限に達した）。
#include "ContinuumTestSupport.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace ContinuumTest
{
constexpr int RepeatCount = 5;
// PCG の許容値と上限は CM03・CM04 のテストと同じ値です。
constexpr double SolveTolerance = 1e-12;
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

struct Problem
{
    std::string m_Name;
    TetMeshData m_Mesh;
    Raven::math::DVec3 m_BodyForce;
    double m_YoungsModulus = 1.0;
    std::vector<Continuum::DirichletCondition> m_Conditions;
    bool m_ShouldConverge = true;
};

Problem MakeCube(std::uint32_t n)
{
    Problem problem;
    problem.m_Name = "cube n=" + std::to_string(n);
    problem.m_Mesh = MakeBox(n, n, n, 1.0 / n);
    problem.m_BodyForce = {1.0, -2.0, 3.0};
    const MathDVec3 extent{1.0, 1.0, 1.0};
    for (std::uint32_t node = 0; node < problem.m_Mesh.m_Points.size(); ++node)
    {
        if (IsOnBoxBoundary(problem.m_Mesh.m_Points[node], extent) == true)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                problem.m_Conditions.push_back({node, axis, 0.0});
            }
        }
    }
    return problem;
}

// 体積力 ρg = 1000 × 9.81 の一致荷重 V b / 4 は、BuildVolumeRestData の節点質量 ρV / 4 × g と同じ荷重になります（CM04 (c) と同じ問題）。
Problem MakeBeam(std::uint32_t refinement)
{
    Problem problem;
    problem.m_Name = "beam " + std::to_string(10 * refinement) + "x" + std::to_string(2 * refinement) + "x" + std::to_string(2 * refinement);
    problem.m_Mesh = MakeBox(10 * refinement, 2 * refinement, 2 * refinement, 0.1 / refinement);
    problem.m_BodyForce = {0.0, 0.0, -1000.0 * 9.81};
    problem.m_YoungsModulus = 1e6;
    problem.m_ShouldConverge = false;
    for (std::uint32_t node = 0; node < problem.m_Mesh.m_Points.size(); ++node)
    {
        if (problem.m_Mesh.m_Points[node].x <= 1e-12)
        {
            for (std::uint32_t axis = 0; axis < 3; ++axis)
            {
                problem.m_Conditions.push_back({node, axis, 0.0});
            }
        }
    }
    return problem;
}

void Measure(const Problem& problem)
{
    const TetMeshData& mesh = problem.m_Mesh;
    const Continuum::LinearElasticMaterial material = MakeMaterial(problem.m_YoungsModulus, 0.3);
    std::optional<MathSparseMatrix> stiffness;
    const double assemblyTime = MedianMilliseconds([&]
    {
        auto built = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
        if (built.HasValue() == true)
        {
            stiffness.emplace(std::move(*built));
        }
    });
    const std::vector<MathDVec3> bodyForces(mesh.m_Cells.size(), problem.m_BodyForce);
    std::optional<std::vector<double>> load;
    const double loadTime = MedianMilliseconds([&]
    {
        auto built = Continuum::AssembleBodyForceLoad(mesh.m_Points, mesh.m_Cells, bodyForces);
        if (built.HasValue() == true)
        {
            load.emplace(std::move(*built));
        }
    });
    Check(stiffness.has_value() && load.has_value(), problem.m_Name + ": assembled");
    if (stiffness.has_value() == false || load.has_value() == false)
    {
        return;
    }
    Raven::math::IterativeSolveOptions<double> options;
    options.m_Tolerance = SolveTolerance;
    options.m_MaxIterations = SolveIterationLimit;
    std::optional<Continuum::LinearElasticStaticResult> result;
    const double solveTime = MedianMilliseconds([&]
    {
        auto solved = Continuum::SolveLinearElasticStatic(*stiffness, mesh.m_Cells, *load, problem.m_Conditions, options);
        if (solved.HasValue() == true)
        {
            result.emplace(std::move(*solved));
        }
    });
    Check(result.has_value(), problem.m_Name + ": solved");
    if (result.has_value() == false)
    {
        return;
    }
    if (problem.m_ShouldConverge == true)
    {
        Check(result->m_Solve.m_Status == Raven::math::MatrixFreeStatus::Converged, problem.m_Name + ": PCG converged");
    }
    std::printf("%-16s cells %7zu dofs %7zu unknowns %7zu nnz %9zu storage %10zu B | assemble %9.3f ms load %8.3f ms solve %10.3f ms | "
                "status %d iterations %5zu relative residual %.3e\n",
                problem.m_Name.c_str(), mesh.m_Cells.size(), stiffness->GetSize(), result->m_UnknownCount, stiffness->GetValues().size(),
                stiffness->GetStorageBytes(), assemblyTime, loadTime, solveTime, static_cast<int>(result->m_Solve.m_Status),
                result->m_Solve.m_Iterations, result->m_Solve.m_RelativeResidual);
}
}

int main(int argc, char** argv)
{
    const bool isQuick = argc > 1 && std::strcmp(argv[1], "--quick") == 0;
    const std::vector<std::uint32_t> cubeSizes = isQuick ? std::vector<std::uint32_t>{4, 8} : std::vector<std::uint32_t>{8, 16, 24, 32};
    const std::vector<std::uint32_t> beamRefinements = isQuick ? std::vector<std::uint32_t>{1} : std::vector<std::uint32_t>{1, 2, 4};
    std::printf("Continuum benchmarks (median of %d runs, PCG tolerance %.0e, iteration limit %zu)%s\n", ContinuumTest::RepeatCount,
                ContinuumTest::SolveTolerance, ContinuumTest::SolveIterationLimit, isQuick ? " --quick" : "");
    for (const std::uint32_t n : cubeSizes)
    {
        ContinuumTest::Measure(ContinuumTest::MakeCube(n));
    }
    for (const std::uint32_t refinement : beamRefinements)
    {
        ContinuumTest::Measure(ContinuumTest::MakeBeam(refinement));
    }
    if (ContinuumTest::g_FailureCount != 0)
    {
        std::printf("ContinuumBenchmarks: %d failure(s)\n", ContinuumTest::g_FailureCount);
        return 1;
    }
    std::printf("ContinuumBenchmarks: all passed\n");
    return 0;
}
