// Physics Subsystem Integration PSI10B: Math と Physics の線形解法を、同じ問題・同じ停止条件・同じ独立残差で比べます（N11〜N14）。
// 判定するのは、独立残差、解の差、失敗の返し方です。時間・割当・記憶量は記録だけで、合否には使いません。
// 結果は成功と失敗のすべてを出力します。採否は docs/Physics/Architecture/PhysicsSubsystemIntegrationSolverComparison.md にあります。
#include "Raven/Math/Numerical/LinearAlgebra/BiCGStabSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/GmresSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/IncompleteFactorization.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include "Raven/Physics/Continuum/ContinuumConservation.h"
#include "Raven/Physics/Continuum/LinearElasticMatrixFree.h"
#include "Raven/Physics/Numerical/Linear/GeometricMultigrid.h"
#include "Raven/Physics/Numerical/Linear/PoissonOperator.h"
#include "Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.h"

#include "ContinuumTestSupport.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace
{
struct AllocationCount
{
    std::size_t m_Count = 0;
    std::size_t m_Bytes = 0;
};

AllocationCount g_Allocations;

void* AllocateCounted(std::size_t size)
{
    ++g_Allocations.m_Count;
    g_Allocations.m_Bytes += size;
    void* pMemory = std::malloc(std::max(size, std::size_t{1}));
    if (pMemory == nullptr)
    {
        throw std::bad_alloc{};
    }
    return pMemory;
}
}

// このテストの実行ファイルだけで、通常アラインメントの new / delete を置き換えて割当を数えます。求解は 1 スレッドで行います。
void* operator new(std::size_t size)
{
    return AllocateCounted(size);
}

void* operator new[](std::size_t size)
{
    return AllocateCounted(size);
}

// 標準ライブラリの整列が使う例外なしの new も、同じ delete で解放できるように置き換えます。
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    try
    {
        return AllocateCounted(size);
    }
    catch (const std::bad_alloc&)
    {
        return nullptr;
    }
}

void* operator new[](std::size_t size, const std::nothrow_t& tag) noexcept
{
    return operator new(size, tag);
}

void operator delete(void* pMemory) noexcept
{
    std::free(pMemory);
}

void operator delete[](void* pMemory) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}

void operator delete[](void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}

namespace
{
namespace Continuum = Raven::ph::continuum;
namespace Math = Raven::math;
namespace Numerical = Raven::ph::numerical;
using Clock = std::chrono::steady_clock;
using ContinuumTest::Check;
using SparseMatrix = Math::SparseMatrix<double>;
using Vector = std::vector<double>;

constexpr double SolverTolerance = 1e-10;
constexpr double ResidualTolerance = 1e-9;
constexpr double SolutionTolerance = 1e-7;
constexpr double ActionTolerance = 1e-12;
constexpr std::size_t MaxIterations = 1000;
constexpr std::size_t Restart = 30;
constexpr int TimingSamples = 5;

// 両方の解法の状態を同じ表に載せるための分類です。
enum class Outcome
{
    Converged,
    IterationLimit,
    InvalidInput,
    RequiresPositiveDefinite,
    Breakdown,
    OperatorFailure,
    PreconditionerFailure
};

const char* GetName(Outcome outcome)
{
    switch (outcome)
    {
    case Outcome::Converged:
        return "Converged";
    case Outcome::IterationLimit:
        return "IterationLimit";
    case Outcome::InvalidInput:
        return "InvalidInput";
    case Outcome::RequiresPositiveDefinite:
        return "RequiresPositiveDefinite";
    case Outcome::Breakdown:
        return "Breakdown";
    case Outcome::OperatorFailure:
        return "OperatorFailure";
    case Outcome::PreconditionerFailure:
        return "PreconditionerFailure";
    }
    return "Unknown";
}

struct SolveReport
{
    Outcome m_Outcome = Outcome::InvalidInput;
    std::size_t m_Iterations = 0;
};

SolveReport ToReport(const Math::MatrixFreeResult<double>& result)
{
    Outcome outcome = Outcome::InvalidInput;
    switch (result.m_Status)
    {
    case Math::MatrixFreeStatus::Converged:
        outcome = Outcome::Converged;
        break;
    case Math::MatrixFreeStatus::IterationLimit:
        outcome = Outcome::IterationLimit;
        break;
    case Math::MatrixFreeStatus::InvalidInput:
        outcome = Outcome::InvalidInput;
        break;
    case Math::MatrixFreeStatus::OperatorFailure:
        outcome = Outcome::OperatorFailure;
        break;
    case Math::MatrixFreeStatus::PreconditionerFailure:
        outcome = Outcome::PreconditionerFailure;
        break;
    case Math::MatrixFreeStatus::Breakdown:
        outcome = Outcome::Breakdown;
        break;
    }
    return {outcome, result.m_Iterations};
}

SolveReport ToReport(const Numerical::LinearSolveResult& result)
{
    Outcome outcome = Outcome::InvalidInput;
    switch (result.m_Status)
    {
    case Numerical::LinearStatus::Converged:
        outcome = Outcome::Converged;
        break;
    case Numerical::LinearStatus::IterationLimit:
        outcome = Outcome::IterationLimit;
        break;
    case Numerical::LinearStatus::InvalidInput:
        outcome = Outcome::InvalidInput;
        break;
    case Numerical::LinearStatus::RequiresPositiveDefinite:
        outcome = Outcome::RequiresPositiveDefinite;
        break;
    case Numerical::LinearStatus::Breakdown:
        outcome = Outcome::Breakdown;
        break;
    }
    return {outcome, result.m_Iterations};
}

// Math と Physics の両方の演算子の条件を満たし、Apply の回数を数えます。
template<typename TOperator>
class CountingOperator
{
public:
    CountingOperator(const TOperator& op, bool isPositiveDefinite)
        : m_Operator(op)
        , m_IsPositiveDefinite(isPositiveDefinite)
    {
    }

