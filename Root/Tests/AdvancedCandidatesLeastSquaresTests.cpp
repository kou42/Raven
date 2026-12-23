// Advanced Numerical ロードマップ AC05（転置作用の契約、LSQR / LSMR）のテストです。
// ビルド: Math はヘッダー（.h + .inl）のみのため、このファイル単体でコンパイルします。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
// 閾値は実装前に固定し、失敗を隠すために緩めません。
// 独立参照: 既存の固定次元 SVD による擬似逆行列 A⁺（DenseSVD.h、最小ノルム最小二乗解）と、
// 減衰付きでは正規方程式 (AᵀA + λ²I)·x = Aᵀ·b の部分ピボット LU（DenseMatrix.h）です。いずれも double で計算します。
#include "AdvancedCandidatesTestSupport.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseSVD.h"
#include "Raven/Math/Numerical/LinearAlgebra/KrylovLeastSquares.h"
#include <cstdlib>
#include <new>
using namespace Raven::math;
using namespace Raven::math::testing;

namespace
{
std::size_t g_AllocationCount = 0;

// 行優先の動的寸法の長方形密行列です。MatrixFreeTransposeOperator を満たすテスト用実装です。
template<class T>
struct DenseRectOperator
{
    std::size_t m_Rows = 0;
    std::size_t m_Columns = 0;
    std::vector<T> m_Values;

    std::size_t GetSize() const
    {
        return m_Rows;
    }

    std::size_t GetColumnCount() const
    {
        return m_Columns;
    }

    bool Apply(std::span<const T> input, std::span<T> output) const
    {
        if (input.size() != m_Columns || output.size() != m_Rows)
        {
            return false;
        }
        for (std::size_t row = 0; row < m_Rows; ++row)
        {
            T sum{};
            for (std::size_t column = 0; column < m_Columns; ++column)
            {
                sum += m_Values[row * m_Columns + column] * input[column];
            }
            output[row] = sum;
        }
        return true;
    }

    bool ApplyTranspose(std::span<const T> input, std::span<T> output) const
    {
        if (input.size() != m_Rows || output.size() != m_Columns)
        {
            return false;
        }
        for (std::size_t column = 0; column < m_Columns; ++column)
        {
            T sum{};
            for (std::size_t row = 0; row < m_Rows; ++row)
            {
                sum += m_Values[row * m_Columns + column] * input[row];
            }
            output[column] = sum;
        }
        return true;
    }

    T& At(std::size_t row, std::size_t column)
    {
        return m_Values[row * m_Columns + column];
    }

    T At(std::size_t row, std::size_t column) const
    {
        return m_Values[row * m_Columns + column];
    }
};

// [-1, 1) の一様乱数の m × n 行列です（ランダム行列は高確率でフルランク、条件数も小さい）。
template<class T>
DenseRectOperator<T> MakeRandomRect(std::size_t rows, std::size_t columns, std::uint32_t seed)
{
    DenseRectOperator<T> op{ rows, columns, {} };
    const auto values = MakeRandomVector<double>(rows * columns, seed);
    op.m_Values.resize(rows * columns);
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        op.m_Values[i] = T(values[i]);
    }
    return op;
}

// 最小ノルム最小二乗解 x = A⁺·b を SVD の擬似逆行列で求めます（Rows ≥ Cols は A を、Rows < Cols は Aᵀ を分解）。
template<std::size_t Rows, std::size_t Cols, class T>
std::array<double, Cols> PseudoInverseSolve(const DenseRectOperator<T>& op, const std::vector<T>& rhs)
{
    std::array<double, Cols> solution{};
    if constexpr (Rows >= Cols)
    {
        DenseMatrixRect<double, Rows, Cols> matrix{};
        for (std::size_t row = 0; row < Rows; ++row)
        {
            for (std::size_t column = 0; column < Cols; ++column)
            {
                matrix[row][column] = double(op.At(row, column));
            }
        }
        const auto inverse = PseudoInverse(matrix);
        for (std::size_t column = 0; column < Cols; ++column)
        {
            for (std::size_t row = 0; row < Rows; ++row)
            {
                solution[column] += (*inverse)[column][row] * double(rhs[row]);
            }
        }
    }
    else
    {
        // (Aᵀ)⁺ = (A⁺)ᵀ。
        DenseMatrixRect<double, Cols, Rows> transpose{};
        for (std::size_t row = 0; row < Rows; ++row)
        {
            for (std::size_t column = 0; column < Cols; ++column)
            {
                transpose[column][row] = double(op.At(row, column));
            }
        }
        const auto inverse = PseudoInverse(transpose);
        for (std::size_t column = 0; column < Cols; ++column)
        {
            for (std::size_t row = 0; row < Rows; ++row)
            {
                solution[column] += (*inverse)[row][column] * double(rhs[row]);
            }
        }
    }
    return solution;
}

