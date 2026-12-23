// Advanced Numerical ロードマップ AN01（matrix-free GMRES(m)）のテストです。
// ビルド: Math はヘッダー（.h + .inl）のみのため、このファイル単体でコンパイルします。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Numerical/LinearAlgebra/GmresSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <random>
#include <span>
#include <vector>
using namespace Raven::math;

namespace
{
int g_FailureCount = 0;
std::size_t g_AllocationCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

// 行優先の動的寸法の密行列演算子です。GMRES に渡す MatrixFreeOperator のテスト用実装です。
template<class T>
struct DenseOperator
{
    std::size_t m_Size = 0;
    std::vector<T> m_Values;

    std::size_t GetSize() const
    {
        return m_Size;
    }

    bool Apply(std::span<const T> input, std::span<T> output) const
    {
        if (input.size() != m_Size || output.size() != m_Size)
        {
            return false;
        }
        for (std::size_t row = 0; row < m_Size; ++row)
        {
            T sum{};
            for (std::size_t column = 0; column < m_Size; ++column)
            {
                sum += m_Values[row * m_Size + column] * input[column];
            }
            output[row] = sum;
        }
        return true;
    }

    T& At(std::size_t row, std::size_t column)
    {
        return m_Values[row * m_Size + column];
    }
};

template<class T>
DenseOperator<T> MakeDense(std::size_t size)
{
    DenseOperator<T> op;
    op.m_Size = size;
    op.m_Values.assign(size * size, T{});
    return op;
}

// 対角 size、非対角 [-1, 1) の一様乱数の非対称行列です。狭義対角優位で A + Aᵀ が正定値になるため、
// GMRES(m) は任意の m ≥ 1 で収束します（restart 付きでも停滞しない条件）。
template<class T>
DenseOperator<T> MakeRandomNonsymmetric(std::size_t size, std::uint32_t seed, T diagonalScale = T(1))
{
    std::mt19937 engine(seed);
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    DenseOperator<T> op = MakeDense<T>(size);
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            op.At(row, column) = row == column ? T(static_cast<double>(size)) : T(distribution(engine));
        }
    }
    // 行ごとに尺度を変えると、Jacobi 前処理の効果を確認できます（対角優位は保たれます）。
    if (diagonalScale != T(1))
    {
        for (std::size_t row = 0; row < size; ++row)
        {
            const T factor = std::pow(diagonalScale, T(row) / T(size - 1));
            for (std::size_t column = 0; column < size; ++column)
            {
                op.At(row, column) *= factor;
            }
        }
    }
    return op;
}

template<class T>
std::vector<T> MakeRandomVector(std::size_t size, std::uint32_t seed)
{
    std::mt19937 engine(seed);
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    std::vector<T> values(size);
    for (T& value : values)
    {
        value = T(distribution(engine));
    }
    return values;
}

// 既存の固定次元部分ピボット LU（DenseMatrix.h）で直接解を求め、独立参照にします。常に double で解きます。
template<std::size_t N, class T>
std::optional<std::array<double, N>> SolveReference(const DenseOperator<T>& op, const std::vector<T>& rhs)
{
    DenseMatrix<double, N> matrix{};
    std::array<double, N> vector{};
    for (std::size_t row = 0; row < N; ++row)
    {
        for (std::size_t column = 0; column < N; ++column)
        {
            matrix[row][column] = static_cast<double>(op.m_Values[row * N + column]);
        }
        vector[row] = static_cast<double>(rhs[row]);
    }
    const auto lu = LUDecompose(matrix);
    if (lu.has_value() == false)
    {
        return std::nullopt;
    }
    return LUSolve(*lu, vector);
}

template<class TLeft, class TRight>
double MaxDifference(const TLeft& left, const TRight& right)
{
    double maximum = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        maximum = std::max(maximum, std::abs(static_cast<double>(left[i]) - static_cast<double>(right[i])));
    }
    return maximum;
}

