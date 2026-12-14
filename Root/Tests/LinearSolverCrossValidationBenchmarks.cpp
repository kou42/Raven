#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Physics/Numerical/Linear/LinearSolver.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <concepts>
#include <cstdio>
#include <span>
#include <string_view>
#include <vector>

namespace
{
namespace math = Raven::math;
namespace physics = Raven::ph::numerical;
using Clock = std::chrono::steady_clock;

constexpr double Tolerance = 1e-8;
constexpr std::size_t IterationLimit = 128;
constexpr std::size_t SampleCount = 11;
constexpr std::size_t MaxUnknowns = 32768;
constexpr auto TimeBudget = std::chrono::seconds(120);
// RHS・解・検証用配列、両 Physics workspace、Math の一時配列を含む保守的な要素数上限です。
constexpr std::size_t FullVectorBudget = 24;
constexpr std::size_t PayloadBudgetBytes = 32 * 1024 * 1024;
static_assert(MaxUnknowns * FullVectorBudget * sizeof(double) <= PayloadBudgetBytes);

enum class Solver { MathCG, PhysicsCG, MathPCG, PhysicsPCG };

constexpr std::array SolverNames{"Math CG", "Physics CG", "Math PCG", "Physics PCG"};

struct Stencil
{
    std::size_t m_Size;
    // 0 は1次元。格子では幅が変わる境界をまたいで隣接させません。
    std::size_t m_Width;

    std::size_t GetSize() const { return m_Size; }
    bool IsSymmetricPositiveDefinite() const { return true; }

    double DiagonalAt(std::size_t row) const
    {
        // 同次 Dirichlet の離散 Laplacian に正の交互シフトを加えます。
        return (m_Width == 0 ? 2.0 : 4.0) + (row % 2 == 0 ? 1.0 : 2.0);
    }

    bool GetDiagonal(std::span<double> output) const
    {
        for (std::size_t i = 0; i < m_Size; ++i)
        {
            output[i] = DiagonalAt(i);
        }
        return true;
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        for (std::size_t i = 0; i < m_Size; ++i)
        {
            double value = DiagonalAt(i) * input[i];
            const std::size_t x = m_Width == 0 ? i : i % m_Width;
            const std::size_t width = m_Width == 0 ? m_Size : m_Width;
            if (x > 0)
            {
                value -= input[i - 1];
            }
            if (x + 1 < width)
            {
                value -= input[i + 1];
            }
            if (m_Width != 0 && i >= m_Width)
            {
                value -= input[i - m_Width];
            }
            if (m_Width != 0 && i + m_Width < m_Size)
            {
                value -= input[i + m_Width];
            }
            output[i] = value;
        }
        return true;
    }
};

struct CallCounts
{
    std::size_t m_Apply = 0;
    std::size_t m_FailedApply = 0;
    std::size_t m_Diagonal = 0;
    std::size_t m_Preconditioner = 0;
};

struct CountingOperator
{
    // すべての計数を1求解に閉じ、時刻計測ではこのラッパー自体を使いません。
    const Stencil& m_Stencil;
    CallCounts& m_Counts;
    std::size_t m_FailApplyAt = 0;

    std::size_t GetSize() const { return m_Stencil.GetSize(); }
    bool IsSymmetricPositiveDefinite() const { return m_Stencil.IsSymmetricPositiveDefinite(); }

