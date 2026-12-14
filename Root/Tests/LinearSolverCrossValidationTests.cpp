#include "Support/LinearSolverFixture.h"

#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Physics/Numerical/Linear/LinearSolver.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <random>
#include <utility>

namespace Raven::tests
{

std::vector<LinearSolverFixture> MakeLinearSolverFixtures()
{
    std::vector<LinearSolverFixture> fixtures;
    auto add = [&](const char* pName, std::size_t size, std::vector<double> matrix)
    {
        LinearSolverFixture fixture{pName, std::move(matrix), {}, {}, {}, {}};
        fixture.m_Exact.resize(size);
        fixture.m_Rhs.resize(size);
        fixture.m_ZeroInitial.resize(size);
        fixture.m_NonzeroInitial.resize(size, 0.25);
        for (std::size_t i = 0; i < size; ++i)
        {
            const double magnitude = static_cast<double>(i % 7 + 1);
            fixture.m_Exact[i] = i % 2 == 0 ? magnitude : -magnitude;
        }

        // Solver 用の Apply を使わず、行列の列を足し合わせて b = A*x_exact を作ります。
        for (std::size_t column = 0; column < size; ++column)
        {
            for (std::size_t row = 0; row < size; ++row)
            {
                fixture.m_Rhs[row] += fixture.m_Matrix[row * size + column] * fixture.m_Exact[column];
            }
        }
        fixtures.push_back(std::move(fixture));
    };

    add("scalar", 1, {2});
    add("diagonal", 4, {2, 0, 0, 0, 0, 3, 0, 0, 0, 0, 5, 0, 0, 0, 0, 7});
    add("coupled 3x3", 3, {4, -1, 0, -1, 5, -1, 0, -1, 6});

    auto addPoisson = [&](const char* pName, std::size_t nx, std::size_t ny, std::size_t nz, int dimensions)
    {
        const std::size_t size = nx * ny * nz;
        std::vector<double> matrix(size * size);
        auto connect = [&](std::size_t left, std::size_t right)
        {
            matrix[left * size + right] = -1;
            matrix[right * size + left] = -1;
        };
        for (std::size_t z = 0; z < nz; ++z)
        {
            for (std::size_t y = 0; y < ny; ++y)
            {
                for (std::size_t x = 0; x < nx; ++x)
                {
                    const std::size_t row = x + nx * (y + ny * z);
                    // 外側は同次 Dirichlet。未知点がない方向でも対角に寄与を残します。
                    matrix[row * size + row] = 2.0 * dimensions;
                    if (x + 1 < nx)
                    {
                        connect(row, row + 1);
                    }
                    if (y + 1 < ny)
                    {
                        connect(row, row + nx);
                    }
                    if (z + 1 < nz)
                    {
                        connect(row, row + nx * ny);
                    }
                }
            }
        }
        add(pName, size, std::move(matrix));
    };
    addPoisson("Poisson 1D", 8, 1, 1, 1);
    addPoisson("Poisson 2D", 4, 3, 1, 2);
    addPoisson("Poisson 3D", 4, 3, 3, 3);

    constexpr std::size_t size = 6;
    constexpr double lambda = 2.0;
    constexpr std::uint32_t seed = 0x43535630u;
    std::mt19937 random(seed);
    std::vector<double> factors(size * size);
    for (double& value : factors)
    {
        // エンジン出力から直接整数へ写像し、標準ライブラリの分布実装に依存しないようにします。
        value = static_cast<int>(random() % 9u) - 4;
    }
    std::vector<double> matrix(size * size);
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            for (std::size_t k = 0; k < size; ++k)
            {
                matrix[row * size + column] += factors[k * size + row] * factors[k * size + column];
            }
        }
        matrix[row * size + row] += lambda;
    }
    add("seeded Gram + shift", size, std::move(matrix));
    return fixtures;
}

LinearSolverFixtureOperator::LinearSolverFixtureOperator(const LinearSolverFixture& fixture)
    : m_Fixture(fixture)
{
}

bool LinearSolverFixtureOperator::Apply(std::span<const double> input, std::span<double> output) const
{
    const std::size_t size = GetSize();
    if (input.size() != size || output.size() != size)
    {
        return false;
    }
    for (std::size_t row = 0; row < size; ++row)
    {
        double value = 0.0;
        for (std::size_t column = 0; column < size; ++column)
        {
            value += m_Fixture.m_Matrix[row * size + column] * input[column];
        }
        output[row] = value;
    }
    return true;
}