template<class T>
double TrueRelativeResidual(const DenseOperator<T>& op, const std::vector<T>& rhs, const std::vector<T>& solution)
{
    double residual = 0.0;
    double norm = 0.0;
    for (std::size_t row = 0; row < op.m_Size; ++row)
    {
        double sum = 0.0;
        for (std::size_t column = 0; column < op.m_Size; ++column)
        {
            sum += static_cast<double>(op.m_Values[row * op.m_Size + column]) * static_cast<double>(solution[column]);
        }
        const double difference = static_cast<double>(rhs[row]) - sum;
        residual += difference * difference;
        norm += static_cast<double>(rhs[row]) * static_cast<double>(rhs[row]);
    }
    return norm == 0.0 ? std::sqrt(residual) : std::sqrt(residual / norm);
}

// 直近 cycle の基底 V について max |VᵀV − I| を返します。
template<class T>
double OrthogonalityError(const GmresWorkspace<T>& workspace)
{
    double maximum = 0.0;
    const std::size_t count = workspace.GetLastBasisCount();
    for (std::size_t i = 0; i < count; ++i)
    {
        for (std::size_t j = 0; j < count; ++j)
        {
            const std::span<const T> left = workspace.GetBasisVector(i);
            const std::span<const T> right = workspace.GetBasisVector(j);
            double dot = 0.0;
            for (std::size_t k = 0; k < left.size(); ++k)
            {
                dot += static_cast<double>(left[k]) * static_cast<double>(right[k]);
            }
            maximum = std::max(maximum, std::abs(dot - (i == j ? 1.0 : 0.0)));
        }
    }
    return maximum;
}

template<class T>
GmresOptions<T> MakeOptions(T tolerance, std::size_t restart, std::size_t maxIterations = 1000)
{
    GmresOptions<T> options;
    options.m_Base.m_Tolerance = tolerance;
    options.m_Base.m_MaxIterations = maxIterations;
    options.m_Restart = restart;
    return options;
}

