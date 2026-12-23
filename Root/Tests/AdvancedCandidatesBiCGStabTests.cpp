// Advanced Numerical ロードマップ AC01（matrix-free BiCGSTAB）のテストです。
// ビルド: Math はヘッダー（.h + .inl）のみのため、このファイル単体でコンパイルします。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
// 閾値は実装前に固定し、失敗を隠すために緩めません。
#include "AdvancedCandidatesTestSupport.h"
#include "Raven/Math/Numerical/LinearAlgebra/BiCGStabSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/GmresSolver.h"
#include <cstdlib>
#include <new>
using namespace Raven::math;
using namespace Raven::math::testing;

namespace
{
std::size_t g_AllocationCount = 0;

template<std::size_t N>
void TestNonsymmetricAgainstLU()
{
    // 相対真残差 1e-12、LU 参照との差 1e-9（行列は対角優位で条件数が小さい）。
    std::size_t mismatch = 0;
    std::size_t notConverged = 0;
    for (std::uint32_t seed = 1; seed <= 20; ++seed)
    {
        const auto op = MakeRandomNonsymmetric<double>(N, seed);
        const auto rhs = MakeRandomVector<double>(N, seed + 1000);
        const auto reference = SolveReference<N>(op, rhs);
        std::vector<double> solution(N, 0.0);
        BiCGStabWorkspace<double> workspace;
        const auto result = SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(1e-12));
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
    Check(notConverged == 0, "nonsymmetric: converged with true residual <= tolerance");
    Check(mismatch == 0, "nonsymmetric: matches LU reference");
}

void TestIntegrationManufacturedSystem()
{
    auto op = MakeDense<double>(3);
    op.m_Values = {4, 1, 0, -1, 3, 1, 0, -1, 2};
    const std::vector<double> rhs = {2, -4, 8};
    const std::vector<double> expected = {1, -2, 3};
    std::vector<double> solution(3, 0);
    Raven::math::BiCGStabWorkspace<double> workspace;
    const auto result = Raven::math::SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(1e-10));
    Check(result.m_Status == Raven::math::MatrixFreeStatus::Converged &&
        TrueRelativeResidual(op, rhs, solution) <= 1e-10 &&
        MaxDifference(solution, expected) <= 1e-9, "EI201 manufactured BiCGSTAB");
}
void TestSymmetricMatchesCG()
{
    // SPD 行列（Bᵀ·B + n·I）では BiCGSTAB と既存 MatrixFree CG が同じ解に収束します。
    constexpr std::size_t size = 10;
    const auto b = MakeRandomNonsymmetric<double>(size, 5);
    auto op = MakeDense<double>(size);
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            double sum = row == column ? double(size) : 0.0;
            for (std::size_t k = 0; k < size; ++k)
            {
                sum += b.At(k, row) * b.At(k, column);
            }
            op.At(row, column) = sum;
        }
    }
    const auto rhs = MakeRandomVector<double>(size, 6);
    std::vector<double> bicgstab(size, 0.0);
    std::vector<double> cg(size, 0.0);
    BiCGStabWorkspace<double> workspace;
    const auto bicgstabResult = SolveMatrixFreeBiCGSTAB<double>(op, rhs, bicgstab, workspace, MakeOptions(1e-13));
    const auto cgResult = SolveMatrixFreeCG<double>(op, rhs, cg, MakeOptions(1e-13));
    Check(bicgstabResult.m_Status == MatrixFreeStatus::Converged && cgResult.m_Status == MatrixFreeStatus::Converged, "SPD: both converged");
    Check(MaxDifference(bicgstab, cg) <= 1e-10, "SPD: BiCGSTAB matches CG");
}

void TestSparseNonsymmetric()
{
    // 1 次元の上流移流＋拡散（n = 200）を Thomas 法と照合し、GMRES(20) とも同じ解になることを確かめます。
    constexpr std::size_t size = 200;
    const auto problem = MakeUpwindTridiagonal(size, 1.0, 3.0);
    const auto rhs = MakeRandomVector<double>(size, 50);
    const auto reference = SolveThomas(problem, rhs);
    std::vector<double> solution(size, 0.0);
    BiCGStabWorkspace<double> workspace;
    const auto result = SolveMatrixFreeBiCGSTAB<double>(*problem.m_Matrix, rhs, solution, workspace, MakeOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged, "sparse nonsymmetric: converged");
    Check(MaxDifference(solution, reference) <= 1e-10, "sparse nonsymmetric: matches Thomas reference");
    std::vector<double> gmres(size, 0.0);
    GmresWorkspace<double> gmresWorkspace;
    GmresOptions<double> gmresOptions;
    gmresOptions.m_Base = MakeOptions(1e-12);
    gmresOptions.m_Restart = 20;
    const auto gmresResult = SolveMatrixFreeGMRES<double>(*problem.m_Matrix, rhs, gmres, gmresWorkspace, gmresOptions);
    Check(gmresResult.m_Status == MatrixFreeStatus::Converged && MaxDifference(solution, gmres) <= 1e-10, "sparse nonsymmetric: matches GMRES");
}