bool LinearSolverFixtureOperator::GetDiagonal(std::span<double> output) const
{
    const std::size_t size = GetSize();
    if (output.size() != size)
    {
        return false;
    }
    for (std::size_t i = 0; i < size; ++i)
    {
        output[i] = m_Fixture.m_Matrix[i * (size + 1)];
    }
    return true;
}

} // namespace Raven::tests


namespace
{
using Raven::tests::LinearSolverFixture;
using Raven::tests::LinearSolverFixtureOperator;

static_assert(Raven::math::MatrixFreeOperator<LinearSolverFixtureOperator, double>);
static_assert(Raven::ph::numerical::LinearOperatorLike<LinearSolverFixtureOperator>);

bool Check(bool isValid, const LinearSolverFixture& fixture, const char* pDescription)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "%s: %s\n", fixture.m_pName, pDescription);
    }
    return isValid;
}

bool CheckDenseReference(const LinearSolverFixture& fixture)
{
    const std::size_t size = fixture.m_Exact.size();
    std::vector<double> lower(size * size);
    // CG / PCG と独立した Cholesky 分解で、格納行列の対称性と正のピボットを検証します。
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column <= row; ++column)
        {
            double value = fixture.m_Matrix[row * size + column];
            if (Check(value == fixture.m_Matrix[column * size + row], fixture, "matrix symmetry") == false)
            {
                return false;
            }
            for (std::size_t k = 0; k < column; ++k)
            {
                value -= lower[row * size + k] * lower[column * size + k];
            }
            if (row == column)
            {
                if (Check(std::isfinite(value) && value > 0.0, fixture, "positive Cholesky pivot") == false)
                {
                    return false;
                }
                lower[row * size + column] = std::sqrt(value);
            }
            else
            {
                lower[row * size + column] = value / lower[column * size + column];
            }
        }
    }

    // L*y=b と L^T*x=y を順に解き、生成時に与えた既知解と照合します。
    std::vector<double> solution = fixture.m_Rhs;
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < row; ++column)
        {
            solution[row] -= lower[row * size + column] * solution[column];
        }
        solution[row] /= lower[row * size + row];
    }
    for (std::size_t index = size; index > 0; --index)
    {
        const std::size_t row = index - 1;
        for (std::size_t column = row + 1; column < size; ++column)
        {
            solution[row] -= lower[column * size + row] * solution[column];
        }
        solution[row] /= lower[row * size + row];
    }
    // 小規模な基準問題の直接解法に対する絶対誤差。CSV01 の反復停止閾値とは独立です。
    constexpr double referenceTolerance = 1e-12;
    return Check(std::ranges::equal(solution, fixture.m_Exact, [](double actual, double expected)
    {
        return std::abs(actual - expected) <= referenceTolerance;
    }), fixture, "Cholesky solution matches known solution");
}
namespace math = Raven::math;
namespace physics = Raven::ph::numerical;

constexpr double Tolerance = 1e-8;
constexpr double ResidualMargin = 1.01;
constexpr std::size_t MaxIterations = 1000;

struct ComparisonCase
{
    const char* m_pName;
    std::span<const double> m_Rhs;
    std::span<const double> m_Initial;
    std::span<const double> m_Exact;
    double m_SolutionTolerance;
    std::size_t m_MaxIterations = MaxIterations;
    bool m_ShouldLimitCG = false;
};

bool CheckComparison(const LinearSolverFixture& fixture, const ComparisonCase& test,
    const char* pSolver, const char* pStatus, bool isExpectedStatus, std::size_t iterations,
    std::span<const double> solution, bool shouldConverge, double reportedResidual)
{
    double rhsNorm = 0.0;
    double residual = 0.0;
    double exactNorm = 0.0;
    double error = 0.0;
    const std::size_t size = solution.size();
    for (std::size_t row = 0; row < size; ++row)
    {
        // Solver の Apply や残差報告を使わず、逆順の積和で元の係数から真残差を再計算します。
        long double difference = test.m_Rhs[row];
        for (std::size_t column = size; column > 0; --column)
        {
            const std::size_t index = column - 1;
            difference -= static_cast<long double>(fixture.m_Matrix[row * size + index]) * solution[index];
        }
        residual = std::hypot(residual, static_cast<double>(difference));
        rhsNorm = std::hypot(rhsNorm, test.m_Rhs[row]);
        exactNorm = std::hypot(exactNorm, test.m_Exact[row]);
        error = std::hypot(error, solution[row] - test.m_Exact[row]);
    }
    const double scaledError = exactNorm == 0.0 ? error : error / exactNorm;
    const double threshold = Tolerance * (rhsNorm == 0.0 ? 1.0 : rhsNorm);
    const bool isFinite = std::ranges::all_of(solution, [](double value) { return std::isfinite(value); }) &&
        std::isfinite(residual) && std::isfinite(scaledError) && std::isfinite(reportedResidual);
    std::printf("%s | %s | %s | %s | %zu | %.12e | ", fixture.m_pName, test.m_pName, pSolver, pStatus,
        iterations, residual);
    if (rhsNorm == 0.0)
    {
        std::printf("N/A");
    }
    else
    {
        std::printf("%.12e", residual / rhsNorm);
    }
    std::printf(" | %.12e (%s) | %s\n", scaledError, exactNorm == 0.0 ? "abs" : "rel",
        isFinite ? "finite" : "nonfinite");
    const bool isResidualValid = shouldConverge ? residual <= ResidualMargin * threshold : residual > threshold;
    const bool isErrorValid = shouldConverge == false || scaledError <= test.m_SolutionTolerance;
    const bool isCountValid = shouldConverge ? iterations <= test.m_MaxIterations : iterations == test.m_MaxIterations;
    return Check(isExpectedStatus && isFinite && isResidualValid && isErrorValid && isCountValid, fixture, pSolver);
}

