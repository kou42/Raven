// Advanced Numerical ロードマップ AC03（matrix-free MINRES）のテストです。
// ビルド: Math はヘッダー（.h + .inl）のみのため、このファイル単体でコンパイルします。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
// 閾値は実装前に固定し、失敗を隠すために緩めません。
#include "AdvancedCandidatesTestSupport.h"
#include "Raven/Math/Numerical/LinearAlgebra/IncompleteFactorization.h"
#include "Raven/Math/Numerical/LinearAlgebra/MinresSolver.h"
#include "Raven/Math/Numerical/Nonlinear/Constraint.h"
#include <cstdlib>
#include <new>
using namespace Raven::math;
using namespace Raven::math::testing;

namespace
{
std::size_t g_AllocationCount = 0;
void TestIntegrationIndefinite()
{
    auto op = MakeDense<double>(3);
    op.m_Values = {2, 0, 0, 0, -3, 0, 0, 0, 4};
    const std::vector<double> rhs = {2, -6, 12};
    const std::vector<double> expected = {1, 2, 3};
    std::vector<double> solution(3, 0);
    Raven::math::MinresWorkspace<double> workspace;
    const auto result = Raven::math::SolveMatrixFreeMINRES<double>(op, rhs, solution, workspace, MakeOptions(1e-10));
    Check(result.m_Status == Raven::math::MatrixFreeStatus::Converged &&
        TrueRelativeResidual(op, rhs, solution) <= 1e-10 &&
        MaxDifference(solution, expected) <= 1e-9, "EI202 manufactured indefinite system");
}

// 固有値を指定した対称行列 A = Q·diag(λ)·Q（Q = I − 2uuᵀ/‖u‖² は対称直交の Householder 鏡映）です。
// 固有値の絶対値を [1, 10] に置くことで条件数を 10 以下にし、不定値でも LU 参照と精度よく比べられるようにします。
// 丸めで生じる非対称を (A + Aᵀ)/2 で除きます。
template<class T>
DenseOperator<T> MakeSymmetricWithEigenvalues(const std::vector<double>& eigenvalues, std::uint32_t seed)
{
    const std::size_t size = eigenvalues.size();
    const auto direction = MakeRandomVector<double>(size, seed);
    double norm = 0.0;
    for (const double value : direction)
    {
        norm += value * value;
    }
    std::vector<double> reflection(size * size);
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            reflection[row * size + column] = (row == column ? 1.0 : 0.0) - 2.0 * direction[row] * direction[column] / norm;
        }
    }
    std::vector<double> full(size * size, 0.0);
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            double sum = 0.0;
            for (std::size_t k = 0; k < size; ++k)
            {
                sum += reflection[row * size + k] * eigenvalues[k] * reflection[k * size + column];
            }
            full[row * size + column] = sum;
        }
    }
    DenseOperator<T> op = MakeDense<T>(size);
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            op.At(row, column) = T(0.5 * (full[row * size + column] + full[column * size + row]));
        }
    }
    return op;
}

// 符号が交互で絶対値が [1, 10] の固有値です（正 ⌈n/2⌉ 個、負 ⌊n/2⌋ 個の不定値）。
std::vector<double> MakeIndefiniteEigenvalues(std::size_t size, std::uint32_t seed)
{
    std::mt19937 engine(seed);
    std::uniform_real_distribution<double> distribution(1.0, 10.0);
    std::vector<double> eigenvalues(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        eigenvalues[i] = (i % 2 == 0 ? 1.0 : -1.0) * distribution(engine);
    }
    return eigenvalues;
}

template<std::size_t N>
void TestIndefiniteAgainstLU()
{
    // 相対真残差 1e-12、LU 参照との差 1e-9。
    std::size_t mismatch = 0;
    std::size_t notConverged = 0;
    for (std::uint32_t seed = 1; seed <= 20; ++seed)
    {
        const auto op = MakeSymmetricWithEigenvalues<double>(MakeIndefiniteEigenvalues(N, seed), seed + 100);
        const auto rhs = MakeRandomVector<double>(N, seed + 1000);
        const auto reference = SolveReference<N>(op, rhs);
        std::vector<double> solution(N, 0.0);
        MinresWorkspace<double> workspace;
        const auto result = SolveMatrixFreeMINRES<double>(op, rhs, solution, workspace, MakeOptions(1e-12));
        if (result.m_Status != MatrixFreeStatus::Converged || result.m_RelativeResidual > 1e-12 ||
            TrueRelativeResidual(op, rhs, solution) > 1e-12)
        {
            ++notConverged;
        }
        if (reference.has_value() == false || MaxDifference(solution, *reference) > 1e-9)
        {
            ++mismatch;
        }
    }
    Check(notConverged == 0, "indefinite: converged with true residual <= tolerance");
    Check(mismatch == 0, "indefinite: matches LU reference");
}

