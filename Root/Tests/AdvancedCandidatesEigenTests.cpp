// Advanced Numerical ロードマップ AC06（Lanczos）・AC07（Arnoldi）の疎固有値のテストです。
// ビルド: Math はヘッダー（.h + .inl）のみのため、このファイル単体でコンパイルします。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
// 閾値は実装前に固定し、失敗を隠すために緩めません。
// 独立参照: 固有値を指定して作った行列（Householder 鏡映による相似変換）、解析解のある三重対角 Toeplitz と
// その Kronecker 和、既存の固定次元 Jacobi 固有値分解（DenseEigen.h）です。
#include "AdvancedCandidatesTestSupport.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseEigen.h"
#include "Raven/Math/Numerical/LinearAlgebra/LanczosEigenSolver.h"
#include <cstdlib>
#include <new>
#include <numbers>
using namespace Raven::math;
using namespace Raven::math::testing;

namespace
{
std::size_t g_AllocationCount = 0;

// 対称直交の Householder 鏡映 Q = I − 2uuᵀ/‖u‖² で A = Q·diag(λ)·Q を作ります（固有ベクトルは Q の列）。
// 丸めで生じる非対称を (A + Aᵀ)/2 で除きます。
struct KnownSymmetric
{
    DenseOperator<double> m_Operator;
    std::vector<double> m_Reflection;  // Q（行優先）。列 i が固有値 λ_i の固有ベクトルです。
};

KnownSymmetric MakeKnownSymmetric(const std::vector<double>& eigenvalues, std::uint32_t seed)
{
    const std::size_t size = eigenvalues.size();
    const auto direction = MakeRandomVector<double>(size, seed);
    double norm = 0.0;
    for (const double value : direction)
    {
        norm += value * value;
    }
    KnownSymmetric known{ MakeDense<double>(size), std::vector<double>(size * size) };
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            known.m_Reflection[row * size + column] = (row == column ? 1.0 : 0.0) - 2.0 * direction[row] * direction[column] / norm;
        }
    }
    // Q·diag(λ)·Q の (r, c) 成分は Σ_k Q[r][k]·λ_k·Q[k][c]。Q は鏡映なので O(n) で計算できる形にせず、素直に O(n³) で作ります。
    std::vector<double> full(size * size, 0.0);
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            double sum = 0.0;
            for (std::size_t k = 0; k < size; ++k)
            {
                sum += known.m_Reflection[row * size + k] * eigenvalues[k] * known.m_Reflection[k * size + column];
            }
            full[row * size + column] = sum;
        }
    }
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            known.m_Operator.At(row, column) = 0.5 * (full[row * size + column] + full[column * size + row]);
        }
    }
    return known;
}

// 3 点ステンシルの三重対角 Toeplitz（n 次元）の Kronecker 和（dimensions 次元、各軸 width 点、Dirichlet 外周）です。
// lower = upper で対称。固有値は Σ_axis (diagonal + 2√(lower·upper)·cos(π·j/(width + 1)))（lower·upper > 0）。
struct StencilOperator
{
    std::size_t m_Width = 0;
    std::size_t m_Dimensions = 1;
    double m_Lower = 0.0;
    double m_Diagonal = 0.0;
    double m_Upper = 0.0;

    std::size_t GetSize() const
    {
        std::size_t size = 1;
        for (std::size_t axis = 0; axis < m_Dimensions; ++axis)
        {
            size *= m_Width;
        }
        return size;
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        if (input.size() != GetSize() || output.size() != GetSize())
        {
            return false;
        }
        for (std::size_t cell = 0; cell < GetSize(); ++cell)
        {
            double sum = double(m_Dimensions) * m_Diagonal * input[cell];
            std::size_t stride = 1;
            for (std::size_t axis = 0; axis < m_Dimensions; ++axis)
            {
                const std::size_t coordinate = (cell / stride) % m_Width;
                if (coordinate > 0)
                {
                    sum += m_Lower * input[cell - stride];
                }
                if (coordinate + 1 < m_Width)
                {
                    sum += m_Upper * input[cell + stride];
                }
                stride *= m_Width;
            }
            output[cell] = sum;
        }
        return true;
    }