bool CompareSolvers(const LinearSolverFixture& fixture, const ComparisonCase& test, bool shouldCompareJacobi = false)
{
    const LinearSolverFixtureOperator op(fixture);
    std::vector<double> diagonal(op.GetSize());
    if (op.GetDiagonal(diagonal) == false)
    {
        return Check(false, fixture, "Jacobi diagonal");
    }
    const auto jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    if (jacobi.has_value() == false)
    {
        return Check(false, fixture, "Math Jacobi construction");
    }

    std::vector<double> solution(test.m_Initial.begin(), test.m_Initial.end());
    const math::IterativeSolveOptions<double> mathOptions{Tolerance, test.m_MaxIterations};
    auto checkMath = [&](const char* pName, const math::MatrixFreeResult<double>& result, bool shouldConverge)
    {
        using Status = math::MatrixFreeStatus;
        const Status expected = shouldConverge ? Status::Converged : Status::IterationLimit;
        const char* pStatus = result.m_Status == Status::Converged ? "Converged" :
            result.m_Status == Status::IterationLimit ? "IterationLimit" : "Unexpected";
        return CheckComparison(fixture, test, pName, pStatus, result.m_Status == expected, result.m_Iterations,
            solution, shouldConverge, result.m_RelativeResidual);
    };
    const bool shouldConvergeCG = test.m_ShouldLimitCG == false;
    bool isValid = checkMath("Math CG", math::SolveMatrixFreeCG<double>(op, test.m_Rhs, solution, mathOptions),
        shouldConvergeCG);
    solution.assign(test.m_Initial.begin(), test.m_Initial.end());
    isValid &= checkMath("Math PCG", math::SolveMatrixFreePCG<double>(op, test.m_Rhs, solution, *jacobi, mathOptions),
        true);

    const bool isZeroRhs = std::ranges::all_of(test.m_Rhs, [](double value) { return value == 0.0; });
    const physics::LinearSolveOptions physicsOptions{test.m_MaxIterations, isZeroRhs ? 0.0 : Tolerance,
        isZeroRhs ? Tolerance : 0.0};
    physics::LinearWorkspace workspace;
    auto checkPhysics = [&](const char* pName, const physics::LinearSolveResult& result, bool shouldConverge)
    {
        using Status = physics::LinearStatus;
        const Status expected = shouldConverge ? Status::Converged : Status::IterationLimit;
        const char* pStatus = result.m_Status == Status::Converged ? "Converged" :
            result.m_Status == Status::IterationLimit ? "IterationLimit" : "Unexpected";
        return CheckComparison(fixture, test, pName, pStatus, result.m_Status == expected, result.m_Iterations,
            solution, shouldConverge, result.m_ResidualNorm);
    };
    using Method = physics::LinearMethod;
    solution.assign(test.m_Initial.begin(), test.m_Initial.end());
    isValid &= checkPhysics("Physics CG", physics::SolveStatic<Method::ConjugateGradient>(
        op, test.m_Rhs, solution, physicsOptions, workspace), shouldConvergeCG);
    solution.assign(test.m_Initial.begin(), test.m_Initial.end());
    isValid &= checkPhysics("Physics PCG", physics::SolveStatic<Method::JacobiPreconditionedCG>(
        op, test.m_Rhs, solution, physicsOptions, workspace), true);
    if (shouldCompareJacobi)
    {
        solution.assign(test.m_Initial.begin(), test.m_Initial.end());
        isValid &= checkPhysics("Physics Jacobi (reference)", physics::SolveStatic<Method::Jacobi>(
            op, test.m_Rhs, solution, physicsOptions, workspace), true);
    }
    return isValid;
}

