// Advanced Numerical ロードマップ AC02（ILU(0) / IC(0) 前処理）のテストです。
// ビルド: Math はヘッダー（.h + .inl）のみのため、このファイル単体でコンパイルします。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
// 閾値は実装前に固定し、失敗を隠すために緩めません。
#include "AdvancedCandidatesTestSupport.h"
#include "Raven/Math/Numerical/LinearAlgebra/BiCGStabSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/GmresSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/IncompleteFactorization.h"
#include <cstdlib>
#include <new>
using namespace Raven::math;
using namespace Raven::math::testing;

namespace
{
std::size_t g_AllocationCount = 0;
using Sparse = SparseMatrix<double>;

template<class T>
std::optional<SparseMatrix<T>> ToSparse(const DenseOperator<T>& op)
{
    std::vector<typename SparseMatrix<T>::Entry> entries;
    for (std::size_t row = 0; row < op.m_Size; ++row)
    {
        for (std::size_t column = 0; column < op.m_Size; ++column)
        {
            if (op.At(row, column) != T{})
            {
                entries.push_back({ row, column, op.At(row, column) });
            }
        }
    }
    return SparseMatrix<T>::FromCOO(op.m_Size, op.m_Size, entries);
}

// 2 次元 5 点差分の Poisson（width × width、Dirichlet、格子幅 1）です。SPD の M 行列で、ILU(0)/IC(0) は fill-in を捨てます。
// skew ≠ 0 では x 方向に上流の移流項を加えて非対称の M 行列にします。
Sparse MakePoisson2D(std::size_t width, double skew = 0.0)
{
    std::vector<Sparse::Entry> entries;
    for (std::size_t y = 0; y < width; ++y)
    {
        for (std::size_t x = 0; x < width; ++x)
        {
            const std::size_t row = x + width * y;
            entries.push_back({ row, row, 4.0 + skew });
            if (x > 0)
            {
                entries.push_back({ row, row - 1, -1.0 - skew });
            }
            if (x + 1 < width)
            {
                entries.push_back({ row, row + 1, -1.0 });
            }
            if (y > 0)
            {
                entries.push_back({ row, row - width, -1.0 });
            }
            if (y + 1 < width)
            {
                entries.push_back({ row, row + width, -1.0 });
            }
        }
    }
    return *Sparse::FromCOO(width * width, width * width, entries);
}

// CSR の (row, column) の値です。パターン外は 0 です。
template<class T>
T ValueAt(std::span<const std::size_t> offsets, std::span<const std::size_t> columns, std::span<const T> values,
    std::size_t row, std::size_t column)
{
    for (std::size_t entry = offsets[row]; entry < offsets[row + 1]; ++entry)
    {
        if (columns[entry] == column)
        {
            return values[entry];
        }
    }
    return T{};
}

// ILU(0) の性質: A のパターン上で (L·U)_ij = a_ij（Saad 第 2 版 §10.3.2）。最大の差を返します。
double IluPatternError(const Sparse& matrix, const IncompleteLU0<double>& factor)
{
    const auto offsets = factor.GetRowOffsets();
    const auto columns = factor.GetColumnIndices();
    const auto values = factor.GetValues();
    double maximum = 0.0;
    for (std::size_t row = 0; row < matrix.GetSize(); ++row)
    {
        for (std::size_t entry = offsets[row]; entry < offsets[row + 1]; ++entry)
        {
            const std::size_t column = columns[entry];
            // (L·U)_ij = Σ_k l_ik·u_kj（l_ii = 1、k ≤ min(i, j)）。
            double sum = 0.0;
            for (std::size_t k = 0; k <= std::min(row, column); ++k)
            {
                const double lower = k == row ? 1.0 : ValueAt<double>(offsets, columns, values, row, k);
                const double upper = ValueAt<double>(offsets, columns, values, k, column);
                sum += lower * upper;
            }
            const double expected = ValueAt<double>(matrix.GetRowOffsets(), matrix.GetColumnIndices(), matrix.GetValues(), row, column);
            maximum = std::max(maximum, std::abs(sum - expected));
        }
    }
    return maximum;
}

// IC(0) の性質: A の下三角パターン上で (L·Lᵀ)_ij = a_ij。最大の差を返します。
double IcPatternError(const Sparse& matrix, const IncompleteCholesky0<double>& factor)
{
    const auto offsets = factor.GetRowOffsets();
    const auto columns = factor.GetColumnIndices();
    const auto values = factor.GetValues();
    double maximum = 0.0;
    for (std::size_t row = 0; row < matrix.GetSize(); ++row)
    {
        for (std::size_t entry = offsets[row]; entry < offsets[row + 1]; ++entry)
        {
            const std::size_t column = columns[entry];
            double sum = 0.0;
            for (std::size_t k = 0; k <= column; ++k)
            {
                sum += ValueAt<double>(offsets, columns, values, row, k) * ValueAt<double>(offsets, columns, values, column, k);
            }
            const double expected = ValueAt<double>(matrix.GetRowOffsets(), matrix.GetColumnIndices(), matrix.GetValues(), row, column);
            maximum = std::max(maximum, std::abs(sum - expected));
        }
    }
    return maximum;
}

void TestTridiagonalIsExact()
{
    // 三重対角は fill-in が生じないため、ILU(0) は完全な LU で、適用は A⁻¹ と一致します（Thomas 法と差 1e-12）。
    constexpr std::size_t size = 200;
    const auto problem = MakeUpwindTridiagonal(size, 1.0, 3.0);
    const auto rhs = MakeRandomVector<double>(size, 50);
    const auto reference = SolveThomas(problem, rhs);
    const auto ilu = IncompleteLU0<double>::FromMatrix(*problem.m_Matrix);
    Check(ilu.has_value() == true, "tridiagonal ILU(0): created");
    std::vector<double> applied(size);
    Check((*ilu)(rhs, applied) == true && MaxDifference(applied, reference) <= 1e-12, "tridiagonal ILU(0): equals direct solve");
    // 前処理が厳密な逆なので、右前処理付き GMRES・BiCGSTAB は 1 反復で収束します。
    std::vector<double> solution(size, 0.0);
    GmresWorkspace<double> gmresWorkspace;
    GmresOptions<double> gmresOptions;
    gmresOptions.m_Base = MakeOptions(1e-12);
    const auto gmres = SolveMatrixFreePreconditionedGMRES<double>(*problem.m_Matrix, rhs, solution, *ilu, gmresWorkspace, gmresOptions);
    Check(gmres.m_Status == MatrixFreeStatus::Converged && gmres.m_Iterations == 1, "tridiagonal ILU(0): GMRES one step");
    std::ranges::fill(solution, 0.0);
    BiCGStabWorkspace<double> bicgstabWorkspace;
    const auto bicgstab = SolveMatrixFreePreconditionedBiCGSTAB<double>(*problem.m_Matrix, rhs, solution, *ilu, bicgstabWorkspace, MakeOptions(1e-12));
    Check(bicgstab.m_Status == MatrixFreeStatus::Converged && bicgstab.m_Iterations == 1, "tridiagonal ILU(0): BiCGSTAB one step");

    // 対称三重対角（SPD）の IC(0) は完全な Cholesky で、PCG は 1 反復で収束します。
    const auto symmetric = MakeUpwindTridiagonal(size, 1.0, 0.0);
    const auto symmetricReference = SolveThomas(symmetric, rhs);
    const auto ic = IncompleteCholesky0<double>::FromMatrix(*symmetric.m_Matrix);
    Check(ic.has_value() == true, "tridiagonal IC(0): created");
    Check((*ic)(rhs, applied) == true && MaxDifference(applied, symmetricReference) <= 1e-12, "tridiagonal IC(0): equals direct solve");
    std::ranges::fill(solution, 0.0);
    const auto pcg = SolveMatrixFreePCG<double>(*symmetric.m_Matrix, rhs, solution, *ic, MakeOptions(1e-12));
    Check(pcg.m_Status == MatrixFreeStatus::Converged && pcg.m_Iterations == 1, "tridiagonal IC(0): PCG one step");
}

void TestDensePatternIsFullFactorization()
{
    // 全要素が非零の対角優位行列では、ILU(0) はピボットなしの完全 LU で、適用は LU 参照の解と一致します（差 1e-12）。
    constexpr std::size_t size = 8;
    const auto op = MakeRandomNonsymmetric<double>(size, 3);
    const auto matrix = ToSparse(op);
    const auto rhs = MakeRandomVector<double>(size, 4);
    const auto reference = SolveReference<size>(op, rhs);
    const auto ilu = IncompleteLU0<double>::FromMatrix(*matrix);
    std::vector<double> applied(size);
    Check(ilu.has_value() == true && (*ilu)(rhs, applied) == true && MaxDifference(applied, *reference) <= 1e-12, "dense ILU(0): equals LU solve");
    // 全要素が非零の SPD 行列（Bᵀ·B + n·I）では IC(0) は完全 Cholesky です。
    auto spd = MakeDense<double>(size);
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            double sum = row == column ? double(size) : 0.0;
            for (std::size_t k = 0; k < size; ++k)
            {
                sum += op.At(k, row) * op.At(k, column);
            }
            spd.At(row, column) = sum;
        }
    }
    const auto spdReference = SolveReference<size>(spd, rhs);
    const auto ic = IncompleteCholesky0<double>::FromMatrix(*ToSparse(spd));
    Check(ic.has_value() == true && (*ic)(rhs, applied) == true && MaxDifference(applied, *spdReference) <= 1e-12, "dense IC(0): equals LU solve");
}