    bool GetDiagonal(std::span<double> output) const
    {
        ++m_Counts.m_Diagonal;
        return m_Stencil.GetDiagonal(output);
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        ++m_Counts.m_Apply;
        if (m_Counts.m_Apply == m_FailApplyAt || m_Stencil.Apply(input, output) == false)
        {
            ++m_Counts.m_FailedApply;
            return false;
        }
        return true;
    }
};

struct SolveOutcome
{
    bool m_IsConverged;
    std::size_t m_Iterations;
};

struct Trial
{
    SolveOutcome m_Outcome{};
    CallCounts m_Counts{};
    double m_RelativeResidual{};
    double m_Milliseconds{};
};

template<typename TOperator>
SolveOutcome Solve(Solver solver, const TOperator& op, std::span<const double> rhs, std::span<double> solution,
    physics::LinearWorkspace& workspace, CallCounts& counts)
{
    constexpr math::IterativeSolveOptions<double> mathOptions{Tolerance, IterationLimit};
    constexpr physics::LinearSolveOptions physicsOptions{IterationLimit, Tolerance, 0.0};
    if (solver == Solver::MathCG)
    {
        const auto result = math::SolveMatrixFreeCG<double>(op, rhs, solution, mathOptions);
        return {result.m_Status == math::MatrixFreeStatus::Converged, result.m_Iterations};
    }
    if (solver == Solver::MathPCG)
    {
        std::vector<double> diagonal(op.GetSize());
        if (op.GetDiagonal(diagonal) == false)
        {
            return {};
        }
        const auto jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
        if (jacobi.has_value() == false)
        {
            return {};
        }
        const auto preconditioner = [&](std::span<const double> input, std::span<double> output)
        {
            if constexpr (std::same_as<TOperator, CountingOperator>)
            {
                ++counts.m_Preconditioner;
            }
            return (*jacobi)(input, output);
        };
        const auto result = math::SolveMatrixFreePCG<double>(op, rhs, solution, preconditioner, mathOptions);
        return {result.m_Status == math::MatrixFreeStatus::Converged, result.m_Iterations};
    }
    using Method = physics::LinearMethod;
    const auto result = solver == Solver::PhysicsCG ?
        physics::SolveStatic<Method::ConjugateGradient>(op, rhs, solution, physicsOptions, workspace) :
        physics::SolveStatic<Method::JacobiPreconditionedCG>(op, rhs, solution, physicsOptions, workspace);
    return {result.m_Status == physics::LinearStatus::Converged, result.m_Iterations};
}

double RelativeResidual(const Stencil& stencil, std::span<const double> rhs, std::span<const double> solution,
    std::span<double> applied)
{
    // 解法が返す残差には依存せず、計数対象外の Apply で公開解の真残差を計算します。
    stencil.Apply(solution, applied);
    double rhsNorm = 0.0;
    double residual = 0.0;
    for (std::size_t i = 0; i < rhs.size(); ++i)
    {
        rhsNorm = std::hypot(rhsNorm, rhs[i]);
        residual = std::hypot(residual, rhs[i] - applied[i]);
    }
    return residual / rhsNorm;
}

Trial RunTrial(Solver solver, const Stencil& stencil, std::span<const double> rhs, std::span<double> solution,
    std::span<double> applied, physics::LinearWorkspace& workspace, bool shouldCount)
{
    std::ranges::fill(solution, 0.0);
    Trial trial;
    if (shouldCount)
    {
        const CountingOperator op{stencil, trial.m_Counts};
        trial.m_Outcome = Solve(solver, op, rhs, solution, workspace, trial.m_Counts);
    }
    else
    {
        const auto start = Clock::now();
        trial.m_Outcome = Solve(solver, stencil, rhs, solution, workspace, trial.m_Counts);
        trial.m_Milliseconds = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }
    trial.m_RelativeResidual = RelativeResidual(stencil, rhs, solution, applied);
    return trial;
}

bool IsValidTrial(const Trial& trial)
{
    return trial.m_Outcome.m_IsConverged && trial.m_Outcome.m_Iterations > 0 &&
        std::isfinite(trial.m_RelativeResidual) && trial.m_RelativeResidual <= 1.01 * Tolerance;
}

bool CheckCounts()
{
    const Stencil stencil{1, 0};
    constexpr std::array rhs{3.0};
    for (std::size_t index = 0; index < SolverNames.size(); ++index)
    {
        const Solver solver = static_cast<Solver>(index);
        const bool hasJacobi = solver == Solver::MathPCG || solver == Solver::PhysicsPCG;
        std::array<double, 1> solution{};
        std::array<double, 1> applied{};
        physics::LinearWorkspace workspace;
        const Trial trial = RunTrial(solver, stencil, rhs, solution, applied, workspace, true);
        if (IsValidTrial(trial) == false || trial.m_Outcome.m_Iterations != 1 || trial.m_Counts.m_Apply != 3 ||
            trial.m_Counts.m_FailedApply != 0 || trial.m_Counts.m_Diagonal != static_cast<std::size_t>(hasJacobi) ||
            trial.m_Counts.m_Preconditioner != static_cast<std::size_t>(solver == Solver::MathPCG))
        {
            std::fprintf(stderr, "CSV03 unexpected scalar counts: %s\n", SolverNames[index]);
            return false;
        }

        CallCounts failedCounts;
        const CountingOperator op{stencil, failedCounts, 2};
        solution.fill(0.0);
        const auto failed = Solve(solver, op, rhs, solution, workspace, failedCounts);
        if (failed.m_IsConverged || failed.m_Iterations != 0 || solution[0] != 0.0 || failedCounts.m_Apply != 2 ||
            failedCounts.m_FailedApply != 1 ||
            failedCounts.m_Diagonal != static_cast<std::size_t>(hasJacobi) ||
            failedCounts.m_Preconditioner != static_cast<std::size_t>(solver == Solver::MathPCG))
        {
            std::fprintf(stderr, "CSV03 unexpected failure counts: %s\n", SolverNames[index]);
            return false;
        }
    }
    std::puts("CSV03 counting checks passed (4 solver paths, success and failed direction).");
    return true;
}

bool Benchmark(const Stencil& stencil, Clock::time_point deadline)
{
    const std::size_t size = stencil.GetSize();
    if (size > MaxUnknowns || (stencil.m_Width != 0 && size % stencil.m_Width != 0))
    {
        return false;
    }
    std::vector<double> rhs(size);
    std::vector<double> solution(size);
    std::vector<double> applied(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        const double magnitude = static_cast<double>(i % 7 + 1);
        solution[i] = i % 2 == 0 ? magnitude : -magnitude;
    }
    stencil.Apply(solution, rhs);

    std::array<physics::LinearWorkspace, SolverNames.size()> workspaces;
    std::array<Trial, SolverNames.size()> counted;
    std::array<std::array<double, SampleCount>, SolverNames.size()> timings{};
    for (std::size_t index = 0; index < SolverNames.size(); ++index)
    {
        const Solver solver = static_cast<Solver>(index);
        counted[index] = RunTrial(solver, stencil, rhs, solution, applied, workspaces[index], true);
        const Trial warmup = RunTrial(solver, stencil, rhs, solution, applied, workspaces[index], false);
        if (IsValidTrial(counted[index]) == false || IsValidTrial(warmup) == false ||
            counted[index].m_Counts.m_FailedApply != 0 ||
            counted[index].m_Outcome.m_Iterations != warmup.m_Outcome.m_Iterations || Clock::now() > deadline)
        {
            std::fprintf(stderr, "CSV03 invalid warmup or time budget: %zu, %s\n", size, SolverNames[index]);
            return false;
        }
    }

    // 歩進で最初に測る解法を入れ替え、固定の実行順による偏りを抑えます。
    for (std::size_t sample = 0; sample < SampleCount; ++sample)
    {
        for (std::size_t slot = 0; slot < SolverNames.size(); ++slot)
        {
            const std::size_t index = (sample + slot) % SolverNames.size();
            const Solver solver = static_cast<Solver>(index);
            const Trial trial = RunTrial(solver, stencil, rhs, solution, applied, workspaces[index], false);
            if (IsValidTrial(trial) == false ||
                trial.m_Outcome.m_Iterations != counted[index].m_Outcome.m_Iterations || Clock::now() > deadline)
            {
                std::fprintf(stderr, "CSV03 invalid sample or time budget: %zu, %s\n", size, SolverNames[index]);
                return false;
            }
            timings[index][sample] = trial.m_Milliseconds;
        }
    }

    for (std::size_t index = 0; index < SolverNames.size(); ++index)
    {
        const Solver solver = static_cast<Solver>(index);
        const Trial& trial = counted[index];
        const auto iterations = trial.m_Outcome.m_Iterations;
        const auto& counts = trial.m_Counts;
        const bool isPhysics = solver == Solver::PhysicsCG || solver == Solver::PhysicsPCG;
        const std::size_t expectedDiagonal = solver == Solver::MathPCG || solver == Solver::PhysicsPCG ? 1 : 0;
        // 正常な solve では探索方向が完成反復ごとに1回。残りは初回と真残差計測です。
        if (counts.m_Apply <= iterations + 1 || (isPhysics && counts.m_Apply != 1 + 2 * iterations) ||
            counts.m_Diagonal != expectedDiagonal ||
            counts.m_Preconditioner != (solver == Solver::MathPCG ? iterations : 0))
        {
            std::fprintf(stderr, "CSV03 inconsistent counts: %zu, %s\n", size, SolverNames[index]);
            return false;
        }
        const std::size_t rechecks = counts.m_Apply - 1 - iterations;
        auto& samples = timings[index];
        std::ranges::sort(samples);
        // Physics の内部 Jacobi は公開 API から計装できないため、成功反復数から導出した値を印字します。
        std::printf("%s | %zu | %zu | %s | %zu | %zu | %zu | %.3f | %zu | %zu | %zu%s | %.6e | %.5f | %.5f | %.5f\n",
            stencil.m_Width == 0 ? "tri" : "grid", size, stencil.m_Width, SolverNames[index], iterations,
            counts.m_Apply, counts.m_FailedApply, static_cast<double>(counts.m_Apply) / static_cast<double>(iterations),
            rechecks, counts.m_Diagonal, solver == Solver::PhysicsPCG ? iterations : counts.m_Preconditioner,
            solver == Solver::PhysicsPCG ? "*" : "", trial.m_RelativeResidual, samples[SampleCount / 2],
            samples.front(), samples.back());
    }
    return true;
}
} // namespace

int main(int argc, char** ppArgv)
{
    const bool shouldCheckOnly = argc == 2 && std::string_view(ppArgv[1]) == "--check-counts";
    if (argc > 1 && shouldCheckOnly == false)
    {
        std::fputs("Usage: LinearSolverCrossValidationBenchmarks [--check-counts]\n", stderr);
        return 1;
    }
    if (CheckCounts() == false)
    {
        return 1;
    }
    if (shouldCheckOnly)
    {
        return 0;
    }
    const auto deadline = Clock::now() + TimeBudget;
    constexpr std::array<std::size_t, 4> sizes{64, 512, 4096, MaxUnknowns};
    constexpr std::array<std::size_t, 4> widths{8, 16, 64, 128};
    std::puts("family | n | width | solver | iterations | Apply | failed | Apply/iter | rechecks | diagonal | PC | relative L2 | median ms | min ms | max ms");
    for (std::size_t index = 0; index < sizes.size(); ++index)
    {
        if (Benchmark({sizes[index], 0}, deadline) == false ||
            Benchmark({sizes[index], widths[index]}, deadline) == false)
        {
            return 1;
        }
    }
    return 0;
}