void TestResidualIsMonotone()
{
    // MINRES は k 反復後の残差 ‖b − A·x_k‖ を Krylov 空間上で最小化するため、x₀ = 0 からの真残差は k について単調非増加です。
    // 反復上限を 1..n と変えて同じ問題を解き、真残差が増えないこと（丸めの余裕 1e-12 の相対）を確かめます。
    constexpr std::size_t size = 12;
    const auto op = MakeSymmetricWithEigenvalues<double>(MakeIndefiniteEigenvalues(size, 7), 8);
    const auto rhs = MakeRandomVector<double>(size, 9);
    MinresWorkspace<double> workspace;
    double previous = 1.0;
    std::size_t violations = 0;
    for (std::size_t limit = 1; limit <= size; ++limit)
    {
        std::vector<double> solution(size, 0.0);
        const auto result = SolveMatrixFreeMINRES<double>(op, rhs, solution, workspace, MakeOptions(1e-14, limit));
        const double residual = TrueRelativeResidual(op, rhs, solution);
        if (residual > previous * (1.0 + 1e-12) || std::abs(result.m_RelativeResidual - residual) > 1e-14)
        {
            ++violations;
        }
        previous = residual;
    }
    Check(violations == 0, "monotone: true residual is nonincreasing over iteration limits");
}

void TestSymmetricPositiveDefiniteMatchesCG()
{
    // SPD では MINRES と既存 MatrixFree CG が同じ解に収束します。
    constexpr std::size_t size = 10;
    std::vector<double> eigenvalues(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        eigenvalues[i] = 1.0 + double(i);
    }
    const auto op = MakeSymmetricWithEigenvalues<double>(eigenvalues, 5);
    const auto rhs = MakeRandomVector<double>(size, 6);
    std::vector<double> minres(size, 0.0);
    std::vector<double> cg(size, 0.0);
    MinresWorkspace<double> workspace;
    const auto minresResult = SolveMatrixFreeMINRES<double>(op, rhs, minres, workspace, MakeOptions(1e-13));
    const auto cgResult = SolveMatrixFreeCG<double>(op, rhs, cg, MakeOptions(1e-13));
    Check(minresResult.m_Status == MatrixFreeStatus::Converged && cgResult.m_Status == MatrixFreeStatus::Converged, "SPD: both converged");
    Check(MaxDifference(minres, cg) <= 1e-10, "SPD: MINRES matches CG");
}