void TestPatternProperty()
{
    // 2D Poisson（fill-in を捨てる）で、パターン上の積が A と一致すること（差 1e-12）。
    const Sparse symmetric = MakePoisson2D(8);
    const auto ic = IncompleteCholesky0<double>::FromMatrix(symmetric);
    Check(ic.has_value() == true && IcPatternError(symmetric, *ic) <= 1e-12, "IC(0): (L L^T)_ij = a_ij on pattern");
    const auto iluSymmetric = IncompleteLU0<double>::FromMatrix(symmetric);
    Check(iluSymmetric.has_value() == true && IluPatternError(symmetric, *iluSymmetric) <= 1e-12, "ILU(0): (L U)_ij = a_ij on pattern (symmetric)");
    const Sparse nonsymmetric = MakePoisson2D(8, 2.0);
    const auto ilu = IncompleteLU0<double>::FromMatrix(nonsymmetric);
    Check(ilu.has_value() == true && IluPatternError(nonsymmetric, *ilu) <= 1e-12, "ILU(0): (L U)_ij = a_ij on pattern (nonsymmetric)");
    // パターン外の fill-in を捨てるため、2D Poisson では完全 LU ではありません（適用は A⁻¹ と異なる）。
    std::vector<double> rhs = MakeRandomVector<double>(symmetric.GetSize(), 5);
    std::vector<double> applied(rhs.size());
    std::vector<double> product(rhs.size());
    const bool isApplied = (*ilu)(rhs, applied) == true && nonsymmetric.Apply(applied, product) == true;
    Check(isApplied == true && MaxDifference(product, rhs) > 1e-6, "ILU(0): incomplete on 2D Poisson");
}