    // 全固有値を昇順で返します。
    std::vector<double> Eigenvalues() const
    {
        std::vector<double> oneDimensional(m_Width);
        for (std::size_t j = 1; j <= m_Width; ++j)
        {
            oneDimensional[j - 1] = m_Diagonal + 2.0 * std::sqrt(m_Lower * m_Upper) * std::cos(std::numbers::pi * double(j) / double(m_Width + 1));
        }
        std::vector<double> values = { 0.0 };
        for (std::size_t axis = 0; axis < m_Dimensions; ++axis)
        {
            std::vector<double> next;
            for (const double base : values)
            {
                for (const double value : oneDimensional)
                {
                    next.push_back(base + value);
                }
            }
            values = std::move(next);
        }
        std::ranges::sort(values);
        return values;
    }
};

template<class T>
LanczosOptions<T> MakeLanczosOptions(LanczosTarget target, T tolerance, std::size_t basisSize = 0, std::size_t maxRestarts = 1000)
{
    LanczosOptions<T> options;
    options.m_Target = target;
    options.m_Tolerance = tolerance;
    options.m_BasisSize = basisSize;
    options.m_MaxRestarts = maxRestarts;
    return options;
}

// 解法の報告とは独立に、double で max_i ‖A·y_i − θ_i·y_i‖ を計算します（y_i の正規化も確かめます）。
template<class TOperator, class T>
double MaxEigenResidual(const TOperator& op, std::span<const T> values, std::span<const T> vectors)
{
    const std::size_t size = op.GetSize();
    std::vector<T> product(size);
    double maximum = 0.0;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        const auto vector = vectors.subspan(i * size, size);
        if (op.Apply(vector, std::span<T>(product)) == false)
        {
            return std::numeric_limits<double>::infinity();
        }
        double residual = 0.0;
        double norm = 0.0;
        for (std::size_t r = 0; r < size; ++r)
        {
            const double difference = double(product[r]) - double(values[i]) * double(vector[r]);
            residual += difference * difference;
            norm += double(vector[r]) * double(vector[r]);
        }
        if (std::abs(norm - 1.0) > 1e-6)
        {
            return std::numeric_limits<double>::infinity();
        }
        maximum = std::max(maximum, std::sqrt(residual));
    }
    return maximum;
}

// max |(YᵀY − I)_ij|（返した固有ベクトルの正規直交性）。
template<class T>
double OrthonormalityError(std::span<const T> vectors, std::size_t size, std::size_t count)
{
    double maximum = 0.0;
    for (std::size_t i = 0; i < count; ++i)
    {
        for (std::size_t j = 0; j < count; ++j)
        {
            double dot = 0.0;
            for (std::size_t r = 0; r < size; ++r)
            {
                dot += double(vectors[i * size + r]) * double(vectors[j * size + r]);
            }
            maximum = std::max(maximum, std::abs(dot - (i == j ? 1.0 : 0.0)));
        }
    }
    return maximum;
}

// ---- Lanczos ----

void TestLanczosKnownSpectrum()
{
    // n = 60、固有値 −29.5, −28.5, …, 29.5（等間隔、不定値）。両端の k = 4 を求め、指定した固有値（差 1e-10·scale）と
    // 固有ベクトル（|yᵀq| ≥ 1 − 1e-10）に一致し、真の相対残差 ≤ 1e-11 であること。
    constexpr std::size_t size = 60;
    std::vector<double> eigenvalues(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        eigenvalues[i] = double(i) - 29.5;
    }
    const auto known = MakeKnownSymmetric(eigenvalues, 11);
    for (const LanczosTarget target : { LanczosTarget::Largest, LanczosTarget::Smallest })
    {
        constexpr std::size_t count = 4;
        std::vector<double> values(count);
        std::vector<double> vectors(size * count);
        LanczosWorkspace<double> workspace;
        const auto result = SolveLanczosEigen<double>(known.m_Operator, values, vectors, workspace, MakeLanczosOptions(target, 1e-11));
        const bool isLargest = target == LanczosTarget::Largest;
        double valueError = 0.0;
        double vectorError = 0.0;
        for (std::size_t i = 0; i < count; ++i)
        {
            const std::size_t index = isLargest == true ? size - 1 - i : i;
            valueError = std::max(valueError, std::abs(values[i] - eigenvalues[index]));
            double dot = 0.0;
            for (std::size_t r = 0; r < size; ++r)
            {
                dot += vectors[i * size + r] * known.m_Reflection[r * size + index];
            }
            vectorError = std::max(vectorError, 1.0 - std::abs(dot));
        }
        const char* name = isLargest == true ? "Lanczos largest" : "Lanczos smallest";
        Check(result.m_Status == MatrixFreeStatus::Converged && result.m_MaxRelativeResidual <= 1e-11, name);
        Check(valueError <= 1e-10 * result.m_NormEstimate && vectorError <= 1e-10, "Lanczos: matches known eigenpairs");
        Check(std::abs(MaxEigenResidual(known.m_Operator, std::span<const double>(values), std::span<const double>(vectors)) / result.m_NormEstimate -
            result.m_MaxRelativeResidual) <= 1e-12, "Lanczos: reported residual is true value");
    }
}