// 減衰付きの参照解 Δx = (AᵀA + λ²I)⁻¹·Aᵀ·(b − A·x₀) を部分ピボット LU で求め、x₀ + Δx を返します。
template<std::size_t Cols, class T>
std::array<double, Cols> DampedSolve(const DenseRectOperator<T>& op, const std::vector<T>& rhs, const std::vector<T>& initial, double damping)
{
    const std::size_t rows = op.GetSize();
    std::vector<double> residual(rows);
    for (std::size_t row = 0; row < rows; ++row)
    {
        double sum = 0.0;
        for (std::size_t column = 0; column < Cols; ++column)
        {
            sum += double(op.At(row, column)) * double(initial[column]);
        }
        residual[row] = double(rhs[row]) - sum;
    }
    DenseMatrix<double, Cols> normal{};
    std::array<double, Cols> normalRhs{};
    for (std::size_t i = 0; i < Cols; ++i)
    {
        for (std::size_t j = 0; j < Cols; ++j)
        {
            double sum = i == j ? damping * damping : 0.0;
            for (std::size_t row = 0; row < rows; ++row)
            {
                sum += double(op.At(row, i)) * double(op.At(row, j));
            }
            normal[i][j] = sum;
        }
        for (std::size_t row = 0; row < rows; ++row)
        {
            normalRhs[i] += double(op.At(row, i)) * residual[row];
        }
    }
    auto solution = *LUSolve(*LUDecompose(normal), normalRhs);
    for (std::size_t i = 0; i < Cols; ++i)
    {
        solution[i] += double(initial[i]);
    }
    return solution;
}

template<class T>
LeastSquaresOptions<T> MakeLeastSquaresOptions(T tolerance, std::size_t maxIterations = 1000, T damping = T{})
{
    LeastSquaresOptions<T> options;
    options.m_OperatorTolerance = tolerance;
    options.m_RhsTolerance = tolerance;
    options.m_MaxIterations = maxIterations;
    options.m_Damping = damping;
    return options;
}

// 解法の報告とは独立に、double で ‖b − A·x‖ と ‖Aᵀ(b − A·x) − λ²(x − x₀)‖ を計算します。
template<class T>
void IndependentResiduals(const DenseRectOperator<T>& op, const std::vector<T>& rhs, const std::vector<T>& solution,
    const std::vector<T>& initial, double damping, double& residualNorm, double& normalNorm)
{
    std::vector<double> residual(op.GetSize());
    for (std::size_t row = 0; row < op.GetSize(); ++row)
    {
        double sum = 0.0;
        for (std::size_t column = 0; column < op.GetColumnCount(); ++column)
        {
            sum += double(op.At(row, column)) * double(solution[column]);
        }
        residual[row] = double(rhs[row]) - sum;
    }
    residualNorm = 0.0;
    for (const double value : residual)
    {
        residualNorm += value * value;
    }
    residualNorm = std::sqrt(residualNorm);
    normalNorm = 0.0;
    for (std::size_t column = 0; column < op.GetColumnCount(); ++column)
    {
        double sum = -damping * damping * (double(solution[column]) - double(initial[column]));
        for (std::size_t row = 0; row < op.GetSize(); ++row)
        {
            sum += double(op.At(row, column)) * residual[row];
        }
        normalNorm += sum * sum;
    }
    normalNorm = std::sqrt(normalNorm);
}

enum class Method
{
    Lsqr,
    Lsmr
};

const char* MethodName(Method method)
{
    return method == Method::Lsqr ? "LSQR" : "LSMR";
}

// LSQR と LSMR を同じテストで回すための包装です。workspace は両方を保持します。
struct Solvers
{
    LsqrWorkspace<double> m_Lsqr;
    LsmrWorkspace<double> m_Lsmr;
    LsqrWorkspace<float> m_LsqrFloat;
    LsmrWorkspace<float> m_LsmrFloat;