void TestZeroAndInitialSolution()
{
    constexpr std::size_t size = 8;
    const auto op = MakeRandomNonsymmetric<double>(size, 9);
    BiCGStabWorkspace<double> workspace;
    // b = 0、x₀ = 0 は反復なしで収束（絶対残差 0）。
    const std::vector<double> zero(size, 0.0);
    std::vector<double> solution(size, 0.0);
    auto result = SolveMatrixFreeBiCGSTAB<double>(op, zero, solution, workspace, MakeOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0 && result.m_RelativeResidual == 0.0, "zero rhs: immediate convergence");
    // b = 0、x₀ ≠ 0 は絶対残差 ‖A·x‖ で判定し、x → 0 に収束します。
    solution = MakeRandomVector<double>(size, 10);
    result = SolveMatrixFreeBiCGSTAB<double>(op, zero, solution, workspace, MakeOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && MaxDifference(solution, zero) <= 1e-11, "zero rhs: nonzero initial converges to zero");
    // 初期値が既に解なら反復しません。
    const auto rhs = MakeRandomVector<double>(size, 11);
    const auto reference = SolveReference<size>(op, rhs);
    solution.assign(reference->begin(), reference->end());
    result = SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0, "initial solution: no iteration");
    // 空の系は収束（残差 0）です。
    const auto empty = MakeDense<double>(0);
    std::vector<double> none;
    result = SolveMatrixFreeBiCGSTAB<double>(empty, std::span<const double>(none), std::span<double>(none), workspace, MakeOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0, "empty system: converged");
}

void TestInvalidInput()
{
    constexpr std::size_t size = 4;
    const auto op = MakeRandomNonsymmetric<double>(size, 12);
    const auto rhs = MakeRandomVector<double>(size, 13);
    BiCGStabWorkspace<double> workspace;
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
    expectInvalid(SolveMatrixFreeBiCGSTAB<double>(op, std::span<const double>(shortVector), solution, workspace, MakeOptions(1e-12)));
    expectInvalid(SolveMatrixFreeBiCGSTAB<double>(op, rhs, std::span<double>(shortVector), workspace, MakeOptions(1e-12)));
    expectInvalid(SolveMatrixFreeBiCGSTAB<double>(op, std::span<const double>(solution), std::span<double>(solution), workspace, MakeOptions(1e-12)));
    auto nanRhs = rhs;
    nanRhs[1] = std::numeric_limits<double>::quiet_NaN();
    expectInvalid(SolveMatrixFreeBiCGSTAB<double>(op, nanRhs, solution, workspace, MakeOptions(1e-12)));
    auto infSolution = solution;
    infSolution[2] = std::numeric_limits<double>::infinity();
    expectInvalid(SolveMatrixFreeBiCGSTAB<double>(op, rhs, infSolution, workspace, MakeOptions(1e-12)));
    expectInvalid(SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(0.0)));
    expectInvalid(SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(std::numeric_limits<double>::quiet_NaN())));
    Check(invalid == 7, "invalid input: 7 cases return InvalidInput");
}