bool RunComparisons(std::span<const LinearSolverFixture> fixtures)
{
    // 条件数に対する保守的な上界。Poisson は各軸の固有値、Gram は ||B||_F² と shift から見積もります。
    constexpr std::array conditionBounds{1.0, 4.0, 3.0, 33.0, 10.0, 11.0, 300.0};
    std::puts("fixture | initial | solver | status | iterations | true L2 | relative residual | solution error | finite");
    bool isValid = true;
    for (std::size_t index = 0; index < fixtures.size(); ++index)
    {
        const auto& fixture = fixtures[index];
        const double errorTolerance = ResidualMargin * conditionBounds[index] * Tolerance;
        isValid &= CompareSolvers(fixture, {"zero", fixture.m_Rhs, fixture.m_ZeroInitial, fixture.m_Exact,
            errorTolerance}, index == 1);
        isValid &= CompareSolvers(fixture, {"nonzero", fixture.m_Rhs, fixture.m_NonzeroInitial, fixture.m_Exact,
            errorTolerance});
        isValid &= CompareSolvers(fixture, {"exact", fixture.m_Rhs, fixture.m_Exact, fixture.m_Exact,
            errorTolerance});
        // 最小固有値は全7ケースで 0.1 より大きいので、零解の誤差を絶対ノルムで評価できます。
        isValid &= CompareSolvers(fixture, {"nonzero / zero RHS", fixture.m_ZeroInitial,
            fixture.m_NonzeroInitial, fixture.m_ZeroInitial, ResidualMargin * 10.0 * Tolerance});
    }

    // 条件数 1e8 の対角系。予算1回では CG の残差は閾値を超え、同じ対角を使う PCG は収束します。
    const LinearSolverFixture illConditioned{"ill-conditioned diagonal", {1, 0, 0, 0, 1e4, 0, 0, 0, 1e8},
        {1, 1e4, 1e8}, {1, 1, 1}, {0, 0, 0}, {}};
    isValid &= CompareSolvers(illConditioned, {"zero / one iteration", illConditioned.m_Rhs,
        illConditioned.m_ZeroInitial, illConditioned.m_Exact, 1e-12, 1, true});
    return isValid;
}
using MathStatus = math::MatrixFreeStatus;
using PhysicsStatus = physics::LinearStatus;
constexpr double Unavailable = std::numeric_limits<double>::quiet_NaN();
constexpr double Infinite = std::numeric_limits<double>::infinity();

struct ContractOperator
{
    std::span<const double> m_Diagonal;
    bool m_IsSPD = true;
    std::size_t m_FailApplyAt = 0;
    bool m_ReturnNaN = false;
    bool m_FailDiagonal = false;
    mutable std::size_t m_ApplyCalls = 0;

    std::size_t GetSize() const { return m_Diagonal.size(); }
    bool IsSymmetricPositiveDefinite() const { return m_IsSPD; }

    bool GetDiagonal(std::span<double> output) const
    {
        std::ranges::copy(m_Diagonal, output.begin());
        return m_FailDiagonal == false;
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        ++m_ApplyCalls;
        if (m_ApplyCalls == m_FailApplyAt)
        {
            // 作業バッファが部分的に更新されても、呼び出し元の解には漏らさないことを確認します。
            std::ranges::fill(output, Unavailable);
            return m_ReturnNaN;
        }
        for (std::size_t i = 0; i < input.size(); ++i)
        {
            output[i] = m_Diagonal[i] * input[i];
        }
        return true;
    }
};

template<typename TStatus>
struct ExpectedContract
{
    TStatus m_Status;
    std::size_t m_Iterations;
    double m_Residual;
    std::size_t m_ApplyCalls;
};

bool ContractCheck(bool isValid, const char* pCase, const char* pInvariant)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "CSV02 %s: %s\n", pCase, pInvariant);
    }
    return isValid;
}

bool SameInput(std::span<const double> actual, std::span<const double> expected)
{
    return std::ranges::equal(actual, expected, [](double left, double right)
    {
        return std::bit_cast<std::uint64_t>(left) == std::bit_cast<std::uint64_t>(right);
    });
}