void TestLanczosRestarts()
{
    // 1 次元 Poisson（n = 200）の最大 3 個を基底 m = 10 で求めます。再始動が必要で（Restarts > 0）、解析解と差 1e-9 です。
    const StencilOperator op{ 200, 1, -1.0, 2.0, -1.0 };
    const auto analytic = op.Eigenvalues();
    constexpr std::size_t count = 3;
    std::vector<double> values(count);
    std::vector<double> vectors(op.GetSize() * count);
    LanczosWorkspace<double> workspace;
    const auto result = SolveLanczosEigen<double>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Largest, 1e-10, 10));
    double error = 0.0;
    for (std::size_t i = 0; i < count; ++i)
    {
        error = std::max(error, std::abs(values[i] - analytic[analytic.size() - 1 - i]));
    }
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Restarts > 0, "Lanczos restart: converged after restarts");
    Check(error <= 1e-9, "Lanczos restart: matches analytic eigenvalues");
    Check(OrthonormalityError(std::span<const double>(vectors), op.GetSize(), count) <= 1e-10, "Lanczos restart: orthonormal vectors");
}

void TestLanczosMultiplicity()
{
    // 3D Poisson（6³ = 216）の小さい方の固有値は λ(1,1,1)、三重の λ(1,1,2)、三重の λ(1,2,2) と λ(1,1,3) … です。
    // 1 本の開始ベクトルの Krylov 空間は、重複した固有空間のうち開始ベクトルの成分の方向しか含まない（厳密算術）ため、
    // 重複固有値は原則 1 回だけ現れ、丸め誤差で 2 回目以降が現れることもあります（LanczosEigenSolver.h の制限）。
    // そこで (1) 各値が解析解のいずれかと 1e-9 以内、(2) i 番目の値が「重複を除いた i 番目」と「重複を数えた i 番目」の間、
    // (3) 固有ベクトルが正規直交（1e-10）を確かめます。どちらの現れ方でも成り立つ判定です。
    const StencilOperator op{ 6, 3, -1.0, 2.0, -1.0 };
    const auto analytic = op.Eigenvalues();
    auto distinct = analytic;
    distinct.erase(std::unique(distinct.begin(), distinct.end(), [](double left, double right) { return std::abs(left - right) <= 1e-12; }),
        distinct.end());
    constexpr std::size_t count = 4;
    std::vector<double> values(count);
    std::vector<double> vectors(op.GetSize() * count);
    LanczosWorkspace<double> workspace;
    const auto result = SolveLanczosEigen<double>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Smallest, 1e-10));
    bool isEigenvalue = true;
    bool isBracketed = true;
    for (std::size_t i = 0; i < count; ++i)
    {
        isEigenvalue = isEigenvalue && std::ranges::any_of(distinct, [&](double expected) { return std::abs(values[i] - expected) <= 1e-9; });
        isBracketed = isBracketed && values[i] >= analytic[i] - 1e-9 && values[i] <= distinct[i] + 1e-9;
    }
    Check(result.m_Status == MatrixFreeStatus::Converged, "Lanczos multiplicity: converged");
    Check(isEigenvalue == true && isBracketed == true, "Lanczos multiplicity: eigenvalues between distinct and multiset order");
    // λ(1,1,1) は単純固有値で、必ず最初に返ります。
    Check(std::abs(values[0] - analytic[0]) <= 1e-9, "Lanczos multiplicity: smallest simple eigenvalue first");
    Check(OrthonormalityError(std::span<const double>(vectors), op.GetSize(), count) <= 1e-10, "Lanczos multiplicity: orthonormal vectors");
}