void TestFailures()
{
    // 非正方。
    std::vector<Sparse::Entry> rectangular = { { 0, 0, 1.0 }, { 1, 1, 1.0 } };
    const auto wide = Sparse::FromCOO(2, 3, rectangular);
    Check(IncompleteLU0<double>::FromMatrix(*wide).has_value() == false && IncompleteCholesky0<double>::FromMatrix(*wide).has_value() == false, "rectangular: nullopt");
    // 対角の欠落（値 0 の対角は SparseMatrix が除くため欠落と同じ）。
    const auto missing = ToSparse(MakeDenseFromRows<double>(2, { 0.0, 1.0, 1.0, 2.0 }));
    Check(IncompleteLU0<double>::FromMatrix(*missing).has_value() == false && IncompleteCholesky0<double>::FromMatrix(*missing).has_value() == false, "missing diagonal: nullopt");
    // ILU(0) の零ピボット: [[1, 1], [1, 1]] で u₂₂ = 1 − 1·1 = 0 です。
    const auto singular = ToSparse(MakeDenseFromRows<double>(2, { 1.0, 1.0, 1.0, 1.0 }));
    Check(IncompleteLU0<double>::FromMatrix(*singular).has_value() == false, "ILU(0) zero pivot: nullopt");
    // IC(0) の非正ピボット: 不定値 [[1, 2], [2, 1]] で l₂₂² = 1 − 4 < 0、負の対角 [[−1]] も失敗です。
    const auto indefinite = ToSparse(MakeDenseFromRows<double>(2, { 1.0, 2.0, 2.0, 1.0 }));
    Check(IncompleteCholesky0<double>::FromMatrix(*indefinite).has_value() == false, "IC(0) indefinite: nullopt");
    const auto negative = ToSparse(MakeDenseFromRows<double>(1, { -1.0 }));
    Check(IncompleteCholesky0<double>::FromMatrix(*negative).has_value() == false, "IC(0) negative diagonal: nullopt");
    // ILU(0) は不定値でもピボットが非零なら作れます（[[1, 2], [2, 1]] は u₂₂ = −3）。
    Check(IncompleteLU0<double>::FromMatrix(*indefinite).has_value() == true, "ILU(0) indefinite nonzero pivots: created");
    // 適用時の寸法不一致は false です。
    const auto ilu = IncompleteLU0<double>::FromMatrix(MakePoisson2D(3));
    const auto ic = IncompleteCholesky0<double>::FromMatrix(MakePoisson2D(3));
    std::vector<double> input(9, 1.0);
    std::vector<double> shortOutput(8);
    Check((*ilu)(input, shortOutput) == false && (*ic)(input, shortOutput) == false, "apply size mismatch: false");
    // 空の行列は空の前処理になります。
    const auto empty = Sparse::FromCOO(0, 0, {});
    const auto emptyIlu = IncompleteLU0<double>::FromMatrix(*empty);
    const auto emptyIc = IncompleteCholesky0<double>::FromMatrix(*empty);
    Check(emptyIlu.has_value() == true && emptyIlu->GetSize() == 0 && emptyIc.has_value() == true && emptyIc->GetSize() == 0, "empty matrix: empty factor");
}