    template<class TOperator>
    LeastSquaresSolveResult<double> Solve(Method method, const TOperator& op, std::span<const double> rhs, std::span<double> solution,
        const LeastSquaresOptions<double>& options)
    {
        return method == Method::Lsqr ? SolveMatrixFreeLSQR<double>(op, rhs, solution, m_Lsqr, options) :
            SolveMatrixFreeLSMR<double>(op, rhs, solution, m_Lsmr, options);
    }

    template<class TOperator>
    LeastSquaresSolveResult<float> Solve(Method method, const TOperator& op, std::span<const float> rhs, std::span<float> solution,
        const LeastSquaresOptions<float>& options)
    {
        return method == Method::Lsqr ? SolveMatrixFreeLSQR<float>(op, rhs, solution, m_LsqrFloat, options) :
            SolveMatrixFreeLSMR<float>(op, rhs, solution, m_LsmrFloat, options);
    }
};

// ---- 転置作用の契約: SparseMatrix::ApplyTranspose ----

void TestIntegrationRectangularSystem()
{
    DenseRectOperator<double> op{3, 2, {1, 0, 0, 2, 1, 1}};
    const std::vector<double> rhs = {1, 4, 3};
    const std::vector<double> expected = {1, 2};
    Solvers solvers;
    for (const auto method : {Method::Lsqr, Method::Lsmr})
    {
        std::vector<double> solution(2, 0);
        const auto result = solvers.Solve(method, op, rhs, solution, Raven::math::LeastSquaresOptions<double>{});
        std::vector<double> observed(3, 0);
        Check(op.Apply(solution, observed) == true && result.m_Status == Raven::math::MatrixFreeStatus::Converged &&
            MaxDifference(solution, expected) <= 1e-9 && MaxDifference(observed, rhs) <= 1e-9,
            "EI203 rectangular manufactured system");
    }
    const std::vector<double> x = {2, -3};
    const std::vector<double> y = {1, 4, -2};
    std::vector<double> ax(3, 0);
    std::vector<double> aty(2, 0);
    Check(op.Apply(x, ax) && op.ApplyTranspose(y, aty), "EI203 transpose actions");
    const double left = ax[0] * y[0] + ax[1] * y[1] + ax[2] * y[2];
    const double right = x[0] * aty[0] + x[1] * aty[1];
    Check(std::abs(left - right) <= 1e-12, "EI203 transpose inner product");
}
void TestSparseTranspose()
{
    // COO から転置した CSR の Apply と一致し（同じ加算順ではないため差 1e-14）、⟨A·x, y⟩ = ⟨x, Aᵀ·y⟩（相対 1e-14）です。
    constexpr std::size_t rows = 7;
    constexpr std::size_t columns = 5;
    const auto values = MakeRandomVector<double>(rows * columns, 3);
    std::vector<SparseMatrix<double>::Entry> entries;
    std::vector<SparseMatrix<double>::Entry> transposed;
    for (std::size_t row = 0; row < rows; ++row)
    {
        for (std::size_t column = 0; column < columns; ++column)
        {
            if ((row + 2 * column) % 3 != 0)
            {
                entries.push_back({ row, column, values[row * columns + column] });
                transposed.push_back({ column, row, values[row * columns + column] });
            }
        }
    }
    const auto matrix = SparseMatrix<double>::FromCOO(rows, columns, entries);
    const auto transpose = SparseMatrix<double>::FromCOO(columns, rows, transposed);
    const auto y = MakeRandomVector<double>(rows, 4);
    const auto x = MakeRandomVector<double>(columns, 5);
    std::vector<double> expected(columns);
    std::vector<double> actual(columns);
    std::vector<double> product(rows);
    Check(matrix->ApplyTranspose(y, actual) == true && transpose->Apply(y, expected) == true, "sparse transpose: applies");
    Check(MaxDifference(actual, expected) <= 1e-14, "sparse transpose: matches transposed CSR");
    Check(matrix->Apply(x, product) == true, "sparse transpose: forward applies");
    double left = 0.0;
    double right = 0.0;
    for (std::size_t i = 0; i < rows; ++i)
    {
        left += product[i] * y[i];
    }
    for (std::size_t i = 0; i < columns; ++i)
    {
        right += x[i] * actual[i];
    }
    Check(std::abs(left - right) <= 1e-14 * std::max(1.0, std::abs(left)), "sparse transpose: adjoint identity");
    // 寸法の取り違え（Apply と同じ寸法を渡す）と、入出力の重なりは false です。
    std::vector<double> wrong(rows);
    Check(matrix->ApplyTranspose(x, wrong) == false, "sparse transpose: dimension mismatch");
    const auto square = SparseMatrix<double>::FromCOO(3, 3, std::vector<SparseMatrix<double>::Entry>{ { 0, 1, 1.0 } });
    std::vector<double> shared(3, 1.0);
    Check(square->ApplyTranspose(std::span<const double>(shared), std::span<double>(shared)) == false, "sparse transpose: overlap rejected");
    std::vector<double> nanInput = { 1.0, std::numeric_limits<double>::quiet_NaN(), 0.0 };
    std::vector<double> output(3);
    Check(square->ApplyTranspose(nanInput, output) == false, "sparse transpose: non-finite input");

    // BlockSize = 3: ブロックの転置を掛けることを、スカラー版に展開した行列と比べて確認します。
    using Block = SparseMatrix<double, 3>;
    const auto blockValues = MakeRandomVector<double>(2 * 9, 6);
    Matrix<double, 3> first{};
    Matrix<double, 3> second{};
    std::vector<SparseMatrix<double>::Entry> scalarEntries;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            first.m[i][j] = blockValues[i * 3 + j];
            second.m[i][j] = blockValues[9 + i * 3 + j];
            // ブロック (0, 1) と (1, 0)。
            scalarEntries.push_back({ i, 3 + j, first.m[i][j] });
            scalarEntries.push_back({ 3 + i, j, second.m[i][j] });
        }
    }
    const auto block = Block::FromCOO(2, 2, std::vector<Block::Entry>{ { 0, 1, first }, { 1, 0, second } });
    const auto scalar = SparseMatrix<double>::FromCOO(6, 6, scalarEntries);
    const auto blockInput = MakeRandomVector<double>(6, 7);
    std::vector<double> blockOutput(6);
    std::vector<double> scalarOutput(6);
    Check(block->ApplyTranspose(blockInput, blockOutput) == true && scalar->ApplyTranspose(blockInput, scalarOutput) == true &&
        MaxDifference(blockOutput, scalarOutput) <= 1e-14, "block sparse transpose: matches scalar expansion");
}