    std::size_t GetSize() const
    {
        return m_Operator.GetSize();
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        ++m_Applies;
        return m_Operator.Apply(input, output);
    }

    bool GetDiagonal(std::span<double> output) const
    {
        return m_Operator.GetDiagonal(output);
    }

    bool IsSymmetricPositiveDefinite() const
    {
        return m_IsPositiveDefinite;
    }

    std::size_t GetApplies() const
    {
        return m_Applies;
    }

    void ResetApplies() const
    {
        m_Applies = 0;
    }

private:
    const TOperator& m_Operator;
    bool m_IsPositiveDefinite;
    mutable std::size_t m_Applies = 0;
};

struct SolverOptions
{
    double m_Tolerance = SolverTolerance;
    std::size_t m_MaxIterations = MaxIterations;
};

// 1 つの解法です。m_Setup は前処理などの準備、m_Solve は求解です。作業領域は同じオブジェクトが保持し、2 回目以降に再利用します。
struct SolverCase
{
    std::string m_Name;
    std::function<bool()> m_Setup;
    std::function<SolveReport(std::span<const double>, std::span<double>, const SolverOptions&)> m_Solve;
    // 解法が渡した演算子を使わず、自分で持つ格子の計算を使う場合は false です。Apply の回数は未計測として出力します。
    bool m_UsesOperator = true;
};

bool SetUpNothing()
{
    return true;
}

template<typename TOperator>
bool SetUpJacobi(const TOperator& op, std::optional<Math::MatrixFreeJacobi<double>>& jacobi)
{
    Vector diagonal(op.GetSize());
    if (op.GetDiagonal(diagonal) == false)
    {
        return false;
    }
    jacobi = Math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    return jacobi.has_value();
}

template<typename TOperator>
void AddMathCG(std::vector<SolverCase>& cases, const CountingOperator<TOperator>& op)
{
    cases.push_back({"Math CG", SetUpNothing,
                     [&op](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     {
                         return ToReport(Math::SolveMatrixFreeCG<double>(op, rhs, solution, {options.m_Tolerance, options.m_MaxIterations}));
                     }});
    auto pJacobi = std::make_shared<std::optional<Math::MatrixFreeJacobi<double>>>();
    cases.push_back({"Math PCG Jacobi", [&op, pJacobi]() { return SetUpJacobi(op, *pJacobi); },
                     [&op, pJacobi](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     {
                         return ToReport(Math::SolveMatrixFreePCG<double>(op, rhs, solution, **pJacobi,
                                                                         {options.m_Tolerance, options.m_MaxIterations}));
                     }});
}

template<Numerical::LinearMethod Method, typename TOperator>
void AddPhysics(std::vector<SolverCase>& cases, const std::string& name, const CountingOperator<TOperator>& op)
{
    auto pWorkspace = std::make_shared<Numerical::LinearWorkspace>();
    cases.push_back({name, SetUpNothing,
                     [&op, pWorkspace](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     {
                         return ToReport(Numerical::SolveStatic<Method>(op, rhs, solution, {options.m_MaxIterations, options.m_Tolerance, 0.0},
                                                                       *pWorkspace));
                     }});
}

template<typename TOperator>
void AddPhysicsCG(std::vector<SolverCase>& cases, const CountingOperator<TOperator>& op)
{
    AddPhysics<Numerical::LinearMethod::ConjugateGradient>(cases, "Physics CG", op);
    AddPhysics<Numerical::LinearMethod::JacobiPreconditionedCG>(cases, "Physics PCG Jacobi", op);
}

template<typename TOperator>
void AddNonsymmetric(std::vector<SolverCase>& cases, const CountingOperator<TOperator>& op)
{
    auto pGmres = std::make_shared<Math::GmresWorkspace<double>>();
    cases.push_back({"Math GMRES(30)", SetUpNothing,
                     [&op, pGmres](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     {
                         return ToReport(Math::SolveMatrixFreeGMRES<double>(op, rhs, solution, *pGmres,
                                                                           {{options.m_Tolerance, options.m_MaxIterations}, Restart}));
                     }});
    auto pStabilized = std::make_shared<Math::BiCGStabWorkspace<double>>();
    cases.push_back({"Math BiCGSTAB", SetUpNothing,
                     [&op, pStabilized](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     {
                         return ToReport(Math::SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, *pStabilized,
                                                                              {options.m_Tolerance, options.m_MaxIterations}));
                     }});
}

template<typename TOperator>
void AddNonsymmetricJacobi(std::vector<SolverCase>& cases, const CountingOperator<TOperator>& op)
{
    auto pJacobi = std::make_shared<std::optional<Math::MatrixFreeJacobi<double>>>();
    auto pGmres = std::make_shared<Math::GmresWorkspace<double>>();
    cases.push_back({"Math GMRES(30) Jacobi", [&op, pJacobi]() { return SetUpJacobi(op, *pJacobi); },
                     [&op, pJacobi, pGmres](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     {
                         return ToReport(Math::SolveMatrixFreePreconditionedGMRES<double>(
                             op, rhs, solution, **pJacobi, *pGmres, {{options.m_Tolerance, options.m_MaxIterations}, Restart}));
                     }});
    auto pStabilizedJacobi = std::make_shared<std::optional<Math::MatrixFreeJacobi<double>>>();
    auto pStabilized = std::make_shared<Math::BiCGStabWorkspace<double>>();
    cases.push_back({"Math BiCGSTAB Jacobi", [&op, pStabilizedJacobi]() { return SetUpJacobi(op, *pStabilizedJacobi); },
                     [&op, pStabilizedJacobi, pStabilized](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     {
                         return ToReport(Math::SolveMatrixFreePreconditionedBiCGSTAB<double>(
                             op, rhs, solution, **pStabilizedJacobi, *pStabilized, {options.m_Tolerance, options.m_MaxIterations}));
                     }});
}

double Norm(std::span<const double> values)
{
    double scale = 0.0;
    for (const double value : values)
    {
        scale = std::max(scale, std::abs(value));
    }
    if (scale == 0.0 || std::isfinite(scale) == false)
    {
        return scale;
    }
    double sum = 0.0;
    for (const double value : values)
    {
        sum += (value / scale) * (value / scale);
    }
    return scale * std::sqrt(sum);
}

double RelativeDifference(std::span<const double> left, std::span<const double> right)
{
    Vector difference(left.size());
    for (std::size_t index = 0; index < left.size(); ++index)
    {
        difference[index] = left[index] - right[index];
    }
    return Norm(difference) / Norm(right);
}

// 求解に渡す演算子とは別に作った A x です。
using IndependentAction = std::function<Vector(std::span<const double>)>;

struct Problem
{
    std::string m_Name;
    Vector m_Rhs;
    IndependentAction m_Action;
};

double ComputeIndependentResidual(const Problem& problem, std::span<const double> solution)
{
    return RelativeDifference(problem.m_Action(solution), problem.m_Rhs);
}

struct Record
{
    std::string m_Problem;
    std::string m_Solver;
    SolveReport m_Report;
    std::size_t m_Applies = 0;
    double m_SetupMilliseconds = 0.0;
    double m_SolveMilliseconds = 0.0;
    AllocationCount m_SetupAllocations;
    AllocationCount m_FirstAllocations;
    AllocationCount m_ReuseAllocations;
    double m_IndependentResidual = 0.0;
    Vector m_Solution;
};

// 記録する予定の件数と、実際に出力した件数です（N14）。
std::size_t g_PlannedRecords = 0;
std::vector<Record> g_Records;

template<typename TAction>
double MeasureMilliseconds(const TAction& action)
{
    const auto start = Clock::now();
    action();
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

template<typename TAction>
AllocationCount CountAllocations(const TAction& action)
{
    const AllocationCount before = g_Allocations;
    action();
    return {g_Allocations.m_Count - before.m_Count, g_Allocations.m_Bytes - before.m_Bytes};
}

template<typename TOperator>
std::vector<Record> Compare(const Problem& problem, const CountingOperator<TOperator>& op, const std::vector<SolverCase>& cases)
{
    g_PlannedRecords += cases.size();
    std::vector<Record> records;
    for (const SolverCase& solver : cases)
    {
        Record record;
        record.m_Problem = problem.m_Name;
        record.m_Solver = solver.m_Name;
        bool isReady = false;
        record.m_SetupAllocations =
            CountAllocations([&]() { record.m_SetupMilliseconds = MeasureMilliseconds([&]() { isReady = solver.m_Setup(); }); });
        record.m_Solution.assign(problem.m_Rhs.size(), 0.0);
        if (isReady == false)
        {
            record.m_Report = {Outcome::PreconditionerFailure, 0};
        }
        else
        {
            op.ResetApplies();
            record.m_FirstAllocations =
                CountAllocations([&]() { record.m_Report = solver.m_Solve(problem.m_Rhs, record.m_Solution, SolverOptions{}); });
            record.m_Applies = op.GetApplies();
            // 作業領域を再利用した求解の割当と時間です。初期値は毎回 0 に戻します。
            std::array<double, TimingSamples> samples{};
            Vector repeated(problem.m_Rhs.size());
            for (double& sample : samples)
            {
                std::fill(repeated.begin(), repeated.end(), 0.0);
                record.m_ReuseAllocations = CountAllocations(
                    [&]() { sample = MeasureMilliseconds([&]() { solver.m_Solve(problem.m_Rhs, repeated, SolverOptions{}); }); });
            }
            std::sort(samples.begin(), samples.end());
            record.m_SolveMilliseconds = samples[TimingSamples / 2];
            Check(repeated == record.m_Solution, "N11 reused workspace gives the same result: " + problem.m_Name + " / " + solver.m_Name);
        }
        record.m_IndependentResidual = ComputeIndependentResidual(problem, record.m_Solution);
        const std::string applies = solver.m_UsesOperator ? std::to_string(record.m_Applies) : "n/a";
        std::printf("%-23s | %-24s | %-24s | it %5zu | A %5s | setup %8.4f ms %3zu/%8zu B | solve %9.4f ms | first %3zu/%8zu B | reuse %3zu/%8zu B "
                    "| residual %.2e\n",
                    record.m_Problem.c_str(), record.m_Solver.c_str(), GetName(record.m_Report.m_Outcome), record.m_Report.m_Iterations,
                    applies.c_str(), record.m_SetupMilliseconds, record.m_SetupAllocations.m_Count, record.m_SetupAllocations.m_Bytes,
                    record.m_SolveMilliseconds, record.m_FirstAllocations.m_Count, record.m_FirstAllocations.m_Bytes,
                    record.m_ReuseAllocations.m_Count, record.m_ReuseAllocations.m_Bytes, record.m_IndependentResidual);
        g_Records.push_back(record);
        records.push_back(std::move(record));
    }
    return records;
}

// 収束と報告した解は、独立に計算した残差と、解法どうしの差でも確認します。
void CheckAgreement(const std::vector<Record>& records, const std::string& name)
{
    const Record* pReference = nullptr;
    double maximumDifference = 0.0;
    for (const Record& record : records)
    {
        if (record.m_Report.m_Outcome != Outcome::Converged)
        {
            continue;
        }
        const std::string label = record.m_Problem + " / " + record.m_Solver;
        Check(record.m_IndependentResidual <= ResidualTolerance, name + " independent residual: " + label);
        if (pReference == nullptr)
        {
            pReference = &record;
            continue;
        }
        const double difference = RelativeDifference(record.m_Solution, pReference->m_Solution);
        maximumDifference = std::max(maximumDifference, difference);
        Check(difference <= SolutionTolerance, name + " solution difference: " + label);
    }
    Check(pReference != nullptr, name + " has a converged solver");
    std::printf("%s max_solution_difference=%.3e\n", name.c_str(), maximumDifference);
}

void CheckOutcome(const std::vector<Record>& records, const std::string& solver, Outcome expected)
{
    const auto iterator = std::ranges::find(records, solver, &Record::m_Solver);
    Check(iterator != records.end() && iterator->m_Report.m_Outcome == expected, "outcome: " + solver + " is " + GetName(expected));
}

using Entry = SparseMatrix::Entry;

Vector Multiply(const std::vector<Entry>& entries, std::span<const double> input)
{
    Vector output(input.size(), 0.0);
    for (const Entry& entry : entries)
    {
        output[entry.m_Row] += entry.m_Value * input[entry.m_Column];
    }
    return output;
}

// N11: 変係数の Poisson 方程式です。X の両端を 0 に固定し、残りの面は流束 0 とします。
void ComparePoisson()
{
    constexpr std::uint32_t resolution = 16;
    const Numerical::GridIndex extent{resolution, resolution, resolution};
    const double spacing = 1.0 / resolution;
    const auto geometry = Numerical::GridGeometry::Create({}, {spacing, spacing, spacing}, extent);
    const std::array axes{Numerical::GridAxis::X, Numerical::GridAxis::Y, Numerical::GridAxis::Z};
    std::vector<Numerical::GridLayout> layouts;
    std::array<Vector, 3> coefficients;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        layouts.push_back(*Numerical::GridLayout::Create(*geometry, Numerical::GridPlacement::FaceCentered, axes[axis]));
        coefficients[axis].resize(layouts[axis].GetSampleCount());
        for (std::size_t face = 0; face < coefficients[axis].size(); ++face)
        {
            coefficients[axis][face] = 1.5 + std::sin(0.3 * static_cast<double>(face) + static_cast<double>(axis));
        }
    }
    const Numerical::VectorGridView view{*Numerical::ScalarGridView::Create(coefficients[0], layouts[0]),
                                         *Numerical::ScalarGridView::Create(coefficients[1], layouts[1]),
                                         *Numerical::ScalarGridView::Create(coefficients[2], layouts[2])};
    Numerical::GridBoundary boundary{};
    boundary[0].m_Lower.m_Type = Numerical::GridBoundaryType::Dirichlet;
    boundary[0].m_Upper.m_Type = Numerical::GridBoundaryType::Dirichlet;
    const auto poisson = Numerical::PoissonOperator::Create(*geometry, view, boundary);
    Check(poisson.has_value(), "N11 Poisson operator");
    if (poisson.has_value() == false)
    {
        return;
    }

    // 演算子を使わずに、面の係数から行列を組み立てます。固定面までの距離は格子幅の半分です。
    std::vector<Entry> entries;
    const std::array<std::size_t, 3> stride{1, resolution, std::size_t{resolution} * resolution};
    const double weight = 1.0 / (spacing * spacing);
    for (std::uint32_t z = 0; z < resolution; ++z)
    {
        for (std::uint32_t y = 0; y < resolution; ++y)
        {
            for (std::uint32_t x = 0; x < resolution; ++x)
            {
                const Numerical::GridIndex index{x, y, z};
                const std::size_t cell = x + y * stride[1] + z * stride[2];
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    Numerical::GridIndex upper = index;
                    ++upper[axis];
                    const double upperWeight = weight * coefficients[axis][*layouts[axis].FindIndex(upper)];
                    if (upper[axis] < resolution)
                    {
                        const std::size_t neighbor = cell + stride[axis];
                        entries.push_back({cell, cell, upperWeight});
                        entries.push_back({neighbor, neighbor, upperWeight});
                        entries.push_back({cell, neighbor, -upperWeight});
                        entries.push_back({neighbor, cell, -upperWeight});
                    }
                    else if (axis == 0)
                    {
                        entries.push_back({cell, cell, 2.0 * upperWeight});
                    }
                    if (axis == 0 && index[axis] == 0)
                    {
                        entries.push_back({cell, cell, 2.0 * weight * coefficients[axis][*layouts[axis].FindIndex(index)]});
                    }
                }
            }
        }
    }
    Problem problem;
    problem.m_Name = "Poisson 4096";
    problem.m_Rhs.resize(poisson->GetSize());
    for (std::size_t cell = 0; cell < problem.m_Rhs.size(); ++cell)
    {
        problem.m_Rhs[cell] = std::cos(0.37 * static_cast<double>(cell));
    }
    problem.m_Action = [&entries](std::span<const double> input) { return Multiply(entries, input); };

    const CountingOperator<Numerical::PoissonOperator> op(*poisson, true);
    std::vector<SolverCase> cases;
    AddMathCG(cases, op);
    AddPhysicsCG(cases, op);
    auto pFactor = std::make_shared<std::optional<Math::IncompleteCholesky0<double>>>();
    cases.push_back({"Math PCG IC(0)",
                     [&entries, pFactor]()
                     {
                         const std::size_t size = std::size_t{resolution} * resolution * resolution;
                         const auto matrix = SparseMatrix::FromCOO(size, size, entries);
                         if (matrix.has_value())
                         {
                             *pFactor = Math::IncompleteCholesky0<double>::FromMatrix(*matrix);
                         }
                         return pFactor->has_value();
                     },
                     [&op, pFactor](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     {
                         return ToReport(Math::SolveMatrixFreePCG<double>(op, rhs, solution, **pFactor,
                                                                         {options.m_Tolerance, options.m_MaxIterations}));
                     }});
    auto pMultigrid = std::make_shared<std::optional<Numerical::GeometricMultigrid>>();
    cases.push_back({"Physics Multigrid",
                     [&poisson, pMultigrid]()
                     {
                         *pMultigrid = Numerical::GeometricMultigrid::Create(*poisson);
                         return pMultigrid->has_value();
                     },
                     [pMultigrid](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     { return ToReport((*pMultigrid)->Solve(rhs, solution, {options.m_MaxIterations, options.m_Tolerance, 0.0})); },
                     false});
    AddNonsymmetric(cases, op);
    const std::vector<Record> records = Compare(problem, op, cases);
    CheckAgreement(records, "N11 Poisson");
    for (const SolverCase& solver : cases)
    {
        CheckOutcome(records, solver.m_Name, Outcome::Converged);
    }
}

// 有効行列 K + (4/Δt²) M を、組立なしの剛性と対角質量から作用させます。拘束した自由度は 0 として扱います。
class MatrixFreeEffectiveOperator
{
public:
    MatrixFreeEffectiveOperator(const Continuum::LinearElasticStiffnessOperator& stiffness, const Continuum::LinearElasticNewmarkSystem& system)
        : m_Stiffness(stiffness)
        , m_System(system)
        , m_Input(stiffness.GetSize())
        , m_Output(stiffness.GetSize())
    {
    }

    std::size_t GetSize() const
    {
        return m_System.m_FreeDofs.size();
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        std::fill(m_Input.begin(), m_Input.end(), 0.0);
        for (std::size_t index = 0; index < input.size(); ++index)
        {
            m_Input[m_System.m_FreeDofs[index]] = input[index];
        }
        if (m_Stiffness.Apply(m_Input, m_Output) == false)
        {
            return false;
        }
        for (std::size_t index = 0; index < output.size(); ++index)
        {
            const std::size_t dof = m_System.m_FreeDofs[index];
            output[index] = m_Output[dof] + GetMassFactor() * m_System.m_Mass[dof] * input[index];
        }
        return true;
    }

    bool GetDiagonal(std::span<double> output) const
    {
        if (m_Stiffness.GetDiagonal(m_Output) == false)
        {
            return false;
        }
        for (std::size_t index = 0; index < output.size(); ++index)
        {
            const std::size_t dof = m_System.m_FreeDofs[index];
            output[index] = m_Output[dof] + GetMassFactor() * m_System.m_Mass[dof];
        }
        return true;
    }

private:
    double GetMassFactor() const
    {
        return 4.0 / (m_System.m_TimeStep * m_System.m_TimeStep);
    }

    const Continuum::LinearElasticStiffnessOperator& m_Stiffness;
    const Continuum::LinearElasticNewmarkSystem& m_System;
    mutable Vector m_Input;
    mutable Vector m_Output;
};

// N11・N13: 線形動的 FEM の有効行列です。CSR と組立なしの両方で解きます。
void CompareContinuum()
{
    constexpr double cellSize = 0.1;
    constexpr double density = 1000.0;
    constexpr double timeStep = 1.0 / 60.0;
    const auto mesh = ContinuumTest::MakeBox(10, 5, 5, cellSize);
    const auto material = ContinuumTest::MakeMaterial(1e7, 0.3);
    const auto stiffness = Continuum::AssembleLinearElasticStiffness(mesh.m_Points, mesh.m_Cells, material);
    const auto matrixFree = Continuum::LinearElasticStiffnessOperator::Build(mesh.m_Points, mesh.m_Cells, material);
    const auto mass = Continuum::ComputeContinuumMass(mesh.m_Points, mesh.m_Cells, density);
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < mesh.m_Points.size(); ++node)
    {
        for (std::uint32_t axis = 0; axis < 3 && mesh.m_Points[node].x == 0.0; ++axis)
        {
            conditions.push_back({node, axis, 0.0});
        }
    }
    Check(stiffness.HasValue() && matrixFree.HasValue() && mass.HasValue(), "N11 FEM precondition");
    if (stiffness.HasValue() == false || matrixFree.HasValue() == false || mass.HasValue() == false)
    {
        return;
    }
    const auto system = Continuum::PrepareLinearElasticNewmark(*stiffness, mass->m_NodeMass, conditions, timeStep);
    Check(system.HasValue() && system->m_Effective.has_value(), "N11 FEM system");
    if (system.HasValue() == false || system->m_Effective.has_value() == false)
    {
        return;
    }

    // N13: K x の一致、保持する量、1 回の時間です。
    Vector displacement(stiffness->GetSize());
    for (std::size_t dof = 0; dof < displacement.size(); ++dof)
    {
        displacement[dof] = std::sin(0.61 * static_cast<double>(dof));
    }
    const auto difference = Continuum::CompareStiffnessAction(*stiffness, *matrixFree, displacement);
    Check(difference.HasValue() && difference->m_Scale > 0.0 && difference->m_MaxDifference <= ActionTolerance * difference->m_Scale,
          "N13 stiffness action");
    const MatrixFreeEffectiveOperator freeEffective(*matrixFree, *system);
    const Vector freeInput(displacement.begin(), displacement.begin() + static_cast<std::ptrdiff_t>(freeEffective.GetSize()));
    Vector assembledOutput(freeInput.size());
    Vector freeOutput(freeInput.size());
    Check(system->m_Effective->Apply(freeInput, assembledOutput) && freeEffective.Apply(freeInput, freeOutput)
              && RelativeDifference(freeOutput, assembledOutput) <= ActionTolerance,
          "N13 effective action");
    const auto measureApply = [&](const auto& op, std::span<double> output)
    {
        constexpr int repeats = 50;
        std::array<double, TimingSamples> samples{};
        for (double& sample : samples)
        {
            sample = MeasureMilliseconds(
                [&]()
                {
                    for (int repeat = 0; repeat < repeats; ++repeat)
                    {
                        Check(op.Apply(freeInput, output), "N13 apply");
                    }
                });
        }
        std::sort(samples.begin(), samples.end());
        return samples[TimingSamples / 2] / repeats;
    };
    const double assembledTime = measureApply(*system->m_Effective, assembledOutput);
    const double freeTime = measureApply(freeEffective, freeOutput);
    std::printf("N13 dofs=%zu free=%zu action_difference=%.3e effective_difference=%.3e csr_K=%zu B csr_effective=%zu B matrix_free_K=%zu B "
                "csr_apply=%.5f ms matrix_free_apply=%.5f ms\n",
                stiffness->GetSize(), freeEffective.GetSize(), difference->m_MaxDifference / difference->m_Scale,
                RelativeDifference(freeOutput, assembledOutput), stiffness->GetStorageBytes(), system->m_Effective->GetStorageBytes(),
                matrixFree->GetStorageBytes(), assembledTime, freeTime);

    // 独立残差は、組立前の要素ごとの作用から計算します。
    Problem problem;
    problem.m_Name = "FEM dynamic CSR";
    problem.m_Rhs.resize(freeEffective.GetSize());
    for (std::size_t index = 0; index < problem.m_Rhs.size(); ++index)
    {
        // Z 方向の重力と、向きの異なる小さい力です。
        const std::size_t dof = system->m_FreeDofs[index];
        problem.m_Rhs[index] = (dof % 3 == 2 ? -9.81 * system->m_Mass[dof] : 0.0) + 0.1 * std::sin(static_cast<double>(dof));
    }
    problem.m_Action = [&freeEffective](std::span<const double> input)
    {
        Vector output(input.size());
        Check(freeEffective.Apply(input, output), "N11 FEM independent action");
        return output;
    };
    const CountingOperator<SparseMatrix> assembled(*system->m_Effective, true);
    std::vector<SolverCase> cases;
    AddMathCG(cases, assembled);
    AddPhysicsCG(cases, assembled);
    auto pFactor = std::make_shared<std::optional<Math::IncompleteCholesky0<double>>>();
    cases.push_back({"Math PCG IC(0)",
                     [&system, pFactor]()
                     {
                         *pFactor = Math::IncompleteCholesky0<double>::FromMatrix(*system->m_Effective);
                         return pFactor->has_value();
                     },
                     [&assembled, pFactor](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     {
                         return ToReport(Math::SolveMatrixFreePCG<double>(assembled, rhs, solution, **pFactor,
                                                                         {options.m_Tolerance, options.m_MaxIterations}));
                     }});
    std::vector<Record> records = Compare(problem, assembled, cases);
    for (const char* pName : {"Math CG", "Math PCG Jacobi", "Physics CG", "Physics PCG Jacobi"})
    {
        CheckOutcome(records, pName, Outcome::Converged);
    }

    // 組立なしの求解の独立残差は、逆に CSR から計算します。
    Problem freeProblem = problem;
    freeProblem.m_Name = "FEM dynamic matrix-free";
    freeProblem.m_Action = [&system](std::span<const double> input)
    {
        Vector output(input.size());
        Check(system->m_Effective->Apply(input, output), "N13 independent action");
        return output;
    };
    const CountingOperator<MatrixFreeEffectiveOperator> unassembled(freeEffective, true);
    std::vector<SolverCase> freeCases;
    AddMathCG(freeCases, unassembled);
    AddPhysicsCG(freeCases, unassembled);
    const std::vector<Record> freeRecords = Compare(freeProblem, unassembled, freeCases);
    for (const SolverCase& solver : freeCases)
    {
        CheckOutcome(freeRecords, solver.m_Name, Outcome::Converged);
    }
    records.insert(records.end(), freeRecords.begin(), freeRecords.end());
    CheckAgreement(records, "N11 FEM (N13 CSR and matrix-free)");
}

// N12: 移流を含む陰的輸送は非対称です。SPD 専用の解法に適用条件があることも記録します。
void CompareTransport()
{
    constexpr std::uint32_t resolution = 64;
    const Numerical::GridIndex extent{resolution, resolution, 1};
    constexpr double spacing = 1.0 / resolution;
    constexpr double timeStep = 0.1;
    constexpr double diffusion = 0.4;
    constexpr std::size_t count = std::size_t{resolution} * resolution;
    std::vector<Math::Vec3> velocity(count);
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        // 値は 2 進で割り切れる数にし、float への変換で誤差が出ないようにします。
        velocity[cell] = {cell % 3 == 0 ? 1.0f : 0.5f, cell % 5 == 0 ? -0.25f : 0.75f, 0.0f};
    }
    const auto transport =
        Numerical::ImplicitGridTransportOperator::Create(extent, {spacing, spacing, 1.0}, timeStep, {diffusion, diffusion, 0.0}, velocity);
    Check(transport.has_value(), "N12 transport operator");
    if (transport.has_value() == false)
    {
        return;
    }
    // 上流側の重みから、演算子とは別に行列を組み立てます。
    std::vector<Entry> entries;
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        entries.push_back({cell, cell, 1.0});
        const std::array<std::size_t, 2> coordinate{cell % resolution, cell / resolution};
        const std::array<std::size_t, 2> stride{1, resolution};
        for (std::size_t axis = 0; axis < 2; ++axis)
        {
            if (coordinate[axis] + 1 == resolution)
            {
                continue;
            }
            const std::size_t neighbor = cell + stride[axis];
            const double flow = timeStep * static_cast<double>(velocity[cell][static_cast<int>(axis)]) / spacing;
            const double fromCell = diffusion + std::max(flow, 0.0);
            const double fromNeighbor = diffusion + std::max(-flow, 0.0);
            entries.push_back({cell, cell, fromCell});
            entries.push_back({neighbor, cell, -fromCell});
            entries.push_back({neighbor, neighbor, fromNeighbor});
            entries.push_back({cell, neighbor, -fromNeighbor});
        }
    }
    Problem problem;
    problem.m_Name = "Implicit transport 4096";
    problem.m_Rhs.resize(count);
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        problem.m_Rhs[cell] = 1.0 + std::sin(0.05 * static_cast<double>(cell));
    }
    problem.m_Action = [&entries](std::span<const double> input) { return Multiply(entries, input); };
    const CountingOperator<Numerical::ImplicitGridTransportOperator> op(*transport, false);
    std::vector<SolverCase> cases;
    AddNonsymmetric(cases, op);
    AddNonsymmetricJacobi(cases, op);
    auto pFactor = std::make_shared<std::optional<Math::IncompleteLU0<double>>>();
    auto pWorkspace = std::make_shared<Math::GmresWorkspace<double>>();
    cases.push_back({"Math GMRES(30) ILU(0)",
                     [&entries, pFactor]()
                     {
                         const auto matrix = SparseMatrix::FromCOO(count, count, entries);
                         if (matrix.has_value())
                         {
                             *pFactor = Math::IncompleteLU0<double>::FromMatrix(*matrix);
                         }
                         return pFactor->has_value();
                     },
                     [&op, pFactor, pWorkspace](std::span<const double> rhs, std::span<double> solution, const SolverOptions& options)
                     {
                         return ToReport(Math::SolveMatrixFreePreconditionedGMRES<double>(
                             op, rhs, solution, **pFactor, *pWorkspace, {{options.m_Tolerance, options.m_MaxIterations}, Restart}));
                     }});
    const std::size_t applicable = cases.size();
    // Math の CG は対称性を検査しない契約です。結果は記録だけにし、収束と報告した場合の残差だけを判定します。
    AddMathCG(cases, op);
    AddPhysicsCG(cases, op);
    const std::vector<Record> records = Compare(problem, op, cases);
    CheckAgreement(records, "N12 transport");
    for (std::size_t index = 0; index < applicable; ++index)
    {
        CheckOutcome(records, cases[index].m_Name, Outcome::Converged);
    }
    for (const char* pName : {"Physics CG", "Physics PCG Jacobi"})
    {
        CheckOutcome(records, pName, Outcome::RequiresPositiveDefinite);
        const auto iterator = std::ranges::find(records, pName, &Record::m_Solver);
        Check(iterator != records.end() && iterator->m_Applies == 0 && Norm(iterator->m_Solution) == 0.0, "N12 rejected before the first product");
    }
}

// 小さい密行列です。
class DenseOperator
{
public:
    explicit DenseOperator(std::array<double, 4> values)
        : m_Values(values)
    {
    }

    std::size_t GetSize() const
    {
        return 2;
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        output[0] = m_Values[0] * input[0] + m_Values[1] * input[1];
        output[1] = m_Values[2] * input[0] + m_Values[3] * input[1];
        return true;
    }

    bool GetDiagonal(std::span<double> output) const
    {
        output[0] = m_Values[0];
        output[1] = m_Values[3];
        return true;
    }

private:
    std::array<double, 4> m_Values;
};

struct FailureCase
{
    std::string m_Name;
    DenseOperator m_Operator;
    bool m_IsDeclaredPositiveDefinite;
    Vector m_Rhs;
    SolverOptions m_Options;
    // 解がある場合だけ true です。
    bool m_HasSolution;
    // 解法の側で入力を拒否する場合です。
    bool m_IsInvalid;
};

// N12: 適用できない問題、特異な問題、不正な入力、反復の上限での状態と出力です。
void CompareFailures()
{
    constexpr double initialValue = 0.25;
    const double notANumber = std::numeric_limits<double>::quiet_NaN();
    const std::vector<FailureCase> failures{
        {"indefinite, not declared", DenseOperator({1, 2, 2, 1}), false, {1, -1}, {}, true, false},
        {"indefinite, declared SPD", DenseOperator({1, 2, 2, 1}), true, {1, -1}, {}, true, false},
        {"singular, incompatible", DenseOperator({1, -1, -1, 1}), true, {1, 0}, {1e-10, 50}, false, false},
        {"NaN in rhs", DenseOperator({2, 0, 0, 1}), true, {notANumber, 0}, {}, false, true},
        {"rhs size", DenseOperator({2, 0, 0, 1}), true, {1, 0, 0}, {}, false, true},
        {"negative tolerance", DenseOperator({2, 0, 0, 1}), true, {1, 0}, {-1.0, 100}, false, true},
    };
    for (const FailureCase& failure : failures)
    {
        const CountingOperator<DenseOperator> op(failure.m_Operator, failure.m_IsDeclaredPositiveDefinite);
        std::vector<SolverCase> cases;
        AddMathCG(cases, op);
        AddPhysicsCG(cases, op);
        AddNonsymmetric(cases, op);
        g_PlannedRecords += cases.size();
        for (const SolverCase& solver : cases)
        {
            Record record;
            record.m_Problem = failure.m_Name;
            record.m_Solver = solver.m_Name;
            record.m_Solution.assign(2, initialValue);
            Check(solver.m_Setup(), "N12 setup: " + failure.m_Name + " / " + solver.m_Name);
            op.ResetApplies();
            record.m_Report = solver.m_Solve(failure.m_Rhs, record.m_Solution, failure.m_Options);
            record.m_Applies = op.GetApplies();
            const std::string label = failure.m_Name + " / " + solver.m_Name;
            const Outcome outcome = record.m_Report.m_Outcome;
            const bool isUnchanged = record.m_Solution == Vector(2, initialValue);
            const bool isFinite = std::isfinite(record.m_Solution[0]) && std::isfinite(record.m_Solution[1]);
            Check(isFinite, "N12 the output is finite: " + label);
            double residual = notANumber;
            if (failure.m_IsInvalid)
            {
                Check(outcome == Outcome::InvalidInput && isUnchanged, "N12 invalid input is rejected without a change: " + label);
            }
            else
            {
                Vector product(2);
                failure.m_Operator.Apply(record.m_Solution, product);
                residual = RelativeDifference(product, failure.m_Rhs);
                // 失敗を収束と報告しないこと、収束の報告が独立残差と一致することを確認します。
                Check((outcome == Outcome::Converged) == (residual <= ResidualTolerance), "N12 the status matches the residual: " + label);
                Check(failure.m_HasSolution || outcome != Outcome::Converged, "N12 no solution exists: " + label);
            }
            const bool isPhysics = solver.m_Name.starts_with("Physics");
            if (isPhysics && failure.m_IsDeclaredPositiveDefinite == false)
            {
                Check(outcome == Outcome::RequiresPositiveDefinite && isUnchanged, "N12 the declaration is required: " + label);
            }
            std::printf("%-26s | %-24s | %-24s | it %3zu | A %3zu | output (%g, %g)%s | residual %.2e\n", record.m_Problem.c_str(),
                        record.m_Solver.c_str(), GetName(outcome), record.m_Report.m_Iterations, record.m_Applies, record.m_Solution[0],
                        record.m_Solution[1], isUnchanged ? " unchanged" : "", residual);
            record.m_IndependentResidual = residual;
            g_Records.push_back(std::move(record));
        }
    }
}

// N12: 反復の上限に達した場合は、途中の有限な反復値が出力に残ります。
void CompareIterationLimit()
{
    constexpr std::size_t size = 64;
    constexpr std::size_t limit = 3;
    std::vector<Entry> entries;
    for (std::size_t row = 0; row < size; ++row)
    {
        entries.push_back({row, row, 2.0});
        if (row + 1 < size)
        {
            entries.push_back({row, row + 1, -1.0});
            entries.push_back({row + 1, row, -1.0});
        }
    }
    const auto matrix = SparseMatrix::FromCOO(size, size, entries);
    Check(matrix.has_value(), "N12 limit matrix");
    if (matrix.has_value() == false)
    {
        return;
    }
    const CountingOperator<SparseMatrix> op(*matrix, true);
    const Vector rhs(size, 1.0);
    std::vector<SolverCase> cases;
    AddMathCG(cases, op);
    AddPhysicsCG(cases, op);
    AddNonsymmetric(cases, op);
    g_PlannedRecords += cases.size();
    for (const SolverCase& solver : cases)
    {
        Record record;
        record.m_Problem = "iteration limit 3";
        record.m_Solver = solver.m_Name;
        record.m_Solution.assign(size, 0.0);
        Check(solver.m_Setup(), "N12 limit setup: " + solver.m_Name);
        op.ResetApplies();
        record.m_Report = solver.m_Solve(rhs, record.m_Solution, {SolverTolerance, limit});
        record.m_Applies = op.GetApplies();
        record.m_IndependentResidual = RelativeDifference(Multiply(entries, record.m_Solution), rhs);
        Check(record.m_Report.m_Outcome == Outcome::IterationLimit && record.m_Report.m_Iterations == limit
                  && std::isfinite(record.m_IndependentResidual) && record.m_IndependentResidual > ResidualTolerance
                  && Norm(record.m_Solution) > 0.0,
              "N12 iteration limit: " + solver.m_Name);
        std::printf("%-26s | %-24s | %-24s | it %3zu | A %3zu | partial output | residual %.2e\n", record.m_Problem.c_str(),
                    record.m_Solver.c_str(), GetName(record.m_Report.m_Outcome), record.m_Report.m_Iterations, record.m_Applies,
                    record.m_IndependentResidual);
        g_Records.push_back(std::move(record));
    }
}
}

int main()
{
    ComparePoisson();
    CompareContinuum();
    CompareTransport();
    CompareFailures();
    CompareIterationLimit();
    // N14: 予定した組み合わせを 1 件も省かずに記録したことを確認します。
    const auto converged =
        std::ranges::count_if(g_Records, [](const Record& record) { return record.m_Report.m_Outcome == Outcome::Converged; });
    Check(g_Records.size() == g_PlannedRecords && g_Records.empty() == false, "N14 all records");
    std::printf("N14 records=%zu planned=%zu converged=%zu not_converged=%zu\n", g_Records.size(), g_PlannedRecords,
                static_cast<std::size_t>(converged), g_Records.size() - static_cast<std::size_t>(converged));
    if (ContinuumTest::g_FailureCount != 0)
    {
        std::printf("PhysicsNumericalComparisonTests: %d failure(s)\n", ContinuumTest::g_FailureCount);
        return 1;
    }
    std::printf("PhysicsNumericalComparisonTests: all passed (N11-N14)\n");
    return 0;
}