template<typename TResult, typename TStatus>
bool CheckContractResult(const char* pCase, const TResult& actual, double residual,
    const ExpectedContract<TStatus>& expected, const ContractOperator& op)
{
    bool isValid = ContractCheck(actual.m_Status == expected.m_Status, pCase, "status");
    isValid &= ContractCheck(actual.m_Iterations == expected.m_Iterations, pCase, "completed iterations");
    isValid &= ContractCheck(op.m_ApplyCalls == expected.m_ApplyCalls, pCase, "Apply calls");
    const bool isResidualExpected = std::isnan(expected.m_Residual) ? std::isnan(residual) :
        residual == expected.m_Residual || std::abs(residual - expected.m_Residual) <= 1e-14;
    isValid &= ContractCheck(isResidualExpected, pCase, "residual value / availability");
    return isValid;
}

struct CGContractCase
{
    const char* m_pName;
    ContractOperator m_Operator;
    std::span<const double> m_Rhs;
    std::span<const double> m_Initial;
    ExpectedContract<MathStatus> m_Math;
    ExpectedContract<PhysicsStatus> m_Physics;
    std::span<const double> m_MathSolution;
    std::span<const double> m_PhysicsSolution;
    math::IterativeSolveOptions<double> m_MathOptions{};
    physics::LinearSolveOptions m_PhysicsOptions{};
    std::size_t m_PhysicsFailApplyAt = 0;
};

bool CheckCGContract(const CGContractCase& test)
{
    auto rhs = std::vector<double>(test.m_Rhs.begin(), test.m_Rhs.end());
    auto solution = std::vector<double>(test.m_Initial.begin(), test.m_Initial.end());
    auto op = test.m_Operator;
    const auto mathResult = math::SolveMatrixFreeCG<double>(op, rhs, solution, test.m_MathOptions);
    bool isValid = CheckContractResult(test.m_pName, mathResult, mathResult.m_RelativeResidual, test.m_Math, op);
    isValid &= ContractCheck(SameInput(rhs, test.m_Rhs), test.m_pName, "Math RHS changed");
    // NaN 入力も含めてビット列で比較し、失敗時に解を書き換えていないことを検査します。
    isValid &= ContractCheck(SameInput(solution, test.m_MathSolution), test.m_pName, "Math solution");

    rhs.assign(test.m_Rhs.begin(), test.m_Rhs.end());
    solution.assign(test.m_Initial.begin(), test.m_Initial.end());
    op = test.m_Operator;
    if (test.m_PhysicsFailApplyAt != 0)
    {
        op.m_FailApplyAt = test.m_PhysicsFailApplyAt;
    }
    physics::LinearWorkspace workspace;
    const auto physicsResult = physics::SolveStatic<physics::LinearMethod::ConjugateGradient>(
        op, rhs, solution, test.m_PhysicsOptions, workspace);
    isValid &= CheckContractResult(test.m_pName, physicsResult, physicsResult.m_ResidualNorm, test.m_Physics, op);
    isValid &= ContractCheck(SameInput(rhs, test.m_Rhs), test.m_pName, "Physics RHS changed");
    isValid &= ContractCheck(SameInput(solution, test.m_PhysicsSolution), test.m_pName, "Physics solution");
    return isValid;
}