// ---- LSQR / LSMR ----

template<std::size_t Rows, std::size_t Cols>
void TestAgainstPseudoInverse(Method method, const char* name, bool isRankDeficient)
{
    // x₀ = 0 からの解が A⁺·b（最小ノルム最小二乗解）と一致すること（差 1e-9）。20 seed。
    // 停止許容値 1e-12。最小二乗の条件 ‖Aᵀr‖ ≤ atol·‖A‖·‖r‖ を独立に計算した値でも確かめます（‖A‖ は Frobenius の真値）。
    Solvers solvers;
    std::size_t notConverged = 0;
    std::size_t mismatch = 0;
    for (std::uint32_t seed = 1; seed <= 20; ++seed)
    {
        auto op = MakeRandomRect<double>(Rows, Cols, seed);
        if (isRankDeficient == true)
        {
            // 最後の列を 1 列目と 2 列目の和にして、列ランクを 1 落とします。
            for (std::size_t row = 0; row < Rows; ++row)
            {
                op.At(row, Cols - 1) = op.At(row, 0) + op.At(row, 1);
            }
        }
        const auto rhs = MakeRandomVector<double>(Rows, seed + 100);
        const auto reference = PseudoInverseSolve<Rows, Cols>(op, rhs);
        std::vector<double> solution(Cols, 0.0);
        const auto result = solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(1e-12));
        double residualNorm = 0.0;
        double normalNorm = 0.0;
        IndependentResiduals(op, rhs, solution, std::vector<double>(Cols, 0.0), 0.0, residualNorm, normalNorm);
        double frobenius = 0.0;
        for (const double value : op.m_Values)
        {
            frobenius += value * value;
        }
        frobenius = std::sqrt(frobenius);
        const bool isAccurate = std::abs(result.m_ResidualNorm - residualNorm) <= 1e-12 * std::max(1.0, residualNorm) &&
            std::abs(result.m_NormalResidualNorm - normalNorm) <= 1e-12;
        const bool isStopped = Rows <= Cols ? residualNorm <= 1e-11 : normalNorm <= 1e-12 * frobenius * residualNorm;
        if (result.m_Status != MatrixFreeStatus::Converged || isAccurate == false || isStopped == false)
        {
            ++notConverged;
        }
        if (MaxDifference(solution, reference) > 1e-9)
        {
            ++mismatch;
        }
    }
    char label[128];
    std::snprintf(label, sizeof(label), "%s %s: converged with true residuals", MethodName(method), name);
    Check(notConverged == 0, label);
    std::snprintf(label, sizeof(label), "%s %s: matches pseudo-inverse", MethodName(method), name);
    Check(mismatch == 0, label);
}