template<std::size_t N>
void TestNonsymmetricAgainstLU()
{
    // 事前に固定した閾値: 相対真残差 1e-12、LU 参照との差 1e-9（行列は対角優位で条件数が小さい）。
    std::size_t mismatch = 0;
    std::size_t notConverged = 0;
    for (std::uint32_t seed = 1; seed <= 20; ++seed)
    {
        const auto op = MakeRandomNonsymmetric<double>(N, seed);
        const auto rhs = MakeRandomVector<double>(N, seed + 1000);
        const auto reference = SolveReference<N>(op, rhs);
        for (const std::size_t restart : { std::size_t(1), std::size_t(3), N - 1, N, N + 5 })
        {
            std::vector<double> solution(N, 0.0);
            GmresWorkspace<double> workspace;
            const auto result = SolveMatrixFreeGMRES<double>(op, rhs, solution, workspace, MakeOptions(1e-12, restart));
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
    }
    Check(notConverged == 0, "nonsymmetric: converged with true residual <= tolerance for all restarts");
    Check(mismatch == 0, "nonsymmetric: matches LU reference for all restarts");
}

void TestIntegrationManufacturedSystem()
{
    auto matrix = MakeDense<double>(3);
    matrix.m_Values = {4, 1, 0, -1, 3, 1, 0, -1, 2};
    const std::vector<double> rhs = {2, -4, 8};
    const std::vector<double> expected = {1, -2, 3};
    std::vector<double> solution(3, 0);
    Raven::math::GmresWorkspace<double> workspace;
    const auto result = Raven::math::SolveMatrixFreeGMRES<double>(
        matrix, rhs, solution, workspace, MakeOptions(1e-10, 3));
    Check(result.m_Status == Raven::math::MatrixFreeStatus::Converged &&
        TrueRelativeResidual(matrix, rhs, solution) <= 1e-10 &&
        MaxDifference(solution, expected) <= 1e-9, "EI201 manufactured non-symmetric system");
}
void TestFullGmresTerminatesWithinDimension()
{
    // restart >= n では restart なしの GMRES となり、厳密算術では n ステップ以内に終了します。
    constexpr std::size_t size = 12;
    const auto op = MakeRandomNonsymmetric<double>(size, 77);
    const auto rhs = MakeRandomVector<double>(size, 78);
    std::vector<double> solution(size, 0.0);
    GmresWorkspace<double> workspace;
    const auto result = SolveMatrixFreeGMRES<double>(op, rhs, solution, workspace, MakeOptions(1e-13, 100));
    Check(result.m_Status == MatrixFreeStatus::Converged, "full GMRES: converged");
    Check(result.m_Iterations <= size, "full GMRES: iterations <= n");
    Check(OrthogonalityError(workspace) <= 1e-12, "full GMRES: basis orthogonality |V^T V - I| <= 1e-12");
}

void TestHappyBreakdown()
{
    // 固有値が 2 と 5 の 2 種類だけの対角行列では、Krylov 空間の次元が 2 で厳密解に達します（happy breakdown）。
    constexpr std::size_t size = 6;
    auto op = MakeDense<double>(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        op.At(i, i) = i < 3 ? 2.0 : 5.0;
    }
    const std::vector<double> rhs = { 1.0, -2.0, 3.0, 0.5, -1.5, 2.5 };
    std::vector<double> solution(size, 0.0);
    GmresWorkspace<double> workspace;
    const auto result = SolveMatrixFreeGMRES<double>(op, rhs, solution, workspace, MakeOptions(1e-14, 30));
    Check(result.m_Status == MatrixFreeStatus::Converged, "happy breakdown: converged");
    Check(result.m_Iterations == 2, "happy breakdown: exactly 2 Arnoldi steps");
    Check(workspace.GetLastBasisCount() == 2, "happy breakdown: basis count equals Krylov dimension");
    std::vector<double> expected(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        expected[i] = rhs[i] / (i < 3 ? 2.0 : 5.0);
    }
    Check(MaxDifference(solution, expected) <= 1e-14, "happy breakdown: exact solution");

    // 単位行列は 1 ステップで終了します。
    auto identity = MakeDense<double>(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        identity.At(i, i) = 1.0;
    }
    std::vector<double> identitySolution(size, 0.0);
    const auto identityResult = SolveMatrixFreeGMRES<double>(identity, rhs, identitySolution, workspace, MakeOptions(1e-14, 30));
    Check(identityResult.m_Status == MatrixFreeStatus::Converged && identityResult.m_Iterations == 1, "identity: one step");
}

void TestSymmetricMatchesCG()
{
    // SPD 行列（Bᵀ·B + n·I）では GMRES と既存 MatrixFree CG が同じ解に収束します。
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
                sum += b.m_Values[k * size + row] * b.m_Values[k * size + column];
            }
            op.At(row, column) = sum;
        }
    }
    const auto rhs = MakeRandomVector<double>(size, 6);
    std::vector<double> gmres(size, 0.0);
    std::vector<double> cg(size, 0.0);
    GmresWorkspace<double> workspace;
    IterativeSolveOptions<double> cgOptions;
    cgOptions.m_Tolerance = 1e-13;
    const auto gmresResult = SolveMatrixFreeGMRES<double>(op, rhs, gmres, workspace, MakeOptions(1e-13, 5));
    const auto cgResult = SolveMatrixFreeCG<double>(op, rhs, cg, cgOptions);
    Check(gmresResult.m_Status == MatrixFreeStatus::Converged && cgResult.m_Status == MatrixFreeStatus::Converged, "SPD: both converged");
    Check(MaxDifference(gmres, cg) <= 1e-10, "SPD: GMRES matches CG");
}