void TestKktAgainstExistingSolver()
{
    // 等式拘束付き二次計画の KKT 系 [H Aᵀ; A 0]·[x; λ] = [−g; b] を、既存 SolveKKTSystem（固定次元の部分ピボット LU）と比べます。
    // H は SPD、A は行フルランクなので KKT 行列は正則な対称不定値です。差 1e-9。
    constexpr std::size_t n = 6;
    constexpr std::size_t m = 2;
    DenseMatrix<double, n> hessian{};
    DenseMatrixRect<double, m, n> constraint{};
    DenseVector<double, n> gradient{};
    DenseVector<double, m> value{};
    const auto random = MakeRandomVector<double>(n * n + m * n + n + m, 31);
    std::size_t cursor = 0;
    for (std::size_t row = 0; row < n; ++row)
    {
        for (std::size_t column = 0; column < n; ++column)
        {
            hessian[row][column] = row == column ? 4.0 : 0.0;
        }
    }
    for (std::size_t row = 0; row < n; ++row)
    {
        for (std::size_t column = row + 1; column < n; ++column)
        {
            hessian[row][column] = 0.5 * random[cursor];
            hessian[column][row] = hessian[row][column];
            ++cursor;
        }
    }
    for (std::size_t row = 0; row < m; ++row)
    {
        for (std::size_t column = 0; column < n; ++column)
        {
            constraint[row][column] = random[cursor] + (row == column ? 2.0 : 0.0);
            ++cursor;
        }
        value[row] = random[cursor];
        ++cursor;
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        gradient[i] = random[cursor];
        ++cursor;
    }
    const auto reference = SolveKKTSystem(hessian, gradient, constraint, value);
    const auto kkt = BuildKKTMatrix(hessian, constraint);
    auto op = MakeDense<double>(n + m);
    for (std::size_t row = 0; row < n + m; ++row)
    {
        for (std::size_t column = 0; column < n + m; ++column)
        {
            op.At(row, column) = kkt[row][column];
        }
    }
    std::vector<double> rhs(n + m);
    for (std::size_t i = 0; i < n; ++i)
    {
        rhs[i] = -gradient[i];
    }
    for (std::size_t i = 0; i < m; ++i)
    {
        rhs[n + i] = value[i];
    }
    std::vector<double> solution(n + m, 0.0);
    MinresWorkspace<double> workspace;
    const auto result = SolveMatrixFreeMINRES<double>(op, rhs, solution, workspace, MakeOptions(1e-13));
    Check(reference.has_value() == true && result.m_Status == MatrixFreeStatus::Converged, "KKT: converged");
    double difference = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        difference = std::max(difference, std::abs(solution[i] - reference->m_Solution[i]));
    }
    for (std::size_t i = 0; i < m; ++i)
    {
        difference = std::max(difference, std::abs(solution[n + i] - reference->m_Multipliers[i]));
    }
    Check(difference <= 1e-9, "KKT: matches SolveKKTSystem (x and lambda)");
    // 既存の SPD 経路（CG）は不定値を前提外とし、この系では収束しません（Breakdown または上限）。
    std::vector<double> cg(n + m, 0.0);
    const auto cgResult = SolveMatrixFreeCG<double>(op, rhs, cg, MakeOptions(1e-13));
    Check(cgResult.m_Status != MatrixFreeStatus::Converged, "KKT: CG does not converge on the indefinite system");
}

void TestPreconditioned()
{
    // 行ごとに尺度の異なる対称不定値 D·S·D（S は条件数 10 以下、D は 1〜100 の対角）では、
    // SPD の対角前処理 M = |diag| で反復が減ります。
    constexpr std::size_t size = 16;
    const auto inner = MakeSymmetricWithEigenvalues<double>(MakeIndefiniteEigenvalues(size, 40), 41);
    auto op = MakeDense<double>(size);
    std::vector<double> scaleFactor(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        scaleFactor[i] = std::pow(100.0, double(i) / double(size - 1));
    }
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            op.At(row, column) = scaleFactor[row] * inner.At(row, column) * scaleFactor[column];
        }
    }
    const auto rhs = MakeRandomVector<double>(size, 42);
    std::vector<double> diagonal(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        diagonal[i] = scaleFactor[i] * scaleFactor[i];
    }
    const auto jacobi = MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    std::vector<double> plain(size, 0.0);
    std::vector<double> conditioned(size, 0.0);
    MinresWorkspace<double> workspace;
    const auto plainResult = SolveMatrixFreeMINRES<double>(op, rhs, plain, workspace, MakeOptions(1e-11));
    const auto conditionedResult = SolveMatrixFreePreconditionedMINRES<double>(op, rhs, conditioned, *jacobi, workspace, MakeOptions(1e-11));
    Check(conditionedResult.m_Status == MatrixFreeStatus::Converged && TrueRelativeResidual(op, rhs, conditioned) <= 1e-11, "SPD diagonal: converged");
    Check(plainResult.m_Status != MatrixFreeStatus::Converged || conditionedResult.m_Iterations < plainResult.m_Iterations, "SPD diagonal: fewer iterations");
    const auto reference = SolveReference<size>(op, rhs);
    // 前進誤差の上限は κ(A)·（相対残差）で、κ(D·S·D) ≤ κ(S)·κ(D)² ≤ 10·100² = 1e5、残差 1e-11 から相対 1e-6 です。
    // 余裕 10 倍の相対 1e-5（解の最大絶対値に対する比）で LU 参照と比べます。
    double referenceMaximum = 0.0;
    for (const double value : *reference)
    {
        referenceMaximum = std::max(referenceMaximum, std::abs(value));
    }
    Check(MaxDifference(conditioned, *reference) <= 1e-5 * referenceMaximum, "SPD diagonal: matches LU reference within condition bound");

    // IC(0)（AC02）は SPD なので MINRES の前処理に使えます。SPD 三重対角では完全 Cholesky となり 1 反復です。
    const auto problem = MakeUpwindTridiagonal(50, 1.0, 0.0);
    const auto ic = IncompleteCholesky0<double>::FromMatrix(*problem.m_Matrix);
    const auto tridiagonalRhs = MakeRandomVector<double>(50, 43);
    std::vector<double> solution(50, 0.0);
    const auto icResult = SolveMatrixFreePreconditionedMINRES<double>(*problem.m_Matrix, tridiagonalRhs, solution, *ic, workspace, MakeOptions(1e-12));
    Check(icResult.m_Status == MatrixFreeStatus::Converged && icResult.m_Iterations == 1, "IC(0): one step");
    Check(MaxDifference(solution, SolveThomas(problem, tridiagonalRhs)) <= 1e-12, "IC(0): matches Thomas reference");
}