void TestCompatible(Method method)
{
    // b = A·x_true（適合）では適合の条件で止まり、x_true に一致します（差 1e-10）。正方・非対称の系も LU 参照と比べます。
    Solvers solvers;
    const auto op = MakeRandomRect<double>(12, 6, 21);
    const auto truth = MakeRandomVector<double>(6, 22);
    std::vector<double> rhs(12);
    (void)op.Apply(truth, rhs);
    std::vector<double> solution(6, 0.0);
    const auto result = solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_IsCompatible == true, "compatible: stops on compatibility");
    Check(MaxDifference(solution, truth) <= 1e-10, "compatible: recovers x_true");
    // 正方・非対称（AC01 と同じ対角優位の乱数行列）。
    const auto square = MakeRandomNonsymmetric<double>(8, 23);
    const DenseRectOperator<double> squareRect{ 8, 8, square.m_Values };
    const auto squareRhs = MakeRandomVector<double>(8, 24);
    const auto reference = SolveReference<8>(square, squareRhs);
    std::vector<double> squareSolution(8, 0.0);
    const auto squareResult = solvers.Solve(method, squareRect, squareRhs, squareSolution, MakeLeastSquaresOptions(1e-13));
    Check(squareResult.m_Status == MatrixFreeStatus::Converged && MaxDifference(squareSolution, *reference) <= 1e-10, "square nonsymmetric: matches LU");
}

void TestDamping(Method method)
{
    // 減衰 λ = 0.5（x₀ = 0）と、x₀ ≠ 0（λ は補正量 Δx に掛かる）の 2 通りを、正規方程式の LU 参照と比べます（差 1e-9）。
    Solvers solvers;
    const auto op = MakeRandomRect<double>(10, 6, 31);
    const auto rhs = MakeRandomVector<double>(10, 32);
    const std::vector<double> zero(6, 0.0);
    const auto initial = MakeRandomVector<double>(6, 33);
    for (const bool isWarm : { false, true })
    {
        const auto& start = isWarm == true ? initial : zero;
        const auto reference = DampedSolve<6>(op, rhs, start, 0.5);
        std::vector<double> solution = start;
        const auto result = solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(1e-12, 1000, 0.5));
        double residualNorm = 0.0;
        double normalNorm = 0.0;
        IndependentResiduals(op, rhs, solution, start, 0.5, residualNorm, normalNorm);
        Check(result.m_Status == MatrixFreeStatus::Converged && result.m_IsCompatible == false, isWarm ? "damped warm: converged" : "damped: converged");
        Check(MaxDifference(solution, reference) <= 1e-9, isWarm ? "damped warm: matches normal equations" : "damped: matches normal equations");
        Check(std::abs(result.m_NormalResidualNorm - normalNorm) <= 1e-13, "damped: reported normal residual is true value");
    }
}

void TestMonotone(Method method)
{
    // x₀ = 0 から反復上限 k = 1..n で解き直し、LSQR は ‖r_k‖、LSMR は ‖Aᵀr_k‖ が単調非増加であること（相対の余裕 1e-12）。
    // いずれも Krylov 空間 K_k(AᵀA, Aᵀb) 上の最小化の性質です（LSQR は ‖r‖、LSMR は ‖Aᵀr‖ を最小化）。
    // 許容値 0 で推定による停止を起こさず、反復上限まで回します。
    Solvers solvers;
    constexpr std::size_t columns = 10;
    const auto op = MakeRandomRect<double>(16, columns, 41);
    const auto rhs = MakeRandomVector<double>(16, 42);
    double previous = std::numeric_limits<double>::infinity();
    std::size_t violations = 0;
    for (std::size_t limit = 1; limit <= columns; ++limit)
    {
        std::vector<double> solution(columns, 0.0);
        const auto result = solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(0.0, limit));
        const double value = method == Method::Lsqr ? result.m_ResidualNorm : result.m_NormalResidualNorm;
        if (result.m_Iterations != limit || value > previous * (1.0 + 1e-12))
        {
            ++violations;
        }
        previous = value;
    }
    Check(violations == 0, method == Method::Lsqr ? "LSQR: residual is nonincreasing" : "LSMR: normal residual is nonincreasing");
}