bool RunCGContracts()
{
    constexpr std::array<double, 0> empty{};
    constexpr std::array zero{0.0};
    constexpr std::array one{1.0};
    constexpr std::array two{2.0};
    constexpr std::array negative{-1.0};
    constexpr std::array nan{Unavailable};
    constexpr std::array inf{Infinite};
    constexpr std::array nontrivial{1.0, 2.0};
    constexpr std::array rhs{1.0, 1.0};
    constexpr std::array start{0.0, 0.0};
    constexpr std::array first{2.0 / 3.0, 2.0 / 3.0};
    constexpr ExpectedContract<MathStatus> mathInvalid{MathStatus::InvalidInput, 0, Infinite, 0};
    constexpr ExpectedContract<PhysicsStatus> physicsInvalid{PhysicsStatus::InvalidInput, 0, 0.0, 0};
    const double firstResidual = std::hypot(1.0 - first[0], 1.0 - 2.0 * first[1]);
    const std::array cases{
        CGContractCase{"empty", {empty}, empty, empty, {MathStatus::Converged, 0, 0.0, 1}, physicsInvalid,
            empty, empty},
        CGContractCase{"RHS size", {one}, empty, zero, mathInvalid, physicsInvalid, zero, zero},
        CGContractCase{"solution size", {one}, one, empty, mathInvalid, physicsInvalid, empty, empty},
        CGContractCase{"NaN RHS", {one}, nan, zero, mathInvalid, physicsInvalid, zero, zero},
        CGContractCase{"Inf RHS", {one}, inf, zero, mathInvalid, physicsInvalid, zero, zero},
        CGContractCase{"NaN initial", {one}, one, nan, mathInvalid, physicsInvalid, nan, nan},
        CGContractCase{"Inf initial", {one}, one, inf, mathInvalid, physicsInvalid, inf, inf},
        CGContractCase{"negative tolerance", {one}, one, zero, mathInvalid, physicsInvalid, zero, zero,
            {-1.0, 1}, {1, Tolerance, -1.0}},
        CGContractCase{"nonfinite tolerance", {one}, one, zero, mathInvalid, physicsInvalid, zero, zero,
            {Unavailable, 1}, {1, Infinite, 0.0}},
        CGContractCase{"zero tolerance", {one}, one, zero, mathInvalid, {PhysicsStatus::Converged, 1, 0.0, 3},
            zero, one, {0.0, 1}, {1, 0.0, 0.0}},
        CGContractCase{"relative tolerance >= 1", {one}, one, zero, {MathStatus::Converged, 0, 1.0, 1},
            physicsInvalid, zero, zero, {1.0, 1}, {1, 1.0, 0.0}},
        CGContractCase{"zero RHS", {two}, zero, one, {MathStatus::Converged, 1, 0.0, 3},
            {PhysicsStatus::Converged, 1, 0.0, 3}, zero, zero, {Tolerance, 1}, {1, 0.0, Tolerance}},
        CGContractCase{"initial convergence", {two}, two, one, {MathStatus::Converged, 0, 0.0, 1},
            {PhysicsStatus::Converged, 0, 0.0, 1}, one, one},
        CGContractCase{"zero iteration budget", {two}, two, zero, {MathStatus::IterationLimit, 0, 1.0, 2},
            {PhysicsStatus::IterationLimit, 0, 2.0, 1}, zero, zero, {Tolerance, 0}, {0, Tolerance, 0.0}},
        CGContractCase{"non SPD declared", {negative, false}, one, zero, {MathStatus::Breakdown, 0, 1.0, 3},
            {PhysicsStatus::RequiresPositiveDefinite, 0, Unavailable, 0}, zero, zero},
        CGContractCase{"negative curvature despite declaration", {negative}, one, zero,
            {MathStatus::Breakdown, 0, 1.0, 3}, {PhysicsStatus::Breakdown, 0, 1.0, 2}, zero, zero},
        CGContractCase{"initial Apply false", {one, true, 1}, one, zero,
            {MathStatus::OperatorFailure, 0, Infinite, 1}, {PhysicsStatus::Breakdown, 0, Unavailable, 1}, zero, zero},
        CGContractCase{"direction Apply NaN", {one, true, 2, true}, one, zero,
            {MathStatus::OperatorFailure, 0, Infinite, 2}, {PhysicsStatus::Breakdown, 0, 1.0, 2}, zero, zero},
        CGContractCase{"direction Apply false", {one, true, 2}, one, zero,
            {MathStatus::OperatorFailure, 0, Infinite, 2}, {PhysicsStatus::Breakdown, 0, 1.0, 2}, zero, zero},
        CGContractCase{"convergence recheck / candidate Apply false", {one, true, 3}, one, zero,
            {MathStatus::OperatorFailure, 1, Infinite, 3}, {PhysicsStatus::Breakdown, 0, 1.0, 3}, one, zero},
        CGContractCase{"budget exit recheck / candidate Apply false", {nontrivial, true, 3}, rhs, start,
            {MathStatus::OperatorFailure, 1, Infinite, 3}, {PhysicsStatus::Breakdown, 0, std::sqrt(2.0), 3},
            first, start, {Tolerance, 1}, {1, Tolerance, 0.0}},
        // Physics は候補解の真残差で Apply を1回挟むため、第2探索方向の呼び出しが1回遅れます。
        CGContractCase{"direction Apply false after published iterate", {nontrivial, true, 3}, rhs, start,
            {MathStatus::OperatorFailure, 1, Infinite, 3}, {PhysicsStatus::Breakdown, 1, firstResidual, 4},
            first, first, {}, {}, 4}
    };
    bool isValid = true;
    for (const auto& test : cases)
    {
        isValid &= CheckCGContract(test);
    }
    std::printf("CSV02 CG paired cases: %zu\n", cases.size());
    return isValid;
}