void TestZeroAndInitialSolution()
{
    constexpr std::size_t size = 8;
    const auto op = MakeRandomNonsymmetric<double>(size, 9);
    GmresWorkspace<double> workspace;
    // b = 0、x₀ = 0 は反復なしで収束（絶対残差 0）。
    const std::vector<double> zero(size, 0.0);
    std::vector<double> solution(size, 0.0);
    auto result = SolveMatrixFreeGMRES<double>(op, zero, solution, workspace, MakeOptions(1e-12, 4));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0 && result.m_RelativeResidual == 0.0, "zero rhs: immediate convergence");
    // b = 0、x₀ ≠ 0 は絶対残差 ‖A·x‖ で判定し、x → 0 に収束します。
    solution = MakeRandomVector<double>(size, 10);
    result = SolveMatrixFreeGMRES<double>(op, zero, solution, workspace, MakeOptions(1e-12, 4));
    Check(result.m_Status == MatrixFreeStatus::Converged && MaxDifference(solution, zero) <= 1e-11, "zero rhs: nonzero initial converges to zero");
    // 初期値が既に解なら反復しません。
    const auto rhs = MakeRandomVector<double>(size, 11);
    const auto reference = SolveReference<size>(op, rhs);
    std::vector<double> exact(reference->begin(), reference->end());
    result = SolveMatrixFreeGMRES<double>(op, rhs, exact, workspace, MakeOptions(1e-10, 4));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0, "initial solution: no iterations");
    // 空の系は成功です。
    const DenseOperator<double> empty = MakeDense<double>(0);
    std::vector<double> emptyRhs;
    std::vector<double> emptySolution;
    result = SolveMatrixFreeGMRES<double>(empty, emptyRhs, emptySolution, workspace, MakeOptions(1e-12, 4));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0, "empty system: converged");
}

void TestInvalidInput()
{
    constexpr std::size_t size = 4;
    const auto op = MakeRandomNonsymmetric<double>(size, 12);
    GmresWorkspace<double> workspace;
    const auto rhs = MakeRandomVector<double>(size, 13);
    std::vector<double> solution(size, 0.0);
    auto isInvalid = [](const MatrixFreeResult<double>& result)
    {
        return result.m_Status == MatrixFreeStatus::InvalidInput && result.m_Iterations == 0;
    };
    std::vector<double> shortSolution(size - 1, 0.0);
    Check(isInvalid(SolveMatrixFreeGMRES<double>(op, rhs, shortSolution, workspace, MakeOptions(1e-10, 4))), "invalid: size mismatch");
    auto nanRhs = rhs;
    nanRhs[1] = std::numeric_limits<double>::quiet_NaN();
    Check(isInvalid(SolveMatrixFreeGMRES<double>(op, nanRhs, solution, workspace, MakeOptions(1e-10, 4))), "invalid: non-finite rhs");
    auto infSolution = solution;
    infSolution[2] = std::numeric_limits<double>::infinity();
    Check(isInvalid(SolveMatrixFreeGMRES<double>(op, rhs, infSolution, workspace, MakeOptions(1e-10, 4))), "invalid: non-finite initial");
    Check(isInvalid(SolveMatrixFreeGMRES<double>(op, rhs, solution, workspace, MakeOptions(1e-10, 0))), "invalid: restart 0");
    Check(isInvalid(SolveMatrixFreeGMRES<double>(op, rhs, solution, workspace, MakeOptions(0.0, 4))), "invalid: tolerance 0");
    Check(isInvalid(SolveMatrixFreeGMRES<double>(op, rhs, solution, workspace, MakeOptions(std::numeric_limits<double>::quiet_NaN(), 4))), "invalid: tolerance NaN");
    std::vector<double> shared = rhs;
    Check(isInvalid(SolveMatrixFreeGMRES<double>(op, std::span<const double>(shared), std::span<double>(shared), workspace, MakeOptions(1e-10, 4))), "invalid: overlapping rhs and solution");
}

// 指定回数目の Apply で失敗（false または NaN）する演算子です。
struct FailingOperator
{
    DenseOperator<double> m_Inner;
    std::size_t m_FailAt = 0;
    bool m_ReturnNaN = false;
    mutable std::size_t m_Calls = 0;