void TestBreakdowns()
{
    // (r̂, v) = 0: 歪対称 A = [[0, 1], [−1, 0]]、b = e₁ では v = A·b ⟂ b です。x は初期値 0 のままです。
    {
        const auto op = MakeDenseFromRows<double>(2, { 0.0, 1.0, -1.0, 0.0 });
        const std::vector<double> rhs = { 1.0, 0.0 };
        std::vector<double> solution(2, 0.0);
        BiCGStabWorkspace<double> workspace;
        const auto result = SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(1e-12));
        Check(result.m_Status == MatrixFreeStatus::Breakdown && result.m_Iterations == 0, "breakdown sigma: status and iterations");
        Check(solution[0] == 0.0 && solution[1] == 0.0 && result.m_RelativeResidual == 1.0, "breakdown sigma: initial solution kept");
    }
    // ω = 0: A = [[1, 1], [1, 0]]、b = e₁ では α = 1、s = (0, −1)、t = A·s = (−1, 0) ⟂ s です。
    // x は α ステップ後の (1, 0) で、真残差 b − A·x = (0, −1) の相対値 1 を報告します。
    {
        const auto op = MakeDenseFromRows<double>(2, { 1.0, 1.0, 1.0, 0.0 });
        const std::vector<double> rhs = { 1.0, 0.0 };
        std::vector<double> solution(2, 0.0);
        BiCGStabWorkspace<double> workspace;
        const auto result = SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(1e-12));
        Check(result.m_Status == MatrixFreeStatus::Breakdown && result.m_Iterations == 1, "breakdown omega: status and iterations");
        Check(solution[0] == 1.0 && solution[1] == 0.0 && result.m_RelativeResidual == 1.0, "breakdown omega: alpha step kept");
    }
    // ρ = (r̂, r₁) = 0: A = [[1, 0, 0], [1, 1, 0], [0, 1, 1]]、b = e₁ では 1 反復後の r₁ = (0, −0.5, 0.5) ⟂ r̂ = e₁ です。
    // x₁ = (1, −0.5, 0) で、真残差 ‖r₁‖ = √0.5 を報告します（すべて 2 進で厳密に表せる値です）。
    {
        const auto op = MakeDenseFromRows<double>(3, { 1.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0, 1.0, 1.0 });
        const std::vector<double> rhs = { 1.0, 0.0, 0.0 };
        std::vector<double> solution(3, 0.0);
        BiCGStabWorkspace<double> workspace;
        const auto result = SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(1e-12));
        Check(result.m_Status == MatrixFreeStatus::Breakdown && result.m_Iterations == 1, "breakdown rho: status and iterations");
        const std::vector<double> expected = { 1.0, -0.5, 0.0 };
        Check(MaxDifference(solution, expected) == 0.0 && std::abs(result.m_RelativeResidual - std::sqrt(0.5)) <= 1e-15, "breakdown rho: iterate and residual");
    }
    // 零行列: v = 0 で (r̂, v) = 0 です。
    {
        const auto op = MakeDense<double>(3);
        const std::vector<double> rhs = { 1.0, 2.0, 3.0 };
        std::vector<double> solution(3, 0.0);
        BiCGStabWorkspace<double> workspace;
        const auto result = SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(1e-12));
        Check(result.m_Status == MatrixFreeStatus::Breakdown, "zero matrix: Breakdown");
    }
}

void TestFailures()
{
    constexpr std::size_t size = 8;
    const auto inner = MakeRandomNonsymmetric<double>(size, 21);
    const auto rhs = MakeRandomVector<double>(size, 22);
    // 1 回目: 初期残差、2 回目: A·p̂、3 回目: A·ŝ。いずれも OperatorFailure で残差は +Inf です。
    for (const std::size_t failAt : { std::size_t(1), std::size_t(2), std::size_t(3) })
    {
        for (const bool isNaN : { false, true })
        {
            FailingOperator op{ inner, failAt, isNaN };
            std::vector<double> solution(size, 0.0);
            BiCGStabWorkspace<double> workspace;
            const auto result = SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(1e-12));
            Check(result.m_Status == MatrixFreeStatus::OperatorFailure && std::isinf(result.m_RelativeResidual), "operator failure: status and residual");
            Check(std::ranges::all_of(solution, [](double value) { return std::isfinite(value); }), "operator failure: finite solution kept");
        }
    }
    // 前処理の 1 回目（p̂）と 2 回目（ŝ）の失敗は PreconditionerFailure で、最後の有限な反復値の真残差を報告します。
    for (const std::size_t failAt : { std::size_t(1), std::size_t(2) })
    {
        for (const bool isNaN : { false, true })
        {
            std::size_t calls = 0;
            const FailingPreconditioner preconditioner{ failAt, isNaN, &calls };
            std::vector<double> solution(size, 0.0);
            BiCGStabWorkspace<double> workspace;
            const auto result = SolveMatrixFreePreconditionedBiCGSTAB<double>(inner, rhs, solution, preconditioner, workspace, MakeOptions(1e-12));
            Check(result.m_Status == MatrixFreeStatus::PreconditionerFailure, "preconditioner failure: status");
            Check(std::abs(result.m_RelativeResidual - TrueRelativeResidual(inner, rhs, solution)) <= 1e-14, "preconditioner failure: true residual of kept iterate");
            Check(failAt == 1 ? result.m_Iterations == 0 : result.m_Iterations == 1, "preconditioner failure: iterations");
        }
    }
}