void TestNonPositivePreconditioner()
{
    // 負の値を返す前処理（M が正定値でない）は Breakdown で、初期値のまま初期残差を報告します。
    constexpr std::size_t size = 6;
    const auto op = MakeSymmetricWithEigenvalues<double>(MakeIndefiniteEigenvalues(size, 50), 51);
    const auto rhs = MakeRandomVector<double>(size, 52);
    const auto negative = [](std::span<const double> input, std::span<double> output)
    {
        for (std::size_t i = 0; i < input.size(); ++i)
        {
            output[i] = -input[i];
        }
        return true;
    };
    std::vector<double> solution(size, 0.0);
    MinresWorkspace<double> workspace;
    const auto result = SolveMatrixFreePreconditionedMINRES<double>(op, rhs, solution, negative, workspace, MakeOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Breakdown && result.m_Iterations == 0 && result.m_RelativeResidual == 1.0, "negative preconditioner: Breakdown at start");
    // 零を返す前処理（r ≠ 0 で rᵀ·M⁻¹·r = 0）も Breakdown です。
    const auto zero = [](std::span<const double>, std::span<double> output)
    {
        std::ranges::fill(output, 0.0);
        return true;
    };
    const auto zeroResult = SolveMatrixFreePreconditionedMINRES<double>(op, rhs, solution, zero, workspace, MakeOptions(1e-12));
    Check(zeroResult.m_Status == MatrixFreeStatus::Breakdown, "zero preconditioner: Breakdown");
}

void TestHappyBreakdownAndSingular()
{
    // 固有値が 2 と −5 の 2 種類だけの対角行列では、Krylov 空間が 2 次元で不変になり（β = 0）、2 反復で厳密解に達します。
    constexpr std::size_t size = 6;
    auto op = MakeDense<double>(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        op.At(i, i) = i < 3 ? 2.0 : -5.0;
    }
    const std::vector<double> rhs = { 1.0, -2.0, 3.0, 0.5, -1.5, 2.5 };
    std::vector<double> solution(size, 0.0);
    MinresWorkspace<double> workspace;
    const auto result = SolveMatrixFreeMINRES<double>(op, rhs, solution, workspace, MakeOptions(1e-14));
    std::vector<double> expected(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        expected[i] = rhs[i] / (i < 3 ? 2.0 : -5.0);
    }
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 2, "happy breakdown: 2 steps");
    Check(MaxDifference(solution, expected) <= 1e-14, "happy breakdown: exact solution");
    // 零行列: α = β = 0 で γ = 0 となり Breakdown です。
    const auto zero = MakeDense<double>(3);
    const std::vector<double> zeroRhs = { 1.0, 2.0, 3.0 };
    std::vector<double> zeroSolution(3, 0.0);
    const auto zeroResult = SolveMatrixFreeMINRES<double>(zero, zeroRhs, zeroSolution, workspace, MakeOptions(1e-12));
    Check(zeroResult.m_Status == MatrixFreeStatus::Breakdown && zeroResult.m_RelativeResidual == 1.0, "zero matrix: Breakdown");
}

