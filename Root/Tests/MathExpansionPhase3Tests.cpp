#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <memory>
#include <numeric>
#include <string_view>

namespace
{
using namespace Raven::math;

int g_Failures = 0;

void Check(bool isValid, const char* pDescription)
{
    if (isValid == false)
    {
        ++g_Failures;
        std::fprintf(stderr, "Math expansion phase 3 failed: %s\n", pDescription);
    }
}

template<std::floating_point T, std::size_t N>
bool Near(const DenseVector<T, N>& actual, const DenseVector<T, N>& expected)
{
    constexpr T tolerance = T{1024} * std::numeric_limits<T>::epsilon();
    for (std::size_t i = 0; i < N; ++i)
    {
        if ((std::abs(actual[i] - expected[i]) <= tolerance) == false)
        {
            return false;
        }
    }
    return true;
}

template<std::floating_point T>
struct Stencil
{
    std::size_t GetSize() const
    {
        return 3;
    }

    bool Apply(std::span<const T> input, std::span<T> output) const
    {
        output[0] = T{4} * input[0] - input[1];
        output[1] = T{5} * input[1] - input[0] - input[2];
        output[2] = T{6} * input[2] - input[1];
        return true;
    }
};

template<std::floating_point T>
void TestSparseSolve()
{
    using Sparse = SparseMatrix<T>;
    using Entry = typename Sparse::Entry;
    const std::array entries{
        Entry{2, 2, 6}, Entry{0, 1, -1}, Entry{1, 1, 5}, Entry{1, 2, -1},
        Entry{0, 0, 1}, Entry{0, 2, 2}, Entry{2, 1, -1}, Entry{1, 0, -1},
        Entry{0, 0, 3}, Entry{0, 2, -2}};
    const auto matrix = Sparse::FromCOO(3, 3, entries);
    const DenseMatrix<T, 3> dense{{{4, -1, 0}, {-1, 5, -1}, {0, -1, 6}}};
    const DenseVector<T, 3> expected{1, -2, 3};
    const auto rhs = DenseMultiply(dense, expected);
    Check(matrix.has_value(), "CSR construction");
    if (matrix.has_value() == false)
    {
        return;
    }
    const std::array<std::size_t, 4> rowOffsets{0, 2, 5, 7};
    Check(matrix->GetValues().size() == 7 && std::ranges::equal(matrix->GetRowOffsets(), rowOffsets),
          "CSR duplicate aggregation and zero removal");
    DenseVector<T, 3> output{};
    Check(matrix->Apply(expected, output) && Near(output, rhs), "CSR matches dense multiplication");
    Check(matrix->Apply(output, output) == false, "CSR rejects overlap");
    Check(matrix->GetDiagonal(output) && Near(output, DenseVector<T, 3>{4, 5, 6}), "CSR diagonal");
    const auto jacobi = MatrixFreeJacobi<T>::FromDiagonal(output);
    const IterativeSolveOptions<T> options{T{32} * std::numeric_limits<T>::epsilon(), 32};
    output.fill(T{});
    const auto cg = SolveMatrixFreeCG<T>(Stencil<T>{}, rhs, output, options);
    const auto denseCg = SolveConjugateGradient(dense, rhs, DenseVector<T, 3>{}, options);
    Check(cg.m_Status == MatrixFreeStatus::Converged && denseCg.m_Converged &&
          Near(output, denseCg.m_Solution) && Near(output, expected), "matrix-free CG matches dense CG");
    output.fill(T{});
    Check(jacobi.has_value(), "Jacobi construction");
    if (jacobi.has_value())
    {
        const auto pcg = SolveMatrixFreePCG<T>(*matrix, rhs, output, *jacobi, options);
        Check(pcg.m_Status == MatrixFreeStatus::Converged && Near(output, expected) &&
              pcg.m_RelativeResidual <= options.m_Tolerance, "CSR PCG true residual");
    }
    output.fill(T{});
    const auto limited = SolveMatrixFreeCG<T>(*matrix, rhs, output, IterativeSolveOptions<T>{options.m_Tolerance, 1});
    const auto image = DenseMultiply(dense, output);
    DenseVector<T, 3> residual{};
    for (std::size_t i = 0; i < residual.size(); ++i)
    {
        residual[i] = rhs[i] - image[i];
    }
    Check(limited.m_Status == MatrixFreeStatus::IterationLimit && limited.m_Iterations == 1 &&
          std::abs(limited.m_RelativeResidual - DenseNorm2(residual) / DenseNorm2(rhs)) <= options.m_Tolerance,
          "limit reports independently measured residual");
    const auto indefinite = Sparse::FromCOO(1, 1, std::array{Entry{0, 0, -1}});
    std::array<T, 1> scalarSolution{};
    const std::array<T, 1> scalarRhs{1};
    Check(indefinite.has_value() &&
          SolveMatrixFreeCG<T>(*indefinite, scalarRhs, scalarSolution).m_Status == MatrixFreeStatus::Breakdown,
          "CG rejects nonpositive curvature");
    Check(Sparse::FromCOO(3, 3, std::array{Entry{3, 0, 1}}).has_value() == false &&
          Sparse::FromCOO(3, 3, std::array{Entry{1, 0, std::numeric_limits<T>::infinity()}}).has_value() == false &&
          MatrixFreeJacobi<T>::FromDiagonal(std::array<T, 1>{}).has_value() == false &&
          SolveMatrixFreeCG<T>(*matrix, output, output).m_Status == MatrixFreeStatus::InvalidInput,
          "invalid sparse, preconditioner, and solver input");
    const auto rectangular = Sparse::FromCOO(3, 2, {});
    Check(rectangular.has_value() &&
          SolveMatrixFreeCG<T>(*rectangular, rhs, output).m_Status == MatrixFreeStatus::OperatorFailure,
          "operator failure is reported");
    output = expected;
    const auto initial = SolveMatrixFreeCG<T>(*matrix, rhs, output, IterativeSolveOptions<T>{options.m_Tolerance, 0});
    Check(initial.m_Status == MatrixFreeStatus::Converged && initial.m_Iterations == 0,
          "exact initial solution needs no iterations");
}

template<std::floating_point T>
void TestBlockAndAD()
{
    using Sparse = BlockSparseMatrix<T>;
    using Entry = typename Sparse::Entry;
    const auto identity = Matrix<T, 3>::Identity();
    const std::array entries{Entry{0, 0, identity}, Entry{0, 0, identity}, Entry{0, 1, identity},
        Entry{1, 0, identity}, Entry{1, 1, identity * T{3}}};
    const auto block = Sparse::FromCOO(2, 2, entries);
    const DenseMatrix<T, 6> dense{{{2, 0, 0, 1, 0, 0}, {0, 2, 0, 0, 1, 0}, {0, 0, 2, 0, 0, 1},
        {1, 0, 0, 3, 0, 0}, {0, 1, 0, 0, 3, 0}, {0, 0, 1, 0, 0, 3}}};
    const DenseVector<T, 6> input{1, 2, 3, 4, 5, 6};
    DenseVector<T, 6> output{};
    Check(block.has_value() && block->GetSize() == 6 && block->GetValues().size() == 4 &&
          block->Apply(input, output) && Near(output, DenseMultiply(dense, input)), "3x3 block SpMV");
    Check(block.has_value() && block->GetDiagonal(output) &&
          Near(output, DenseVector<T, 6>{2, 2, 2, 3, 3, 3}), "block scalar diagonal");
    const auto rectangular = Sparse::FromCOO(1, 2, std::array{
        Entry{0, 1, Matrix<T, 3>{1, 2, 3, 4, 5, 6, 7, 8, 9}}});
    DenseVector<T, 3> blockOutput{};
    Check(rectangular.has_value() && rectangular->GetColumnCount() == 6 && rectangular->Apply(input, blockOutput) &&
          Near(blockOutput, DenseVector<T, 3>{32, 77, 122}) && rectangular->GetDiagonal(blockOutput) == false,
          "rectangular block SpMV keeps block row and column order");

    const auto function = [](const auto& x) { return x[0] * x[0] * x[1] + x[1] * x[1] * x[1]; };
    const DenseVector<T, 2> x{2, 3};
    const DenseVector<T, 2> direction{4, -1};
    const auto product = AutoHessianVectorProduct(function, x, direction);
    Check(Near(product, DenseVector<T, 2>{20, -2}) &&
          Near(product, DenseMultiply(AutoHessian(function, x), direction)), "matrix-free Hessian-vector product");
}

template<class TMultiply>
double Measure(TMultiply multiply, DenseVector<double, 512> input)
{
    using Clock = std::chrono::steady_clock;
    std::array<double, 5> times{};
    multiply(input);
    for (double& time : times)
    {
        double checksum = 0;
        const auto start = Clock::now();
        for (int sample = 0; sample < 128; ++sample)
        {
            input[0] = static_cast<double>(sample);
            checksum += multiply(input);
        }
        time = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        if (checksum != 8256.0)
        {
            Check(false, "benchmark checksum");
        }
    }
    std::ranges::sort(times);
    return times[times.size() / 2];
}

void Benchmark()
{
    constexpr std::size_t size = 512;
    using Sparse = SparseMatrix<double>;
    auto dense = std::make_unique<DenseMatrix<double, size>>();
    std::vector<Sparse::Entry> entries;
    for (std::size_t row = 0; row < size; ++row)
    {
        (*dense)[row][row] = 2;
        entries.push_back({row, row, 2});
        if (row > 0)
        {
            (*dense)[row][row - 1] = -1;
            (*dense)[row - 1][row] = -1;
            entries.push_back({row, row - 1, -1});
            entries.push_back({row - 1, row, -1});
        }
    }
    const auto sparse = Sparse::FromCOO(size, size, entries);
    if (sparse.has_value() == false)
    {
        Check(false, "benchmark CSR");
        return;
    }
    DenseVector<double, size> input{};
    input.fill(1);
    DenseVector<double, size> output{};
    const double denseTime = Measure([&](const auto& values)
    {
        const auto result = DenseMultiply(*dense, values);
        return std::accumulate(result.begin(), result.end(), 0.0);
    }, input);
    const double sparseTime = Measure([&](const auto& values)
    {
        return sparse->Apply(values, output) ? std::accumulate(output.begin(), output.end(), 0.0) :
            std::numeric_limits<double>::quiet_NaN();
    }, input);
    std::printf("SpMV %zu rows, 128 multiplies, median of 5: dense %.3f ms (%zu B), CSR %.3f ms (%zu B)\n",
        size, denseTime, sizeof(*dense), sparseTime, sparse->GetStorageBytes());
}
}

int main(int argc, const char* const* argv)
{
    TestSparseSolve<float>();
    TestSparseSolve<double>();
    TestBlockAndAD<float>();
    TestBlockAndAD<double>();
    if (argc > 1 && std::string_view{argv[1]} == "--benchmark")
    {
        Benchmark();
    }
    if (g_Failures == 0)
    {
        std::puts("Math expansion phase 3 tests passed");
    }
    return g_Failures == 0 ? 0 : 1;
}