bool RunAliasContracts()
{
    constexpr std::array diagonal{1.0, 2.0};
    constexpr std::array original{1.0, 2.0, 3.0};
    bool isValid = true;
    for (const std::size_t offset : {0u, 1u})
    {
        for (const bool isRhsFirst : {true, false})
        {
            if (offset == 0 && isRhsFirst == false)
            {
                continue;
            }
            const char* pCase = offset == 0 ? "exact alias" :
                isRhsFirst ? "partial alias RHS first" : "partial alias solution first";
            auto values = original;
            const auto buffer = std::span(values);
            const auto rhs = buffer.subspan(isRhsFirst ? 0 : offset, 2);
            const auto solution = buffer.subspan(isRhsFirst ? offset : 0, 2);
            const ContractOperator op{diagonal};
            const auto mathResult = math::SolveMatrixFreeCG<double>(op, rhs, solution);
            isValid &= CheckContractResult(pCase, mathResult, mathResult.m_RelativeResidual,
                ExpectedContract<MathStatus>{MathStatus::InvalidInput, 0, Infinite, 0}, op);
            isValid &= ContractCheck(SameInput(values, original), pCase, "Math aliased buffer changed");
            values = original;
            physics::LinearWorkspace workspace;
            const auto physicsResult = physics::SolveStatic<physics::LinearMethod::ConjugateGradient>(
                op, rhs, solution, {}, workspace);
            isValid &= CheckContractResult(pCase, physicsResult, physicsResult.m_ResidualNorm,
                ExpectedContract<PhysicsStatus>{PhysicsStatus::InvalidInput, 0, 0.0, 0}, op);
            isValid &= ContractCheck(SameInput(values, original), pCase, "Physics aliased buffer changed");
        }
    }
    return isValid;
}

bool RunPreconditionerContracts()
{
    constexpr std::array one{1.0};
    constexpr std::array zero{0.0};
    bool isValid = true;
    for (const double entry : {0.0, -1.0, Unavailable, Infinite})
    {
        const std::array diagonal{entry};
        isValid &= ContractCheck(math::MatrixFreeJacobi<double>::FromDiagonal(diagonal).has_value() == false,
            "bad diagonal", "Math Jacobi rejects construction");
        const ContractOperator op{diagonal};
        physics::LinearWorkspace workspace;
        auto rhs = one;
        auto solution = zero;
        const auto physicsResult = physics::SolveStatic<physics::LinearMethod::JacobiPreconditionedCG>(
            op, rhs, solution, {}, workspace);
        isValid &= CheckContractResult("bad diagonal", physicsResult, physicsResult.m_ResidualNorm,
            ExpectedContract<PhysicsStatus>{PhysicsStatus::Breakdown, 0, Unavailable, 0}, op);
        isValid &= ContractCheck(SameInput(rhs, one) && SameInput(solution, zero), "bad diagonal", "Physics buffers");
    }

    const ContractOperator noDiagonal{one, true, 0, false, true};
    physics::LinearWorkspace workspace;
    auto rhs = one;
    auto solution = zero;
    const auto noDiagonalResult = physics::SolveStatic<physics::LinearMethod::JacobiPreconditionedCG>(
        noDiagonal, rhs, solution, {}, workspace);
    isValid &= CheckContractResult("GetDiagonal false", noDiagonalResult, noDiagonalResult.m_ResidualNorm,
        ExpectedContract<PhysicsStatus>{PhysicsStatus::Breakdown, 0, Unavailable, 0}, noDiagonal);
    isValid &= ContractCheck(SameInput(rhs, one) && SameInput(solution, zero), "GetDiagonal false", "Physics buffers");

    // 最終の真残差再測定が失敗すると、先に発生した前処理失敗は OperatorFailure で上書きされます。
    for (const bool shouldFailRemeasurement : {false, true})
    {
        for (const bool shouldReturnNaN : {false, true})
        {
            const ContractOperator op{one, true, shouldFailRemeasurement ? 2u : 0u};
            std::size_t calls = 0;
            const auto preconditioner = [&](std::span<const double>, std::span<double> output)
            {
                ++calls;
                output[0] = Unavailable;
                return shouldReturnNaN;
            };
            rhs = one;
            solution = zero;
            const auto result = math::SolveMatrixFreePCG<double>(op, rhs, solution, preconditioner);
            const char* pCase = shouldFailRemeasurement ? "preconditioner then remeasurement failure" :
                "preconditioner failure with valid remeasurement";
            const auto status = shouldFailRemeasurement ? MathStatus::OperatorFailure : MathStatus::PreconditionerFailure;
            isValid &= CheckContractResult(pCase, result, result.m_RelativeResidual,
                ExpectedContract<MathStatus>{status, 0, shouldFailRemeasurement ? Infinite : 1.0, 2}, op);
            isValid &= ContractCheck(calls == 1, pCase, "preconditioner calls");
            isValid &= ContractCheck(SameInput(rhs, one) && SameInput(solution, zero), pCase, "Math buffers");
        }
    }

    constexpr std::array diagonal{1.0, 2.0};
    constexpr std::array input{1.0, 1.0};
    constexpr std::array first{2.0 / 3.0, 2.0 / 3.0};
    constexpr std::size_t failAt = 2;
    const ContractOperator op{diagonal};
    std::size_t calls = 0;
    const auto preconditioner = [&](std::span<const double> residual, std::span<double> output)
    {
        ++calls;
        if (calls == failAt)
        {
            output[0] = Unavailable;
            return false;
        }
        std::ranges::copy(residual, output.begin());
        return true;
    };
    auto secondRhs = input;
    std::array<double, 2> iterate{};
    const auto secondFailure = math::SolveMatrixFreePCG<double>(op, secondRhs, iterate, preconditioner);
    isValid &= CheckContractResult("second preconditioner call fails", secondFailure, secondFailure.m_RelativeResidual,
        ExpectedContract<MathStatus>{MathStatus::PreconditionerFailure, 1, 1.0 / 3.0, 3}, op);
    isValid &= ContractCheck(calls == failAt, "second preconditioner call fails", "preconditioner calls");
    isValid &= ContractCheck(SameInput(secondRhs, input) && SameInput(iterate, first),
        "second preconditioner call fails", "Math keeps first finite iterate");
    return isValid;
}
} // namespace