void TestLanczosInvariantSubspace()
{
    // 固有値 3（4 重）と 1（6 重）だけの対角行列では、1 本の開始ベクトルの Krylov 空間は 2 次元で不変になります。
    // 最大 4 個（すべて 3）を返すには新しい方向の補充が必要です。
    constexpr std::size_t size = 10;
    auto op = MakeDense<double>(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        op.At(i, i) = i % 3 == 0 ? 3.0 : 1.0;
    }
    constexpr std::size_t count = 4;
    std::vector<double> values(count);
    std::vector<double> vectors(size * count);
    LanczosWorkspace<double> workspace;
    const auto result = SolveLanczosEigen<double>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Largest, 1e-12, 8));
    Check(result.m_Status == MatrixFreeStatus::Converged, "Lanczos invariant subspace: converged");
    Check(std::ranges::all_of(values, [](double value) { return std::abs(value - 3.0) <= 1e-12; }), "Lanczos invariant subspace: all four eigenvalues 3");
    Check(OrthonormalityError(std::span<const double>(vectors), size, count) <= 1e-10, "Lanczos invariant subspace: orthonormal");
}

void TestLanczosFullSpace()
{
    // k = n = 6 では基底が全空間を張り（m = n）、再始動なしで全固有値を返します。既存 JacobiEigenvalue と差 1e-12。
    constexpr std::size_t size = 6;
    const auto op = MakeRandomSymmetric<double>(size, 21, 0.0);
    DenseMatrix<double, size> dense{};
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            dense[row][column] = op.At(row, column);
        }
    }
    const auto reference = JacobiEigenvalue(dense, 1e-15);
    std::vector<double> values(size);
    std::vector<double> vectors(size * size);
    LanczosWorkspace<double> workspace;
    const auto result = SolveLanczosEigen<double>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Smallest, 1e-12));
    Check(result.m_Status == MatrixFreeStatus::Converged && result.m_Restarts == 0, "Lanczos full space: converged without restart");
    Check(reference.has_value() == true && MaxDifference(values, reference->m_Values) <= 1e-12, "Lanczos full space: matches JacobiEigenvalue");
    // 届かない許容値（1e-30）では、全空間でもそれ以上改善できないため Breakdown です。
    const auto unreachable = SolveLanczosEigen<double>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Smallest, 1e-30));
    Check(unreachable.m_Status == MatrixFreeStatus::Breakdown, "Lanczos full space: unreachable tolerance is Breakdown");
}

void TestLanczosInvalidAndTrivial()
{
    const auto op = MakeRandomSymmetric<double>(8, 31, 0.0);
    LanczosWorkspace<double> workspace;
    std::vector<double> values(3);
    std::vector<double> vectors(8 * 3);
    std::vector<double> nine(9);
    std::vector<double> nineVectors(8 * 9);
    std::vector<double> shortVectors(8 * 3 - 1);
    std::size_t invalid = 0;
    const auto expectInvalid = [&](const KrylovEigenResult<double>& result)
    {
        if (result.m_Status == MatrixFreeStatus::InvalidInput)
        {
            ++invalid;
        }
    };
    expectInvalid(SolveLanczosEigen<double>(op, nine, nineVectors, workspace, MakeLanczosOptions(LanczosTarget::Largest, 1e-10)));
    expectInvalid(SolveLanczosEigen<double>(op, values, shortVectors, workspace, MakeLanczosOptions(LanczosTarget::Largest, 1e-10)));
    expectInvalid(SolveLanczosEigen<double>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Largest, 0.0)));
    expectInvalid(SolveLanczosEigen<double>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Largest, std::numeric_limits<double>::quiet_NaN())));
    expectInvalid(SolveLanczosEigen<double>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Largest, 1e-10, 3)));
    Check(invalid == 5, "Lanczos invalid input: 5 cases");
    std::vector<double> none;
    const auto empty = SolveLanczosEigen<double>(op, std::span<double>(none), std::span<double>(none), workspace, MakeLanczosOptions(LanczosTarget::Largest, 1e-10));
    Check(empty.m_Status == MatrixFreeStatus::Converged && empty.m_OperatorApplications == 0, "Lanczos k = 0: converged without applications");
}

void TestLanczosFailures()
{
    // 1 回目（最初の拡張）、5 回目（拡張の途中）の Apply が false / NaN なら OperatorFailure です。
    const auto inner = MakeRandomSymmetric<double>(30, 41, 0.0);
    std::size_t failures = 0;
    for (const std::size_t failAt : { std::size_t(1), std::size_t(5) })
    {
        for (const bool isNaN : { false, true })
        {
            FailingOperator op{ inner, failAt, isNaN };
            std::vector<double> values(2);
            std::vector<double> vectors(30 * 2);
            LanczosWorkspace<double> workspace;
            const auto result = SolveLanczosEigen<double>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Largest, 1e-10));
            if (result.m_Status == MatrixFreeStatus::OperatorFailure && std::isinf(result.m_MaxRelativeResidual))
            {
                ++failures;
            }
        }
    }
    Check(failures == 4, "Lanczos operator failure: 4 cases");
}