    std::size_t GetSize() const
    {
        return m_Inner.GetSize();
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        ++m_Calls;
        if (m_Calls == m_FailAt)
        {
            if (m_ReturnNaN == true)
            {
                std::ranges::fill(output, std::numeric_limits<double>::quiet_NaN());
                return true;
            }
            return false;
        }
        return m_Inner.Apply(input, output);
    }
};

void TestFailures()
{
    constexpr std::size_t size = 8;
    const auto inner = MakeRandomNonsymmetric<double>(size, 21);
    const auto rhs = MakeRandomVector<double>(size, 22);
    GmresWorkspace<double> workspace;
    auto allFinite = [](const std::vector<double>& values)
    {
        return std::ranges::all_of(values, [](double value) { return std::isfinite(value); });
    };
    for (const bool returnNaN : { false, true })
    {
        // restart = 2 で、1 回目は初期残差、3 回目は 1 cycle 目の Arnoldi、5 回目は 2 cycle 目の Arnoldi（4 回目が restart 時の真残差）です。
        for (const std::size_t failAt : { std::size_t(1), std::size_t(3), std::size_t(5) })
        {
            FailingOperator op{ inner, failAt, returnNaN };
            std::vector<double> solution(size, 0.0);
            const auto result = SolveMatrixFreeGMRES<double>(op, rhs, solution, workspace, MakeOptions(1e-12, 2));
            Check(result.m_Status == MatrixFreeStatus::OperatorFailure && std::isinf(result.m_RelativeResidual) == true && allFinite(solution) == true,
                returnNaN == true ? "operator NaN: OperatorFailure with finite solution" : "operator false: OperatorFailure with finite solution");
        }
    }
    // 前処理が false を返す: 2 回目の呼出（Arnoldi の 2 ステップ目）で失敗させます。
    {
        std::size_t calls = 0;
        std::vector<double> solution(size, 0.0);
        const auto result = SolveMatrixFreePreconditionedGMRES<double>(inner, rhs, solution,
            [&calls](std::span<const double> input, std::span<double> output)
            {
                ++calls;
                std::ranges::copy(input, output.begin());
                return calls != 2;
            }, workspace, MakeOptions(1e-12, 4));
        Check(result.m_Status == MatrixFreeStatus::PreconditionerFailure && std::isfinite(result.m_RelativeResidual) == true && allFinite(solution) == true,
            "preconditioner false: PreconditionerFailure with measured residual");
    }
    // 前処理が NaN を返す。
    {
        std::vector<double> solution(size, 0.0);
        const auto result = SolveMatrixFreePreconditionedGMRES<double>(inner, rhs, solution,
            [](std::span<const double>, std::span<double> output)
            {
                std::ranges::fill(output, std::numeric_limits<double>::quiet_NaN());
                return true;
            }, workspace, MakeOptions(1e-12, 4));
        Check(result.m_Status == MatrixFreeStatus::PreconditionerFailure, "preconditioner NaN: PreconditionerFailure");
    }
    // 零行列（特異）と非零 b: A·v = 0 で Hessenberg の対角が 0 になり Breakdown。
    {
        const auto zeroMatrix = MakeDense<double>(size);
        std::vector<double> solution(size, 0.0);
        const auto result = SolveMatrixFreeGMRES<double>(zeroMatrix, rhs, solution, workspace, MakeOptions(1e-12, 4));
        Check(result.m_Status == MatrixFreeStatus::Breakdown && allFinite(solution) == true, "singular operator: Breakdown");
    }
    // 反復上限: 3 ステップで止め、真残差は初期値（1）より小さく有限。
    {
        constexpr std::size_t large = 16;
        const auto op = MakeRandomNonsymmetric<double>(large, 23);
        const auto largeRhs = MakeRandomVector<double>(large, 24);
        std::vector<double> solution(large, 0.0);
        const auto result = SolveMatrixFreeGMRES<double>(op, largeRhs, solution, workspace, MakeOptions(1e-14, 30, 3));
        Check(result.m_Status == MatrixFreeStatus::IterationLimit && result.m_Iterations == 3, "iteration limit: status and count");
        Check(result.m_RelativeResidual < 1.0 && std::abs(result.m_RelativeResidual - TrueRelativeResidual(op, largeRhs, solution)) <= 1e-12,
            "iteration limit: reported residual is the true residual and decreased");
    }
}