int main()
{
    const auto fixtures = Raven::tests::MakeLinearSolverFixtures();
    constexpr std::array<std::size_t, 7> expectedSizes{1, 4, 3, 8, 12, 36, 6};
    if (fixtures.size() != expectedSizes.size())
    {
        std::fprintf(stderr, "Unexpected number of SPD fixtures\n");
        return 1;
    }

    bool isValid = true;
    for (std::size_t index = 0; index < fixtures.size(); ++index)
    {
        const LinearSolverFixture& fixture = fixtures[index];
        const LinearSolverFixtureOperator op(fixture);
        const std::size_t size = expectedSizes[index];
        if (Check(op.GetSize() == size && fixture.m_Matrix.size() == size * size &&
                  fixture.m_Rhs.size() == size && fixture.m_ZeroInitial.size() == size &&
                  fixture.m_NonzeroInitial.size() == size, fixture, "fixture dimensions") == false)
        {
            return 1;
        }
        std::vector<double> output(size);
        std::vector<double> diagonal(size);
        isValid &= Check(op.IsSymmetricPositiveDefinite(), fixture, "SPD declaration");
        isValid &= Check(op.Apply(fixture.m_Exact, output) && output == fixture.m_Rhs,
                         fixture, "operator reproduces independently generated RHS");
        isValid &= Check(op.GetDiagonal(diagonal), fixture, "operator supplies diagonal");
        for (std::size_t i = 0; i < size; ++i)
        {
            isValid &= Check(diagonal[i] == fixture.m_Matrix[i * (size + 1)] && diagonal[i] > 0.0,
                             fixture, "positive diagonal matches matrix");
        }
        isValid &= Check(op.Apply(fixture.m_ZeroInitial, output) &&
                         std::ranges::all_of(output, [](double value) { return value == 0.0; }),
                         fixture, "zero initial iterate");
        isValid &= Check(std::ranges::all_of(fixture.m_NonzeroInitial, [](double value) { return value == 0.25; }),
                         fixture, "nonzero initial iterate");
        isValid &= CheckDenseReference(fixture);
    }
    // x 方向の行末と次の行頭、および 3D の層末と次の層頭を結ばないことを確認します。
    const LinearSolverFixture& poisson2D = fixtures[4];
    const LinearSolverFixture& poisson3D = fixtures[5];
    isValid &= Check(poisson2D.m_Matrix[3 * 12 + 4] == 0.0 &&
                     poisson2D.m_Matrix[4] == -1.0 && poisson2D.m_Matrix[0] == 4.0,
                     poisson2D, "2D Dirichlet stencil");
    isValid &= Check(poisson3D.m_Matrix[11 * 36 + 12] == 0.0 &&
                     poisson3D.m_Matrix[12] == -1.0 && poisson3D.m_Matrix[0] == 6.0,
                     poisson3D, "3D Dirichlet stencil");
    if (isValid == false)
    {
        return 1;
    }
    std::printf("Linear solver CSV00: %zu SPD fixtures verified.\n", fixtures.size());
    isValid = RunComparisons(fixtures);
    isValid &= RunCGContracts();
    isValid &= RunAliasContracts();
    isValid &= RunPreconditionerContracts();
    if (isValid)
    {
        std::puts("CSV02: abnormal input and failure contracts verified.");
    }
    return isValid ? 0 : 1;
}