void TestZeroAndInitial(Method method)
{
    Solvers solvers;
    const auto op = MakeRandomRect<double>(9, 5, 51);
    // b = 0、x₀ = 0: 反復なしで Converged、解は 0。
    const std::vector<double> zero(9, 0.0);
    std::vector<double> solution(5, 0.0);
    auto result = solvers.Solve(method, op, zero, solution, MakeLeastSquaresOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0 && result.m_ResidualNorm == 0.0, "zero rhs: immediate");
    // b = 0、x₀ ≠ 0（列フルランク）: 最小二乗解 0 に収束します。
    solution = MakeRandomVector<double>(5, 52);
    result = solvers.Solve(method, op, zero, solution, MakeLeastSquaresOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && MaxDifference(solution, std::vector<double>(5, 0.0)) <= 1e-10, "zero rhs: nonzero initial converges to zero");
    // x₀ が適合系の解: r₀ = 0 で反復なし。
    const auto truth = MakeRandomVector<double>(5, 53);
    std::vector<double> rhs(9);
    (void)op.Apply(truth, rhs);
    solution = truth;
    result = solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0 && solution == truth, "initial solution: no iteration");
    // 空の系（0 × 0）、および行数 0（A は 0 × 3、任意の x が最小二乗解）。
    const DenseRectOperator<double> empty{ 0, 0, {} };
    std::vector<double> none;
    result = solvers.Solve(method, empty, std::span<const double>(none), std::span<double>(none), MakeLeastSquaresOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Iterations == 0, "empty system: converged");
    const DenseRectOperator<double> noRows{ 0, 3, {} };
    std::vector<double> three = { 1.0, 2.0, 3.0 };
    result = solvers.Solve(method, noRows, std::span<const double>(none), std::span<double>(three), MakeLeastSquaresOptions(1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && three == std::vector<double>({ 1.0, 2.0, 3.0 }), "no rows: initial kept");
}

void TestInvalidInput(Method method)
{
    Solvers solvers;
    const auto op = MakeRandomRect<double>(4, 4, 61);
    const auto rhs = MakeRandomVector<double>(4, 62);
    std::vector<double> solution(4, 0.0);
    std::vector<double> shortVector(3, 0.0);
    std::size_t invalid = 0;
    const auto expectInvalid = [&](const LeastSquaresSolveResult<double>& result)
    {
        if (result.m_Status == MatrixFreeStatus::InvalidInput)
        {
            ++invalid;
        }
    };
    expectInvalid(solvers.Solve(method, op, std::span<const double>(shortVector), solution, MakeLeastSquaresOptions(1e-12)));
    expectInvalid(solvers.Solve(method, op, rhs, std::span<double>(shortVector), MakeLeastSquaresOptions(1e-12)));
    expectInvalid(solvers.Solve(method, op, std::span<const double>(solution), std::span<double>(solution), MakeLeastSquaresOptions(1e-12)));
    auto nanRhs = rhs;
    nanRhs[1] = std::numeric_limits<double>::quiet_NaN();
    expectInvalid(solvers.Solve(method, op, nanRhs, solution, MakeLeastSquaresOptions(1e-12)));
    auto infSolution = solution;
    infSolution[2] = std::numeric_limits<double>::infinity();
    expectInvalid(solvers.Solve(method, op, rhs, infSolution, MakeLeastSquaresOptions(1e-12)));
    expectInvalid(solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(-1e-12)));
    expectInvalid(solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(std::numeric_limits<double>::quiet_NaN())));
    expectInvalid(solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(1e-12, 1000, -0.1)));
    expectInvalid(solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(1e-12, 1000, std::numeric_limits<double>::infinity())));
    Check(invalid == 9, "invalid input: 9 cases return InvalidInput");
}

// m_FailAt 回目の Apply（isTranspose = false）または ApplyTranspose（true）で false か NaN を返す演算子です。
struct FailingRectOperator
{
    DenseRectOperator<double> m_Inner;
    std::size_t m_FailAt = 0;
    bool m_IsTranspose = false;
    bool m_ReturnNaN = false;
    mutable std::size_t m_Calls = 0;

    std::size_t GetSize() const
    {
        return m_Inner.GetSize();
    }

    std::size_t GetColumnCount() const
    {
        return m_Inner.GetColumnCount();
    }