void TestLanczosIterationLimit()
{
    // 再始動 0 回（基底 m = 8 を 1 回作るだけ）で、1 次元 Poisson（n = 400）の最大固有値は届きません。
    const StencilOperator op{ 400, 1, -1.0, 2.0, -1.0 };
    std::vector<double> values(1);
    std::vector<double> vectors(400);
    LanczosWorkspace<double> workspace;
    const auto result = SolveLanczosEigen<double>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Largest, 1e-12, 8, 0));
    Check(result.m_Status == MatrixFreeStatus::IterationLimit && result.m_Restarts == 0 && result.m_OperatorApplications == 9,
        "Lanczos iteration limit: 8 expansions + 1 true residual");
    Check(std::abs(MaxEigenResidual(op, std::span<const double>(values), std::span<const double>(vectors)) / result.m_NormEstimate -
        result.m_MaxRelativeResidual) <= 1e-12, "Lanczos iteration limit: reported residual is true value");
}

void TestLanczosFloat()
{
    // float: 許容値 1e-4 で収束し、指定した固有値と差 1e-4·scale。
    constexpr std::size_t size = 40;
    std::vector<double> eigenvalues(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        eigenvalues[i] = 1.0 + double(i);
    }
    const auto known = MakeKnownSymmetric(eigenvalues, 51);
    DenseOperator<float> op = MakeDense<float>(size);
    for (std::size_t i = 0; i < size * size; ++i)
    {
        op.m_Values[i] = float(known.m_Operator.m_Values[i]);
    }
    std::vector<float> values(2);
    std::vector<float> vectors(size * 2);
    LanczosWorkspace<float> workspace;
    const auto result = SolveLanczosEigen<float>(op, values, vectors, workspace, MakeLanczosOptions(LanczosTarget::Largest, 1e-4F));
    Check(result.m_Status == MatrixFreeStatus::Converged, "Lanczos float: converged");
    Check(std::abs(values[0] - 40.0) <= 1e-4 * result.m_NormEstimate && std::abs(values[1] - 39.0) <= 1e-4 * result.m_NormEstimate, "Lanczos float: eigenvalues");
}

void TestLanczosWorkspaceAndDeterminism()
{
    const StencilOperator op{ 8, 2, -1.0, 2.0, -1.0 };
    constexpr std::size_t count = 3;
    std::vector<double> first(count);
    std::vector<double> second(count);
    std::vector<double> firstVectors(op.GetSize() * count);
    std::vector<double> secondVectors(op.GetSize() * count);
    LanczosWorkspace<double> workspace;
    const auto options = MakeLanczosOptions(LanczosTarget::Largest, 1e-10, 12);
    const auto firstResult = SolveLanczosEigen<double>(op, first, firstVectors, workspace, options);
    const std::size_t before = g_AllocationCount;
    const auto secondResult = SolveLanczosEigen<double>(op, second, secondVectors, workspace, options);
    Check(g_AllocationCount - before == 0, "Lanczos workspace reuse: no allocation on warm solve");
    Check(first == second && firstVectors == secondVectors && firstResult.m_OperatorApplications == secondResult.m_OperatorApplications,
        "Lanczos determinism: identical results");
    // 別の seed でも同じ固有値（差 1e-9）に収束します（固有ベクトルの符号は異なり得ます）。
    auto seeded = options;
    seeded.m_Seed = 77;
    const auto thirdResult = SolveLanczosEigen<double>(op, second, secondVectors, workspace, seeded);
    Check(thirdResult.m_Status == MatrixFreeStatus::Converged && MaxDifference(first, second) <= 1e-9, "Lanczos seed: same eigenvalues");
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
    TestLanczosKnownSpectrum();
    TestLanczosRestarts();
    TestLanczosMultiplicity();
    TestLanczosInvariantSubspace();
    TestLanczosFullSpace();
    TestLanczosInvalidAndTrivial();
    TestLanczosFailures();
    TestLanczosIterationLimit();
    TestLanczosFloat();
    TestLanczosWorkspaceAndDeterminism();
    return Report("AdvancedCandidatesEigenTests");
}