void TestIterationLimit()
{
    constexpr std::size_t size = 16;
    const auto op = MakeRandomNonsymmetric<double>(size, 30, 1e4);
    const auto rhs = MakeRandomVector<double>(size, 31);
    std::vector<double> solution(size, 0.0);
    BiCGStabWorkspace<double> workspace;
    const auto result = SolveMatrixFreeBiCGSTAB<double>(op, rhs, solution, workspace, MakeOptions(1e-14, 2));
    Check(result.m_Status == MatrixFreeStatus::IterationLimit && result.m_Iterations == 2, "iteration limit: status and count");
    Check(std::abs(result.m_RelativeResidual - TrueRelativeResidual(op, rhs, solution)) <= 1e-14, "iteration limit: reported residual is true residual");
}

void TestPreconditioned()
{
    // 行ごとに 1〜1e4 倍の尺度を持つ非対称行列では、Jacobi 右前処理で反復が減ります。
    constexpr std::size_t size = 16;
    const auto op = MakeRandomNonsymmetric<double>(size, 40, 1e4);
    const auto rhs = MakeRandomVector<double>(size, 41);
    std::vector<double> diagonal(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        diagonal[i] = op.At(i, i);
    }
    const auto jacobi = MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    std::vector<double> plain(size, 0.0);
    std::vector<double> conditioned(size, 0.0);
    BiCGStabWorkspace<double> workspace;
    const auto plainResult = SolveMatrixFreeBiCGSTAB<double>(op, rhs, plain, workspace, MakeOptions(1e-12));
    const auto conditionedResult = SolveMatrixFreePreconditionedBiCGSTAB<double>(op, rhs, conditioned, *jacobi, workspace, MakeOptions(1e-12));
    Check(conditionedResult.m_Status == MatrixFreeStatus::Converged && TrueRelativeResidual(op, rhs, conditioned) <= 1e-12, "Jacobi: converged");
    Check(plainResult.m_Status != MatrixFreeStatus::Converged || conditionedResult.m_Iterations < plainResult.m_Iterations, "Jacobi: fewer iterations than unpreconditioned");
    const auto reference = SolveReference<size>(op, rhs);
    Check(MaxDifference(conditioned, *reference) <= 1e-9, "Jacobi: matches LU reference");
}

void TestFloat()
{
    // float: 相対真残差 1e-5、LU（double）との差 1e-4。
    constexpr std::size_t size = 12;
    const auto op = MakeRandomNonsymmetric<float>(size, 70);
    const auto rhs = MakeRandomVector<float>(size, 71);
    std::vector<float> solution(size, 0.0F);
    BiCGStabWorkspace<float> workspace;
    const auto result = SolveMatrixFreeBiCGSTAB<float>(op, rhs, solution, workspace, MakeOptions(1e-5F));
    const auto reference = SolveReference<size>(op, rhs);
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_RelativeResidual <= 1e-5F, "float: converged");
    Check(MaxDifference(solution, *reference) <= 1e-4, "float: matches LU reference");
}

void TestWorkspaceReuseAndDeterminism()
{
    constexpr std::size_t size = 32;
    const auto op = MakeRandomNonsymmetric<double>(size, 60);
    const auto rhs = MakeRandomVector<double>(size, 61);
    BiCGStabWorkspace<double> workspace;
    std::vector<double> first(size, 0.0);
    std::vector<double> second(size, 0.0);
    const auto firstResult = SolveMatrixFreeBiCGSTAB<double>(op, rhs, first, workspace, MakeOptions(1e-12));
    const std::size_t bytes = workspace.GetStorageBytes();
    const std::size_t before = g_AllocationCount;
    const auto secondResult = SolveMatrixFreeBiCGSTAB<double>(op, rhs, second, workspace, MakeOptions(1e-12));
    const std::size_t allocations = g_AllocationCount - before;
    Check(allocations == 0, "workspace reuse: no allocation on warm solve");
    Check(workspace.GetStorageBytes() == bytes && bytes == 6 * size * sizeof(double), "workspace: 6 vectors of size n");
    Check(first == second && firstResult.m_Iterations == secondResult.m_Iterations, "determinism: identical results");
}
}

// 温まった workspace で割当が発生しないことを数えるため、全体の operator new を置き換えます（テスト専用）。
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
    TestNonsymmetricAgainstLU<8>();
    TestNonsymmetricAgainstLU<16>();
    TestIntegrationManufacturedSystem();
    TestSymmetricMatchesCG();
    TestSparseNonsymmetric();
    TestZeroAndInitialSolution();
    TestInvalidInput();
    TestBreakdowns();
    TestFailures();
    TestIterationLimit();
    TestPreconditioned();
    TestFloat();
    TestWorkspaceReuseAndDeterminism();
    return Report("AdvancedCandidatesBiCGStabTests");
}