void TestZeroAndInitialSolution()
{
    constexpr std::size_t size = 8;
    const auto op = MakeSymmetricWithEigenvalues<double>(MakeIndefiniteEigenvalues(size, 9), 10);
    MinresWorkspace<double> workspace;
    const std::vector<double> zero(size, 0.0);
    std::vector<double> solution(size, 0.0);
    auto result = SolveMatrixFreeMINRES<double>(op, zero, solution, workspace, MakeOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0 && result.m_RelativeResidual == 0.0, "zero rhs: immediate convergence");
    solution = MakeRandomVector<double>(size, 11);
    result = SolveMatrixFreeMINRES<double>(op, zero, solution, workspace, MakeOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && MaxDifference(solution, zero) <= 1e-11, "zero rhs: nonzero initial converges to zero");
    const auto rhs = MakeRandomVector<double>(size, 12);
    const auto reference = SolveReference<size>(op, rhs);
    solution.assign(reference->begin(), reference->end());
    result = SolveMatrixFreeMINRES<double>(op, rhs, solution, workspace, MakeOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0, "initial solution: no iteration");
    const auto empty = MakeDense<double>(0);
    std::vector<double> none;
    result = SolveMatrixFreeMINRES<double>(empty, std::span<const double>(none), std::span<double>(none), workspace, MakeOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0, "empty system: converged");
}

void TestInvalidInput()
{
    constexpr std::size_t size = 4;
    const auto op = MakeSymmetricWithEigenvalues<double>(MakeIndefiniteEigenvalues(size, 13), 14);
    const auto rhs = MakeRandomVector<double>(size, 15);
    MinresWorkspace<double> workspace;
    std::vector<double> solution(size, 0.0);
    std::vector<double> shortVector(size - 1, 0.0);
    std::size_t invalid = 0;
    const auto expectInvalid = [&](MatrixFreeResult<double> result)
    {
        if (result.m_Status == MatrixFreeStatus::InvalidInput)
        {
            ++invalid;
        }
    };
    expectInvalid(SolveMatrixFreeMINRES<double>(op, std::span<const double>(shortVector), solution, workspace, MakeOptions(1e-12)));
    expectInvalid(SolveMatrixFreeMINRES<double>(op, rhs, std::span<double>(shortVector), workspace, MakeOptions(1e-12)));
    expectInvalid(SolveMatrixFreeMINRES<double>(op, std::span<const double>(solution), std::span<double>(solution), workspace, MakeOptions(1e-12)));
    auto nanRhs = rhs;
    nanRhs[1] = std::numeric_limits<double>::quiet_NaN();
    expectInvalid(SolveMatrixFreeMINRES<double>(op, nanRhs, solution, workspace, MakeOptions(1e-12)));
    auto infSolution = solution;
    infSolution[2] = std::numeric_limits<double>::infinity();
    expectInvalid(SolveMatrixFreeMINRES<double>(op, rhs, infSolution, workspace, MakeOptions(1e-12)));
    expectInvalid(SolveMatrixFreeMINRES<double>(op, rhs, solution, workspace, MakeOptions(0.0)));
    expectInvalid(SolveMatrixFreeMINRES<double>(op, rhs, solution, workspace, MakeOptions(std::numeric_limits<double>::quiet_NaN())));
    Check(invalid == 7, "invalid input: 7 cases return InvalidInput");
}

void TestFailures()
{
    constexpr std::size_t size = 8;
    const auto inner = MakeSymmetricWithEigenvalues<double>(MakeIndefiniteEigenvalues(size, 21), 22);
    const auto rhs = MakeRandomVector<double>(size, 23);
    // 1 回目: 初期残差、2 回目: Lanczos 1 ステップ目、3 回目: 2 ステップ目。OperatorFailure で残差は +Inf です。
    for (const std::size_t failAt : { std::size_t(1), std::size_t(2), std::size_t(3) })
    {
        for (const bool isNaN : { false, true })
        {
            FailingOperator op{ inner, failAt, isNaN };
            std::vector<double> solution(size, 0.0);
            MinresWorkspace<double> workspace;
            const auto result = SolveMatrixFreeMINRES<double>(op, rhs, solution, workspace, MakeOptions(1e-12));
            Check(result.m_Status == MatrixFreeStatus::OperatorFailure && std::isinf(result.m_RelativeResidual), "operator failure: status and residual");
            Check(std::ranges::all_of(solution, [](double value) { return std::isfinite(value); }), "operator failure: finite solution kept");
        }
    }
    // 前処理の 1 回目（初期の M⁻¹·r）と 2 回目（1 ステップ目の M⁻¹·r₂）の失敗は PreconditionerFailure です。
    for (const std::size_t failAt : { std::size_t(1), std::size_t(2) })
    {
        for (const bool isNaN : { false, true })
        {
            std::size_t calls = 0;
            const FailingPreconditioner preconditioner{ failAt, isNaN, &calls };
            std::vector<double> solution(size, 0.0);
            MinresWorkspace<double> workspace;
            const auto result = SolveMatrixFreePreconditionedMINRES<double>(inner, rhs, solution, preconditioner, workspace, MakeOptions(1e-12));
            Check(result.m_Status == MatrixFreeStatus::PreconditionerFailure && result.m_Iterations == 0, "preconditioner failure: status");
            Check(std::abs(result.m_RelativeResidual - TrueRelativeResidual(inner, rhs, solution)) <= 1e-14, "preconditioner failure: true residual of kept iterate");
        }
    }
}