    bool Fail(std::span<double> output) const
    {
        if (m_ReturnNaN == true)
        {
            std::ranges::fill(output, std::numeric_limits<double>::quiet_NaN());
            return true;
        }
        return false;
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        if (m_IsTranspose == false)
        {
            ++m_Calls;
            if (m_Calls == m_FailAt)
            {
                return Fail(output);
            }
        }
        return m_Inner.Apply(input, output);
    }

    bool ApplyTranspose(std::span<const double> input, std::span<double> output) const
    {
        if (m_IsTranspose == true)
        {
            ++m_Calls;
            if (m_Calls == m_FailAt)
            {
                return Fail(output);
            }
        }
        return m_Inner.ApplyTranspose(input, output);
    }
};

void TestOperatorFailure(Method method)
{
    // A・Aᵀ それぞれの 1 回目（初期ステップ）、2 回目・3 回目（二重対角化）で false / NaN を返すと OperatorFailure、
    // 残差は +Inf、solution は有限のままです。
    Solvers solvers;
    const auto inner = MakeRandomRect<double>(12, 6, 71);
    const auto rhs = MakeRandomVector<double>(12, 72);
    std::size_t failures = 0;
    std::size_t cases = 0;
    for (const bool isTranspose : { false, true })
    {
        for (const std::size_t failAt : { std::size_t(1), std::size_t(2), std::size_t(3) })
        {
            for (const bool isNaN : { false, true })
            {
                FailingRectOperator op{ inner, failAt, isTranspose, isNaN };
                std::vector<double> solution(6, 0.0);
                const auto result = solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(1e-12));
                ++cases;
                if (result.m_Status == MatrixFreeStatus::OperatorFailure && std::isinf(result.m_ResidualNorm) &&
                    std::ranges::all_of(solution, [](double value) { return std::isfinite(value); }))
                {
                    ++failures;
                }
            }
        }
    }
    Check(failures == cases, "operator failure: status, residual and finite solution");
}

void TestIterationLimit(Method method)
{
    Solvers solvers;
    const auto op = MakeRandomRect<double>(20, 12, 81);
    const auto rhs = MakeRandomVector<double>(20, 82);
    std::vector<double> solution(12, 0.0);
    const auto result = solvers.Solve(method, op, rhs, solution, MakeLeastSquaresOptions(1e-14, 3));
    double residualNorm = 0.0;
    double normalNorm = 0.0;
    IndependentResiduals(op, rhs, solution, std::vector<double>(12, 0.0), 0.0, residualNorm, normalNorm);
    Check(result.m_Status == MatrixFreeStatus::IterationLimit && result.m_Iterations == 3, "iteration limit: status and count");
    Check(std::abs(result.m_ResidualNorm - residualNorm) <= 1e-13 && std::abs(result.m_NormalResidualNorm - normalNorm) <= 1e-13,
        "iteration limit: reported residuals are true values");
}

void TestFloat(Method method)
{
    // float: 許容値 1e-5 で収束し、double の擬似逆行列解との差 1e-4。
    Solvers solvers;
    const auto op = MakeRandomRect<float>(14, 6, 91);
    const auto rhs = MakeRandomVector<float>(14, 92);
    const auto reference = PseudoInverseSolve<14, 6>(op, rhs);
    std::vector<float> solution(6, 0.0F);
    const auto result = solvers.Solve(method, op, std::span<const float>(rhs), std::span<float>(solution), MakeLeastSquaresOptions(1e-5F));
    Check(result.m_Status == MatrixFreeStatus::Converged, "float: converged");
    Check(MaxDifference(solution, reference) <= 1e-4, "float: matches pseudo-inverse");
}

void TestWorkspaceReuseAndDeterminism(Method method)
{
    Solvers solvers;
    constexpr std::size_t rows = 40;
    constexpr std::size_t columns = 24;
    const auto op = MakeRandomRect<double>(rows, columns, 101);
    const auto rhs = MakeRandomVector<double>(rows, 102);
    std::vector<double> first(columns, 0.0);
    std::vector<double> second(columns, 0.0);
    const auto firstResult = solvers.Solve(method, op, rhs, first, MakeLeastSquaresOptions(1e-12));
    const std::size_t before = g_AllocationCount;
    const auto secondResult = solvers.Solve(method, op, rhs, second, MakeLeastSquaresOptions(1e-12));
    Check(g_AllocationCount - before == 0, "workspace reuse: no allocation on warm solve");
    const std::size_t bytes = method == Method::Lsqr ? solvers.m_Lsqr.GetStorageBytes() : solvers.m_Lsmr.GetStorageBytes();
    const std::size_t expected = method == Method::Lsqr ? (2 * rows + 4 * columns) * sizeof(double) : (2 * rows + 5 * columns) * sizeof(double);
    Check(bytes == expected, "workspace: storage is 2 row vectors and 4 (LSQR) / 5 (LSMR) column vectors");
    Check(first == second && firstResult.m_Iterations == secondResult.m_Iterations, "determinism: identical results");
}

