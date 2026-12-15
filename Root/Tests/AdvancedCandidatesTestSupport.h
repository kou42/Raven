#pragma once
// Advanced Candidates（AC01〜AC03）のテストで共有する検証用の部品です（テスト専用、Raven 本体からは使いません）。
// - 判定は assert ではなく Check で行い、失敗数を終了コードで返します（Release / NDEBUG でも同じ検証が有効）。
// - 独立参照は既存の固定次元部分ピボット LU（DenseMatrix.h）で、常に double で解きます。
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <random>
#include <span>
#include <vector>

namespace Raven::math::testing
{
inline int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
inline void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

inline int Report(const char* suite)
{
    if (g_FailureCount != 0)
    {
        std::printf("%s: %d failure(s)\n", suite, g_FailureCount);
        return 1;
    }
    std::printf("%s: all checks passed\n", suite);
    return 0;
}

// 行優先の動的寸法の密行列演算子です。MatrixFreeOperator を満たすテスト用実装です。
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

    T At(std::size_t row, std::size_t column) const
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

template<class T>
DenseOperator<T> MakeDenseFromRows(std::size_t size, std::initializer_list<T> values)
{
    DenseOperator<T> op = MakeDense<T>(size);
    std::ranges::copy(values, op.m_Values.begin());
    return op;
}

// 対角 size、非対角 [-1, 1) の一様乱数の非対称行列です。狭義対角優位で A + Aᵀ が正定値になります。
// diagonalScale ≠ 1 では行ごとに 1〜diagonalScale 倍の尺度を掛けます（Jacobi 前処理の効果の確認用）。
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

// 対称行列 (B + Bᵀ)/2 + shift·I です（B は [-1, 1) の一様乱数）。shift が小さいと不定値になります。
template<class T>
DenseOperator<T> MakeRandomSymmetric(std::size_t size, std::uint32_t seed, double shift)
{
    std::mt19937 engine(seed);
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    DenseOperator<T> op = MakeDense<T>(size);
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = row; column < size; ++column)
        {
            const double value = distribution(engine) + (row == column ? shift : 0.0);
            op.At(row, column) = T(value);
            op.At(column, row) = T(value);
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

// 解法の報告とは独立に、double で ‖b − A·x‖ / ‖b‖（b = 0 は絶対値）を計算します。
template<class TOperator, class T>
double TrueRelativeResidual(const TOperator& op, const std::vector<T>& rhs, const std::vector<T>& solution)
{
    const std::size_t size = op.GetSize();
    std::vector<T> product(size);
    if (op.Apply(std::span<const T>(solution), std::span<T>(product)) == false)
    {
        return std::numeric_limits<double>::infinity();
    }
    double residual = 0.0;
    double norm = 0.0;
    for (std::size_t row = 0; row < size; ++row)
    {
        const double difference = static_cast<double>(rhs[row]) - static_cast<double>(product[row]);
        residual += difference * difference;
        norm += static_cast<double>(rhs[row]) * static_cast<double>(rhs[row]);
    }
    return norm == 0.0 ? std::sqrt(residual) : std::sqrt(residual / norm);
}

template<class T>
IterativeSolveOptions<T> MakeOptions(T tolerance, std::size_t maxIterations = 1000)
{
    IterativeSolveOptions<T> options;
    options.m_Tolerance = tolerance;
    options.m_MaxIterations = maxIterations;
    return options;
}

// m_FailAt 回目の Apply で false（または NaN の出力）を返す演算子です。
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

// m_FailAt 回目の呼出で false（または NaN の出力）を返す前処理です。それ以外は恒等写像です。
struct FailingPreconditioner
{
    std::size_t m_FailAt = 0;
    bool m_ReturnNaN = false;
    std::size_t* m_pCalls = nullptr;

    bool operator()(std::span<const double> input, std::span<double> output) const
    {
        ++*m_pCalls;
        if (*m_pCalls == m_FailAt)
        {
            if (m_ReturnNaN == true)
            {
                std::ranges::fill(output, std::numeric_limits<double>::quiet_NaN());
                return true;
            }
            return false;
        }
        std::ranges::copy(input, output.begin());
        return true;
    }
};

// 1 次元の上流移流＋拡散の三重対角（非対称）CSR です。対角優位で、Thomas 法の独立参照と比べます。
struct TridiagonalProblem
{
    std::vector<double> m_Lower;
    std::vector<double> m_Diagonal;
    std::vector<double> m_Upper;
    std::optional<SparseMatrix<double>> m_Matrix;
};

inline TridiagonalProblem MakeUpwindTridiagonal(std::size_t size, double diffusion, double advection)
{
    TridiagonalProblem problem;
    problem.m_Lower.assign(size, 0.0);
    problem.m_Diagonal.assign(size, 0.0);
    problem.m_Upper.assign(size, 0.0);
    std::vector<SparseMatrix<double>::Entry> entries;
    for (std::size_t i = 0; i < size; ++i)
    {
        problem.m_Diagonal[i] = 1.0 + 2.0 * diffusion + advection;
        if (i > 0)
        {
            problem.m_Lower[i] = -diffusion - advection;
            entries.push_back({ i, i - 1, problem.m_Lower[i] });
        }
        if (i + 1 < size)
        {
            problem.m_Upper[i] = -diffusion;
            entries.push_back({ i, i + 1, problem.m_Upper[i] });
        }
        entries.push_back({ i, i, problem.m_Diagonal[i] });
    }
    problem.m_Matrix = SparseMatrix<double>::FromCOO(size, size, entries);
    return problem;
}

// Thomas 法（三重対角の直接解）。対角優位なのでピボット不要です。
inline std::vector<double> SolveThomas(const TridiagonalProblem& problem, const std::vector<double>& rhs)
{
    const std::size_t size = rhs.size();
    std::vector<double> modifiedUpper(size);
    std::vector<double> modifiedRhs(size);
    std::vector<double> reference(size);
    modifiedUpper[0] = problem.m_Upper[0] / problem.m_Diagonal[0];
    modifiedRhs[0] = rhs[0] / problem.m_Diagonal[0];
    for (std::size_t i = 1; i < size; ++i)
    {
        const double denominator = problem.m_Diagonal[i] - problem.m_Lower[i] * modifiedUpper[i - 1];
        modifiedUpper[i] = problem.m_Upper[i] / denominator;
        modifiedRhs[i] = (rhs[i] - problem.m_Lower[i] * modifiedRhs[i - 1]) / denominator;
    }
    reference[size - 1] = modifiedRhs[size - 1];
    for (std::size_t i = size - 1; i-- > 0;)
    {
        reference[i] = modifiedRhs[i] - modifiedUpper[i] * reference[i + 1];
    }
    return reference;
}
}