void TestPreconditioned()
{
    // 行ごとに 1〜1e4 倍の尺度を持つ非対称行列。Jacobi 右前処理で反復数が減り、LU 参照と一致します。
    constexpr std::size_t size = 16;
    const auto op = MakeRandomNonsymmetric<double>(size, 31, 1e4);
    const auto rhs = MakeRandomVector<double>(size, 32);
    const auto reference = SolveReference<size>(op, rhs);
    std::vector<double> diagonal(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        diagonal[i] = op.m_Values[i * size + i];
    }
    const auto jacobi = MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    GmresWorkspace<double> workspace;
    std::vector<double> plain(size, 0.0);
    std::vector<double> conditioned(size, 0.0);
    const auto plainResult = SolveMatrixFreeGMRES<double>(op, rhs, plain, workspace, MakeOptions(1e-12, 8));
    const auto conditionedResult = SolveMatrixFreePreconditionedGMRES<double>(op, rhs, conditioned, *jacobi, workspace, MakeOptions(1e-12, 8));
    Check(jacobi.has_value() == true && conditionedResult.m_Status == MatrixFreeStatus::Converged, "preconditioned: converged");
    Check(reference.has_value() == true && MaxDifference(conditioned, *reference) <= 1e-9, "preconditioned: matches LU reference");
    Check(plainResult.m_Status != MatrixFreeStatus::Converged || conditionedResult.m_Iterations < plainResult.m_Iterations,
        "preconditioned: fewer iterations than unpreconditioned");
    std::printf("  preconditioned n=%zu m=8: plain %zu iterations (%s), Jacobi %zu iterations\n", size, plainResult.m_Iterations,
        plainResult.m_Status == MatrixFreeStatus::Converged ? "converged" : "not converged", conditionedResult.m_Iterations);
}

void TestFloat()
{
    // float は相対真残差 1e-5、double の LU 参照との差 1e-4 を事前に固定した閾値とします。
    constexpr std::size_t size = 8;
    std::size_t failures = 0;
    for (std::uint32_t seed = 40; seed < 50; ++seed)
    {
        const auto op = MakeRandomNonsymmetric<float>(size, seed);
        const auto rhs = MakeRandomVector<float>(size, seed + 100);
        const auto reference = SolveReference<size>(op, rhs);
        std::vector<float> solution(size, 0.0F);
        GmresWorkspace<float> workspace;
        const auto result = SolveMatrixFreeGMRES<float>(op, rhs, solution, workspace, MakeOptions(1e-5F, 3));
        if (result.m_Status != MatrixFreeStatus::Converged || reference.has_value() == false || MaxDifference(solution, *reference) > 1e-4 ||
            OrthogonalityError(workspace) > 1e-5)
        {
            ++failures;
        }
    }
    Check(failures == 0, "float: converged, matches double LU, basis orthogonal");
}