void TestIterationLimit()
{
    constexpr std::size_t size = 16;
    const auto op = MakeSymmetricWithEigenvalues<double>(MakeIndefiniteEigenvalues(size, 30), 31);
    const auto rhs = MakeRandomVector<double>(size, 32);
    std::vector<double> solution(size, 0.0);
    MinresWorkspace<double> workspace;
    const auto result = SolveMatrixFreeMINRES<double>(op, rhs, solution, workspace, MakeOptions(1e-14, 3));
    Check(result.m_Status == MatrixFreeStatus::IterationLimit && result.m_Iterations == 3, "iteration limit: status and count");
    Check(std::abs(result.m_RelativeResidual - TrueRelativeResidual(op, rhs, solution)) <= 1e-14, "iteration limit: reported residual is true residual");
}

void TestFloat()
{
    // float: 相対真残差 1e-5、LU（double）との差 1e-4。
    constexpr std::size_t size = 12;
    const auto op = MakeSymmetricWithEigenvalues<float>(MakeIndefiniteEigenvalues(size, 70), 71);
    const auto rhs = MakeRandomVector<float>(size, 72);
    std::vector<float> solution(size, 0.0F);
    MinresWorkspace<float> workspace;
    const auto result = SolveMatrixFreeMINRES<float>(op, rhs, solution, workspace, MakeOptions(1e-5F));
    const auto reference = SolveReference<size>(op, rhs);
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_RelativeResidual <= 1e-5F, "float: converged");
    Check(MaxDifference(solution, *reference) <= 1e-4, "float: matches LU reference");
}

void TestWorkspaceReuseAndDeterminism()
{
    constexpr std::size_t size = 32;
    const auto op = MakeSymmetricWithEigenvalues<double>(MakeIndefiniteEigenvalues(size, 60), 61);
    const auto rhs = MakeRandomVector<double>(size, 62);
    MinresWorkspace<double> workspace;
    std::vector<double> first(size, 0.0);
    std::vector<double> second(size, 0.0);
    const auto firstResult = SolveMatrixFreeMINRES<double>(op, rhs, first, workspace, MakeOptions(1e-12));
    const std::size_t bytes = workspace.GetStorageBytes();
    const std::size_t before = g_AllocationCount;
    const auto secondResult = SolveMatrixFreeMINRES<double>(op, rhs, second, workspace, MakeOptions(1e-12));
    const std::size_t allocations = g_AllocationCount - before;
    Check(allocations == 0, "workspace reuse: no allocation on warm solve");
    Check(workspace.GetStorageBytes() == bytes && bytes == 6 * size * sizeof(double), "workspace: 6 vectors of size n");
    Check(first == second && firstResult.m_Iterations == secondResult.m_Iterations, "determinism: identical results");
}
}

void* operator new(std::size_t size)
{
    ++g_AllocationCount;
    void* pMemory = std::malloc(size == 0 ? 1 : size);
    if (pMemory == nullptr)
    {
        throw std::bad_alloc();
    }
    return pMemory;
}

// std::stable_sort などが使う nothrow 版も同じ malloc/free に揃えます（置換しないと new と free の組が食い違います）。
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    ++g_AllocationCount;
    return std::malloc(size == 0 ? 1 : size);
}

void operator delete(void* pMemory, const std::nothrow_t&) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}

int main()
{
    TestIntegrationIndefinite();
    TestIndefiniteAgainstLU<8>();
    TestIndefiniteAgainstLU<16>();
    TestResidualIsMonotone();
    TestSymmetricPositiveDefiniteMatchesCG();
    TestKktAgainstExistingSolver();
    TestPreconditioned();
    TestNonPositivePreconditioner();
    TestHappyBreakdownAndSingular();
    TestZeroAndInitialSolution();
    TestInvalidInput();
    TestFailures();
    TestIterationLimit();
    TestFloat();
    TestWorkspaceReuseAndDeterminism();
    return Report("AdvancedCandidatesMinresTests");
}