void TestPreconditionerEffect()
{
    // 2D Poisson 32×32 で IC(0)-PCG は Jacobi-PCG より反復が少なく、ILU(0)-GMRES / BiCGSTAB も Jacobi より少ないこと。
    const Sparse symmetric = MakePoisson2D(32);
    const std::size_t size = symmetric.GetSize();
    const auto rhs = MakeRandomVector<double>(size, 7);
    std::vector<double> diagonal(size);
    Check(symmetric.GetDiagonal(diagonal) == true, "Poisson diagonal");
    const auto jacobi = MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    const auto ic = IncompleteCholesky0<double>::FromMatrix(symmetric);
    std::vector<double> solution(size, 0.0);
    const auto jacobiResult = SolveMatrixFreePCG<double>(symmetric, rhs, solution, *jacobi, MakeOptions(1e-10));
    std::ranges::fill(solution, 0.0);
    const auto icResult = SolveMatrixFreePCG<double>(symmetric, rhs, solution, *ic, MakeOptions(1e-10));
    Check(jacobiResult.m_Status == MatrixFreeStatus::Converged && icResult.m_Status == MatrixFreeStatus::Converged &&
        icResult.m_Iterations < jacobiResult.m_Iterations, "IC(0)-PCG: fewer iterations than Jacobi-PCG");
    Check(TrueRelativeResidual(symmetric, rhs, solution) <= 1e-10, "IC(0)-PCG: true residual");

    const Sparse nonsymmetric = MakePoisson2D(32, 2.0);
    std::vector<double> nonsymmetricDiagonal(size);
    Check(nonsymmetric.GetDiagonal(nonsymmetricDiagonal) == true, "nonsymmetric diagonal");
    const auto nonsymmetricJacobi = MatrixFreeJacobi<double>::FromDiagonal(nonsymmetricDiagonal);
    const auto ilu = IncompleteLU0<double>::FromMatrix(nonsymmetric);
    GmresWorkspace<double> gmresWorkspace;
    GmresOptions<double> gmresOptions;
    gmresOptions.m_Base = MakeOptions(1e-10);
    gmresOptions.m_Restart = 20;
    std::ranges::fill(solution, 0.0);
    const auto gmresJacobi = SolveMatrixFreePreconditionedGMRES<double>(nonsymmetric, rhs, solution, *nonsymmetricJacobi, gmresWorkspace, gmresOptions);
    std::ranges::fill(solution, 0.0);
    const auto gmresIlu = SolveMatrixFreePreconditionedGMRES<double>(nonsymmetric, rhs, solution, *ilu, gmresWorkspace, gmresOptions);
    Check(gmresJacobi.m_Status == MatrixFreeStatus::Converged && gmresIlu.m_Status == MatrixFreeStatus::Converged &&
        gmresIlu.m_Iterations < gmresJacobi.m_Iterations, "ILU(0)-GMRES: fewer iterations than Jacobi");
    BiCGStabWorkspace<double> bicgstabWorkspace;
    std::ranges::fill(solution, 0.0);
    const auto bicgstabJacobi = SolveMatrixFreePreconditionedBiCGSTAB<double>(nonsymmetric, rhs, solution, *nonsymmetricJacobi, bicgstabWorkspace, MakeOptions(1e-10));
    std::ranges::fill(solution, 0.0);
    const auto bicgstabIlu = SolveMatrixFreePreconditionedBiCGSTAB<double>(nonsymmetric, rhs, solution, *ilu, bicgstabWorkspace, MakeOptions(1e-10));
    Check(bicgstabJacobi.m_Status == MatrixFreeStatus::Converged && bicgstabIlu.m_Status == MatrixFreeStatus::Converged &&
        bicgstabIlu.m_Iterations < bicgstabJacobi.m_Iterations, "ILU(0)-BiCGSTAB: fewer iterations than Jacobi");
    Check(TrueRelativeResidual(nonsymmetric, rhs, solution) <= 1e-10, "ILU(0)-BiCGSTAB: true residual");
}