// 1 次元の上流移流＋拡散の三重対角（非対称）CSR を作り、Thomas 法の独立参照と比べます。
void TestSparseNonsymmetric()
{
    constexpr std::size_t size = 200;
    using Entry = SparseMatrix<double>::Entry;
    std::vector<Entry> entries;
    const double diffusion = 1.0;
    const double advection = 3.0;
    std::vector<double> lower(size, 0.0);
    std::vector<double> diagonal(size, 0.0);
    std::vector<double> upper(size, 0.0);
    for (std::size_t i = 0; i < size; ++i)
    {
        diagonal[i] = 1.0 + 2.0 * diffusion + advection;
        if (i > 0)
        {
            lower[i] = -diffusion - advection;
            entries.push_back({ i, i - 1, lower[i] });
        }
        if (i + 1 < size)
        {
            upper[i] = -diffusion;
            entries.push_back({ i, i + 1, upper[i] });
        }
        entries.push_back({ i, i, diagonal[i] });
    }
    const auto matrix = SparseMatrix<double>::FromCOO(size, size, entries);
    const auto rhs = MakeRandomVector<double>(size, 50);
    // Thomas 法（三重対角の直接解）。この行列は対角優位なのでピボット不要です。
    std::vector<double> modifiedUpper(size);
    std::vector<double> modifiedRhs(size);
    std::vector<double> reference(size);
    modifiedUpper[0] = upper[0] / diagonal[0];
    modifiedRhs[0] = rhs[0] / diagonal[0];
    for (std::size_t i = 1; i < size; ++i)
    {
        const double denominator = diagonal[i] - lower[i] * modifiedUpper[i - 1];
        modifiedUpper[i] = upper[i] / denominator;
        modifiedRhs[i] = (rhs[i] - lower[i] * modifiedRhs[i - 1]) / denominator;
    }
    reference[size - 1] = modifiedRhs[size - 1];
    for (std::size_t i = size - 1; i-- > 0;)
    {
        reference[i] = modifiedRhs[i] - modifiedUpper[i] * reference[i + 1];
    }
    std::vector<double> solution(size, 0.0);
    GmresWorkspace<double> workspace;
    const auto result = SolveMatrixFreeGMRES<double>(*matrix, rhs, solution, workspace, MakeOptions(1e-12, 20));
    Check(matrix.has_value() == true && result.m_Status == MatrixFreeStatus::Converged, "sparse nonsymmetric: converged");
    Check(MaxDifference(solution, reference) <= 1e-10, "sparse nonsymmetric: matches Thomas reference");
    Check(OrthogonalityError(workspace) <= 1e-12, "sparse nonsymmetric: basis orthogonality");
}

void TestWorkspaceReuseAndDeterminism()
{
    constexpr std::size_t size = 32;
    const auto op = MakeRandomNonsymmetric<double>(size, 60);
    const auto rhs = MakeRandomVector<double>(size, 61);
    GmresWorkspace<double> workspace;
    std::vector<double> first(size, 0.0);
    std::vector<double> second(size, 0.0);
    const auto firstResult = SolveMatrixFreeGMRES<double>(op, rhs, first, workspace, MakeOptions(1e-12, 10));
    const std::size_t bytes = workspace.GetStorageBytes();
    const std::size_t before = g_AllocationCount;
    const auto secondResult = SolveMatrixFreeGMRES<double>(op, rhs, second, workspace, MakeOptions(1e-12, 10));
    const std::size_t allocations = g_AllocationCount - before;
    Check(allocations == 0, "workspace reuse: no allocation on warm solve");
    Check(workspace.GetStorageBytes() == bytes, "workspace reuse: storage unchanged");
    Check(first == second && firstResult.m_Iterations == secondResult.m_Iterations, "determinism: identical results");
    // 基底 (m + 1)·n、Hessenberg (m + 1)·m、回転 2m、g (m + 1)、y m、一時 2n の要素数以上を保持します。
    const std::size_t m = 10;
    const std::size_t expected = ((m + 1) * size + (m + 1) * m + 2 * m + (m + 1) + m + 2 * size) * sizeof(double);
    Check(bytes >= expected, "workspace: storage covers the documented layout");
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
    TestFullGmresTerminatesWithinDimension();
    TestHappyBreakdown();
    TestSymmetricMatchesCG();
    TestZeroAndInitialSolution();
    TestInvalidInput();
    TestFailures();
    TestPreconditioned();
    TestFloat();
    TestSparseNonsymmetric();
    TestWorkspaceReuseAndDeterminism();
    if (g_FailureCount != 0)
    {
        std::printf("AdvancedNumericalGmresTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("AdvancedNumericalGmresTests: all passed\n");
    return 0;
}