void TestSparseGradient(Method method)
{
    // 2D 格子 12 × 12 の前進差分の勾配作用素（列ランク落ち 1）で、雑音を含む b から最小ノルム最小二乗解を求めます。
    // 参照は既存 MatrixFree CG を正規方程式 GᵀG·x = Gᵀb に使った解（x₀ = 0 で最小ノルム解）で、相対差 1e-7 です。
    constexpr std::size_t width = 12;
    constexpr std::size_t nodes = width * width;
    std::vector<SparseMatrix<double>::Entry> entries;
    std::size_t row = 0;
    for (std::size_t node = 0; node < nodes; ++node)
    {
        if (node % width + 1 < width)
        {
            entries.push_back({ row, node, -1.0 });
            entries.push_back({ row, node + 1, 1.0 });
            ++row;
        }
        if (node / width + 1 < width)
        {
            entries.push_back({ row, node, -1.0 });
            entries.push_back({ row, node + width, 1.0 });
            ++row;
        }
    }
    const auto gradient = SparseMatrix<double>::FromCOO(row, nodes, entries);
    const auto rhs = MakeRandomVector<double>(row, 111);
    struct Normal
    {
        const SparseMatrix<double>* m_pMatrix = nullptr;
        mutable std::vector<double> m_Temporary;

        std::size_t GetSize() const
        {
            return m_pMatrix->GetColumnCount();
        }

        bool Apply(std::span<const double> input, std::span<double> output) const
        {
            return m_pMatrix->Apply(input, m_Temporary) && m_pMatrix->ApplyTranspose(m_Temporary, output);
        }
    };
    const Normal normal{ &*gradient, std::vector<double>(row) };
    std::vector<double> normalRhs(nodes);
    (void)gradient->ApplyTranspose(rhs, normalRhs);
    std::vector<double> reference(nodes, 0.0);
    const auto cg = SolveMatrixFreeCG<double>(normal, normalRhs, reference, MakeOptions(1e-13, 5000));
    Solvers solvers;
    std::vector<double> solution(nodes, 0.0);
    const auto result = solvers.Solve(method, *gradient, rhs, solution, MakeLeastSquaresOptions(1e-12, 5000));
    double difference = 0.0;
    double norm = 0.0;
    double mean = 0.0;
    for (std::size_t i = 0; i < nodes; ++i)
    {
        difference += (solution[i] - reference[i]) * (solution[i] - reference[i]);
        norm += reference[i] * reference[i];
        mean += solution[i];
    }
    Check(cg.m_Status == MatrixFreeStatus::Converged && result.m_Status == MatrixFreeStatus::Converged, "sparse gradient: converged");
    Check(std::sqrt(difference / norm) <= 1e-7, "sparse gradient: matches CG on normal equations");
    // 最小ノルム解は零空間（定数）と直交するため、平均は 0 です（‖x‖ に対する相対 1e-10）。
    Check(std::abs(mean) / double(nodes) <= 1e-10 * std::sqrt(norm), "sparse gradient: minimum-norm (zero mean)");
}

void RunMethod(Method method)
{
    TestAgainstPseudoInverse<12, 6>(method, "overdetermined", false);
    TestAgainstPseudoInverse<24, 16>(method, "overdetermined 24x16", false);
    TestAgainstPseudoInverse<6, 12>(method, "underdetermined", false);
    TestAgainstPseudoInverse<12, 6>(method, "rank-deficient", true);
    TestCompatible(method);
    TestDamping(method);
    TestMonotone(method);
    TestZeroAndInitial(method);
    TestInvalidInput(method);
    TestOperatorFailure(method);
    TestIterationLimit(method);
    TestFloat(method);
    TestWorkspaceReuseAndDeterminism(method);
    TestSparseGradient(method);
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
    TestIntegrationRectangularSystem();
    TestSparseTranspose();
    RunMethod(Method::Lsqr);
    RunMethod(Method::Lsmr);
    return Report("AdvancedCandidatesLeastSquaresTests");
}