void TestFloat()
{
    // float の三重対角: 完全分解なので、適用は double の Thomas 解と相対 1e-5 以内です。
    constexpr std::size_t size = 50;
    std::vector<SparseMatrix<float>::Entry> entries;
    for (std::size_t i = 0; i < size; ++i)
    {
        entries.push_back({ i, i, 4.0F });
        if (i > 0)
        {
            entries.push_back({ i, i - 1, -2.0F });
        }
        if (i + 1 < size)
        {
            entries.push_back({ i, i + 1, -1.0F });
        }
    }
    const auto matrix = SparseMatrix<float>::FromCOO(size, size, entries);
    TridiagonalProblem reference;
    reference.m_Lower.assign(size, -2.0);
    reference.m_Diagonal.assign(size, 4.0);
    reference.m_Upper.assign(size, -1.0);
    const auto rhsFloat = MakeRandomVector<float>(size, 8);
    const std::vector<double> rhs(rhsFloat.begin(), rhsFloat.end());
    const auto expected = SolveThomas(reference, rhs);
    const auto ilu = IncompleteLU0<float>::FromMatrix(*matrix);
    std::vector<float> applied(size);
    Check(ilu.has_value() == true && (*ilu)(rhsFloat, applied) == true && MaxDifference(applied, expected) <= 1e-5, "float ILU(0): matches double reference");
}

void TestApplyAllocatesNothing()
{
    const Sparse matrix = MakePoisson2D(16);
    const auto ilu = IncompleteLU0<double>::FromMatrix(matrix);
    const auto ic = IncompleteCholesky0<double>::FromMatrix(matrix);
    const auto rhs = MakeRandomVector<double>(matrix.GetSize(), 9);
    std::vector<double> first(rhs.size());
    std::vector<double> second(rhs.size());
    const std::size_t before = g_AllocationCount;
    const bool isApplied = (*ilu)(rhs, first) == true && (*ilu)(rhs, second) == true && (*ic)(rhs, first) == true && (*ic)(rhs, second) == true;
    Check(isApplied == true && g_AllocationCount == before, "apply: no allocation");
    Check(first == second, "apply: deterministic");
    // 保持容量: ILU(0) は CSR 全体と対角位置、IC(0) は下三角だけです。
    Check(ic->GetStorageBytes() < ilu->GetStorageBytes(), "storage: IC(0) keeps only the lower triangle");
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
    TestTridiagonalIsExact();
    TestDensePatternIsFullFactorization();
    TestPatternProperty();
    TestFailures();
    TestPreconditionerEffect();
    TestFloat();
    TestApplyAllocatesNothing();
    return Report("AdvancedCandidatesIncompleteFactorizationTests");
}
