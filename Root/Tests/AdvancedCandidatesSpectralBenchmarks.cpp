// Advanced Numerical ロードマップ §6 Advanced Candidates の計測です（AC04〜AC07: 長方形最小二乗と疎固有値）。
// AC04 は解法を追加せず、既存の MatrixFree CG/PCG と、このファイル内の単純な冪乗法だけで次の基準値を取ります。
// AC05 以降は同じ問題に LSQR / LSMR（AC05）、Lanczos（AC06）、Arnoldi（AC07）の行を加えます。
// - 長方形最小二乗: 3D 格子の前進差分の勾配作用素 G（辺 × 節点、列ランク落ち 1）で、雑音を含む勾配場 b から
//   電位 x を復元する min‖G·x − b‖（Geometry Processing の Poisson 再構成と同じ形）。減衰 λ = 0.1 の
//   min‖G·x − b‖² + λ²‖x‖² も計測します。既存資産での基準は正規方程式 (GᵀG + λ²I)·x = Gᵀb への CG です。
// - 対称の疎固有値: 3D Poisson（7 点、Dirichlet 外周、格子幅 1）。固有値は解析解
//   Σ_axis (2 − 2cos(π·j_axis/(w + 1)))、j_axis = 1..w です。
// - 非対称の疎固有値: 3D の定数係数上流移流＋拡散（1 次元三重対角 Toeplitz の Kronecker 和）。
//   1 次元の固有値は a + 2√(b·c)·cos(π·j/(w + 1))（b·c > 0 で実数）、3D はその 3 軸の和です。
//
// ビルド: Math はヘッダー（.h + .inl）のみのため、このファイル単体でコンパイルします。
// 計測値は最適化を有効にした構成（Release / -O2 -DNDEBUG）で読みます。--quick は格子を小さくした確認用です。
//
// 出力: n（未知数）、ms（同じ workspace を再利用した求解時間、TimingSamples 回の中央値）、iter（反復数。定義は解法ごと。Lanczos / Arnoldi は再始動回数）、
// apply（演算子の適用回数。最小二乗では A と Aᵀ の適用の合計）、memory（workspace の保持容量）、
// alloc cold / warm（求解区間内の operator new 回数）。時間は参考値で、反復数・適用回数・割当回数・容量を主な指標にします。
//
// 判定: 収束を期待するケースの収束、解析解・既存解法との一致、反復数の決定性を Check で確認します
// （assert ではないため Release でも有効です）。
#include "Raven/Math/Numerical/LinearAlgebra/ArnoldiEigenSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/KrylovLeastSquares.h"
#include "Raven/Math/Numerical/LinearAlgebra/LanczosEigenSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include <algorithm>
#include <chrono>
#include <complex>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <numbers>
#include <random>
#include <span>
#include <vector>
using namespace Raven;

namespace
{
constexpr std::size_t TimingSamples = 5;

int g_FailureCount = 0;
bool g_IsCounting = false;
std::size_t g_AllocationCount = 0;

void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

double Milliseconds(std::chrono::steady_clock::duration duration)
{
    return std::chrono::duration<double, std::milli>(duration).count();
}

double Median(std::vector<double> values)
{
    std::ranges::sort(values);
    return values[values.size() / 2];
}

const char* StatusName(math::MatrixFreeStatus status)
{
    switch (status)
    {
    case math::MatrixFreeStatus::Converged:
        return "Converged";
    case math::MatrixFreeStatus::IterationLimit:
        return "IterationLimit";
    case math::MatrixFreeStatus::InvalidInput:
        return "InvalidInput";
    case math::MatrixFreeStatus::OperatorFailure:
        return "OperatorFailure";
    case math::MatrixFreeStatus::PreconditionerFailure:
        return "PreconditionerFailure";
    case math::MatrixFreeStatus::Breakdown:
        return "Breakdown";
    }
    return "Unknown";
}

using Sparse = math::SparseMatrix<double>;

// [−0.5, 0.5) の一様乱数です。std::uniform_real_distribution は標準ライブラリの実装ごとに結果が異なるため、
// mt19937 の出力（規格で決まる）から直接作り、MSVC と Linux で同じ問題を使います。
std::vector<double> MakeDeterministicVector(std::size_t size, std::uint32_t seed)
{
    std::mt19937 engine(seed);
    std::vector<double> values(size);
    for (double& value : values)
    {
        value = double(engine()) / 4294967296.0 - 0.5;
    }
    return values;
}

double Dot(std::span<const double> left, std::span<const double> right)
{
    double sum = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        sum += left[i] * right[i];
    }
    return sum;
}

double Norm(std::span<const double> values)
{
    return std::sqrt(Dot(values, values));
}

// 演算子の適用回数を数える包装です。解法の内部に手を入れずに Apply 回数を比べるために使います。
template<class TOperator>
struct CountingOperator
{
    const TOperator* m_pOperator = nullptr;
    std::size_t* m_pApplyCount = nullptr;

    std::size_t GetSize() const
    {
        return m_pOperator->GetSize();
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        ++*m_pApplyCount;
        return m_pOperator->Apply(input, output);
    }
};

// 1 回の計測の出力です。solve の戻り値をそのまま表示できない解法（固有値）もあるため、行ごとに集めて表示します。
struct Row
{
    std::size_t m_Iterations = 0;
    std::size_t m_ApplyCount = 0;
    std::size_t m_MemoryBytes = 0;
    math::MatrixFreeStatus m_Status = math::MatrixFreeStatus::InvalidInput;
};

// solve() は Row を返します。1 回目（cold）の割当と、TimingSamples 回（warm）の時間の中央値・最大割当を測ります。
// 反復数・適用回数・状態が cold と warm で同じこと（決定性）を確認します。
template<class TSolve>
Row Measure(const char* label, std::size_t size, bool hasWorkspace, TSolve&& solve, const char* extra = "")
{
    g_AllocationCount = 0;
    g_IsCounting = true;
    const Row first = solve();
    g_IsCounting = false;
    const std::size_t coldAllocations = g_AllocationCount;
    std::vector<double> times;
    std::size_t warmAllocations = 0;
    Row row = first;
    for (std::size_t sample = 0; sample < TimingSamples; ++sample)
    {
        g_AllocationCount = 0;
        g_IsCounting = true;
        const auto start = std::chrono::steady_clock::now();
        row = solve();
        const auto end = std::chrono::steady_clock::now();
        g_IsCounting = false;
        warmAllocations = std::max(warmAllocations, g_AllocationCount);
        times.push_back(Milliseconds(end - start));
    }
    std::printf("%-30s n=%8zu ms=%9.2f iter=%6zu apply=%6zu memory=%10zu B alloc cold=%zu warm=%zu %s %s\n",
        label, size, Median(times), row.m_Iterations, row.m_ApplyCount, row.m_MemoryBytes,
        coldAllocations, warmAllocations, StatusName(row.m_Status), extra);
    Check(first.m_Iterations == row.m_Iterations && first.m_ApplyCount == row.m_ApplyCount && first.m_Status == row.m_Status,
        "deterministic iteration count");
    // 既存 MatrixFree CG/PCG は呼出ごとに作業配列を確保する設計のため、warm 0 回の判定は workspace を持つ解法だけに行います。
    Check(hasWorkspace == false || warmAllocations == 0, "workspace solver: warm solve allocates nothing");
    return row;
}

// ---- 長方形最小二乗: 勾配作用素 ----

struct GradientProblem
{
    std::size_t m_Width = 0;
    std::optional<Sparse> m_Gradient;
    // 正規方程式の基準（AC04）で Gᵀ を使うため、COO から転置した CSR も作ります。
    std::optional<Sparse> m_Transpose;
    std::vector<double> m_Rhs;
};

// 節点 w³、各軸の隣接節点の対（u[q] − u[p]）を 1 行とする前進差分です。行数 3·w²·(w − 1)。
// 定数ベクトルが零空間（列ランク落ち 1）で、b は G·u_true に [−0.005, 0.005) の雑音を加えた非適合な右辺です。
GradientProblem MakeGradient(std::size_t width)
{
    GradientProblem problem;
    problem.m_Width = width;
    const std::size_t nodes = width * width * width;
    const std::size_t stride[3] = { 1, width, width * width };
    std::vector<Sparse::Entry> entries;
    std::vector<Sparse::Entry> transposed;
    std::size_t row = 0;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        for (std::size_t node = 0; node < nodes; ++node)
        {
            const std::size_t coordinate = (node / stride[axis]) % width;
            if (coordinate + 1 >= width)
            {
                continue;
            }
            entries.push_back({ row, node, -1.0 });
            entries.push_back({ row, node + stride[axis], 1.0 });
            transposed.push_back({ node, row, -1.0 });
            transposed.push_back({ node + stride[axis], row, 1.0 });
            ++row;
        }
    }
    problem.m_Gradient = Sparse::FromCOO(row, nodes, entries);
    problem.m_Transpose = Sparse::FromCOO(nodes, row, transposed);
    std::vector<double> potential(nodes);
    for (std::size_t node = 0; node < nodes; ++node)
    {
        const double x = double(node % width) / double(width);
        const double y = double((node / width) % width) / double(width);
        const double z = double(node / (width * width)) / double(width);
        potential[node] = std::sin(2.0 * std::numbers::pi * x) * std::cos(std::numbers::pi * y) + z;
    }
    problem.m_Rhs.resize(row);
    if (problem.m_Gradient->Apply(potential, problem.m_Rhs) == false)
    {
        std::printf("FAILED: gradient construction\n");
        std::exit(1);
    }
    const auto noise = MakeDeterministicVector(row, 99);
    for (std::size_t i = 0; i < row; ++i)
    {
        problem.m_Rhs[i] += 0.01 * noise[i];
    }
    return problem;
}

// 正規方程式の作用素 (GᵀG + λ²I)·x を、G と Gᵀ の 2 回の適用で作ります（行列積は作りません）。
struct NormalOperator
{
    const Sparse* m_pMatrix = nullptr;
    const Sparse* m_pTranspose = nullptr;
    double m_DampingSquared = 0.0;
    std::vector<double>* m_pTemporary = nullptr;
    std::size_t* m_pApplyCount = nullptr;

    std::size_t GetSize() const
    {
        return m_pMatrix->GetColumnCount();
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        *m_pApplyCount += 2;
        if (m_pMatrix->Apply(input, *m_pTemporary) == false || m_pTranspose->Apply(*m_pTemporary, output) == false)
        {
            return false;
        }
        for (std::size_t i = 0; i < output.size(); ++i)
        {
            output[i] += m_DampingSquared * input[i];
        }
        return true;
    }
};

// 解法によらず同じ量で比べるため、終了時の x から ‖b − G·x‖ と、正規方程式の相対残差
// ‖Gᵀ(b − G·x) − λ²x‖ / ‖Gᵀb‖ を直接計算します。
struct LeastSquaresQuality
{
    double m_ResidualNorm = 0.0;
    double m_NormalResidual = 0.0;
};

LeastSquaresQuality MeasureQuality(const GradientProblem& problem, double damping, const std::vector<double>& solution)
{
    const Sparse& matrix = *problem.m_Gradient;
    const Sparse& transpose = *problem.m_Transpose;
    std::vector<double> residual(matrix.GetSize());
    std::vector<double> normal(matrix.GetColumnCount());
    std::vector<double> reference(matrix.GetColumnCount());
    (void)matrix.Apply(solution, residual);
    for (std::size_t i = 0; i < residual.size(); ++i)
    {
        residual[i] = problem.m_Rhs[i] - residual[i];
    }
    (void)transpose.Apply(residual, normal);
    (void)transpose.Apply(problem.m_Rhs, reference);
    for (std::size_t i = 0; i < normal.size(); ++i)
    {
        normal[i] -= damping * damping * solution[i];
    }
    return { Norm(residual), Norm(normal) / Norm(reference) };
}

double RelativeDifference(const std::vector<double>& left, const std::vector<double>& right)
{
    double difference = 0.0;
    double norm = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        difference += (left[i] - right[i]) * (left[i] - right[i]);
        norm += right[i] * right[i];
    }
    return std::sqrt(difference / norm);
}

// A と Aᵀ の適用回数を合計する包装です（MatrixFreeTransposeOperator を満たします）。
struct CountingTransposeOperator
{
    const Sparse* m_pMatrix = nullptr;
    std::size_t* m_pApplyCount = nullptr;

    std::size_t GetSize() const
    {
        return m_pMatrix->GetSize();
    }

    std::size_t GetColumnCount() const
    {
        return m_pMatrix->GetColumnCount();
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        ++*m_pApplyCount;
        return m_pMatrix->Apply(input, output);
    }

    bool ApplyTranspose(std::span<const double> input, std::span<double> output) const
    {
        ++*m_pApplyCount;
        return m_pMatrix->ApplyTranspose(input, output);
    }
};

constexpr double LeastSquaresTolerance = 1e-10;

void RunLeastSquares(std::size_t width, double damping)
{
    const auto problem = MakeGradient(width);
    const Sparse& matrix = *problem.m_Gradient;
    const std::size_t columns = matrix.GetColumnCount();
    std::printf("-- least squares: gradient %zu^3 (rows %zu, columns %zu), damping %.1f\n",
        width, matrix.GetSize(), columns, damping);

    // 基準: 正規方程式 (GᵀG + λ²I)·x = Gᵀb に既存 MatrixFree CG。GᵀG は定数の零空間を持つ半正定値ですが、
    // Gᵀb はその直交補空間にあり（適合）、x₀ = 0 からの CG は最小ノルム解に収束します。
    // 正規方程式の相対残差（CG の停止基準）は LeastSquaresTolerance です。
    std::vector<double> normalRhs(columns);
    (void)problem.m_Transpose->Apply(problem.m_Rhs, normalRhs);
    std::vector<double> temporary(matrix.GetSize());
    std::vector<double> cgSolution(columns);
    std::size_t applyCount = 0;
    const NormalOperator normal{ &matrix, &*problem.m_Transpose, damping * damping, &temporary, &applyCount };
    math::IterativeSolveOptions<double> options;
    options.m_Tolerance = LeastSquaresTolerance;
    options.m_MaxIterations = 20000;
    const Row cgRow = Measure("CG normal equations", columns, false, [&]()
    {
        std::ranges::fill(cgSolution, 0.0);
        applyCount = 0;
        const auto result = math::SolveMatrixFreeCG<double>(normal, normalRhs, cgSolution, options);
        return Row{ result.m_Iterations, applyCount, 0, result.m_Status };
    });
    const auto cgQuality = MeasureQuality(problem, damping, cgSolution);
    std::printf("%-30s ||r||=%.6e normal residual=%.2e\n", "  CG normal equations", cgQuality.m_ResidualNorm, cgQuality.m_NormalResidual);
    Check(cgRow.m_Status == math::MatrixFreeStatus::Converged && cgQuality.m_NormalResidual <= 1e-9, "CG normal equations: converged");

    // AC05: LSQR / LSMR を G に直接使います（GᵀG を作らない）。atol = btol = LeastSquaresTolerance。
    // 停止条件は ‖Gᵀr̄‖ ≤ atol·‖Ḡ‖·‖r̄‖ で CG の基準（‖Gᵀr‖ ≤ tol·‖Gᵀb‖）と異なるため、解の相対差（1e-6 以下）と
    // 共通の正規方程式残差で比べます。apply は A と Aᵀ の合計で、終了時の真の値の計算（各 1 回）を含みます。
    const CountingTransposeOperator counted{ &matrix, &applyCount };
    math::LeastSquaresOptions<double> leastSquaresOptions;
    leastSquaresOptions.m_OperatorTolerance = LeastSquaresTolerance;
    leastSquaresOptions.m_RhsTolerance = LeastSquaresTolerance;
    leastSquaresOptions.m_Damping = damping;
    leastSquaresOptions.m_MaxIterations = 20000;
    std::vector<double> solution(columns);
    math::LsqrWorkspace<double> lsqrWorkspace;
    math::LsmrWorkspace<double> lsmrWorkspace;
    for (const bool isLsmr : { false, true })
    {
        const char* label = isLsmr == true ? "LSMR" : "LSQR";
        const Row row = Measure(label, columns, true, [&]()
        {
            std::ranges::fill(solution, 0.0);
            applyCount = 0;
            const auto result = isLsmr == true ?
                math::SolveMatrixFreeLSMR<double>(counted, problem.m_Rhs, solution, lsmrWorkspace, leastSquaresOptions) :
                math::SolveMatrixFreeLSQR<double>(counted, problem.m_Rhs, solution, lsqrWorkspace, leastSquaresOptions);
            const std::size_t bytes = isLsmr == true ? lsmrWorkspace.GetStorageBytes() : lsqrWorkspace.GetStorageBytes();
            return Row{ result.m_Iterations, applyCount, bytes, result.m_Status };
        });
        const auto quality = MeasureQuality(problem, damping, solution);
        const double difference = RelativeDifference(solution, cgSolution);
        std::printf("  %-28s ||r||=%.6e normal residual=%.2e difference from CG=%.2e\n", label, quality.m_ResidualNorm,
            quality.m_NormalResidual, difference);
        Check(row.m_Status == math::MatrixFreeStatus::Converged && difference <= 1e-6, label);
    }
}

// ---- 固有値の共通部品 ----

// 1 次元 3 点ステンシル（下 lower、対角 diagonal、上 upper）の Kronecker 和の 3D 演算子です。
// Dirichlet 外周（格子外は 0）。lower = upper で対称（Poisson）、異なると非対称（上流移流＋拡散）です。
struct KroneckerOperator
{
    std::size_t m_Width = 0;
    double m_Lower = 0.0;
    double m_Diagonal = 0.0;
    double m_Upper = 0.0;

    std::size_t GetSize() const
    {
        return m_Width * m_Width * m_Width;
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        const std::size_t w = m_Width;
        if (input.size() != GetSize() || output.size() != GetSize())
        {
            return false;
        }
        const std::size_t stride[3] = { 1, w, w * w };
        for (std::size_t cell = 0; cell < GetSize(); ++cell)
        {
            double sum = 3.0 * m_Diagonal * input[cell];
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                const std::size_t coordinate = (cell / stride[axis]) % w;
                if (coordinate > 0)
                {
                    sum += m_Lower * input[cell - stride[axis]];
                }
                if (coordinate + 1 < w)
                {
                    sum += m_Upper * input[cell + stride[axis]];
                }
            }
            output[cell] = sum;
        }
        return true;
    }

    // 3D の全固有値（解析解）を降順で返します。1 次元の固有値 d + 2√(lower·upper)·cos(π·j/(w + 1)) の 3 軸の和です。
    std::vector<double> AnalyticEigenvalues() const
    {
        const std::size_t w = m_Width;
        std::vector<double> oneDimensional(w);
        for (std::size_t j = 1; j <= w; ++j)
        {
            oneDimensional[j - 1] = m_Diagonal + 2.0 * std::sqrt(m_Lower * m_Upper) * std::cos(std::numbers::pi * double(j) / double(w + 1));
        }
        std::vector<double> values;
        values.reserve(w * w * w);
        for (const double x : oneDimensional)
        {
            for (const double y : oneDimensional)
            {
                for (const double z : oneDimensional)
                {
                    values.push_back(x + y + z);
                }
            }
        }
        std::ranges::sort(values, std::greater<>());
        return values;
    }
};

// 固有値の比較用の基準: このファイル内の単純な冪乗法です（Raven の公開 API ではありません）。
// 停止は Rayleigh 商 θ = vᵀAv の残差 ‖A·v − θ·v‖ ≤ tolerance·scale（scale は解析解の最大絶対値）です。
template<class TOperator>
Row PowerIteration(const TOperator& op, double tolerance, double scale, std::size_t maxApplications,
    std::vector<double>& vector, std::vector<double>& product, double& value)
{
    const std::size_t size = op.GetSize();
    vector = MakeDeterministicVector(size, 1);
    const double initialNorm = Norm(vector);
    for (double& component : vector)
    {
        component /= initialNorm;
    }
    Row row;
    while (row.m_ApplyCount < maxApplications)
    {
        (void)op.Apply(vector, product);
        ++row.m_ApplyCount;
        ++row.m_Iterations;
        value = Dot(vector, product);
        double residual = 0.0;
        for (std::size_t i = 0; i < size; ++i)
        {
            residual += (product[i] - value * vector[i]) * (product[i] - value * vector[i]);
        }
        if (std::sqrt(residual) <= tolerance * scale)
        {
            row.m_Status = math::MatrixFreeStatus::Converged;
            return row;
        }
        const double norm = Norm(product);
        for (std::size_t i = 0; i < size; ++i)
        {
            vector[i] = product[i] / norm;
        }
    }
    row.m_Status = math::MatrixFreeStatus::IterationLimit;
    return row;
}

constexpr double EigenTolerance = 1e-8;
// Lanczos / Arnoldi で求める固有値の個数です。
constexpr std::size_t EigenCount = 6;
// 非正規な演算子（非対称の移流＋拡散）で、固有値と解析解の差に許す相対値です（残差は EigenTolerance で判定）。
constexpr double NonnormalAllowance = 1e-5;
constexpr std::size_t EigenMaxApplications = 20000;

// 解析解（降順 analytic と、その重複を除いた distinct）との照合です。
// (1) 各値と最も近い解析解の差 / scale の最大を error に返します。
// (2) 端からの順位 i の値が「重複を除いた i 番目」と「重複を数えた i 番目」の間（± allowance·scale）にあるかを返します。
//     単一ベクトルの Krylov 法では重複固有値の現れ方（1 回か複数回か）が丸め誤差に依存するため、どちらでも成り立つ判定にします。
bool IsSpectrumBracketed(std::span<const double> values, const std::vector<double>& analytic, const std::vector<double>& distinct,
    bool isLargest, double allowance, double scale, double& error)
{
    error = 0.0;
    bool isBracketed = true;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        double nearest = std::numeric_limits<double>::infinity();
        for (const double expected : distinct)
        {
            nearest = std::min(nearest, std::abs(values[i] - expected) / scale);
        }
        error = std::max(error, nearest);
        const double withMultiplicity = isLargest == true ? analytic[i] : analytic[analytic.size() - 1 - i];
        const double withoutMultiplicity = isLargest == true ? distinct[i] : distinct[distinct.size() - 1 - i];
        const double low = std::min(withMultiplicity, withoutMultiplicity) - allowance * scale;
        const double high = std::max(withMultiplicity, withoutMultiplicity) + allowance * scale;
        isBracketed = isBracketed && values[i] >= low && values[i] <= high;
    }
    return isBracketed;
}

std::vector<double> RemoveDuplicates(std::vector<double> values)
{
    values.erase(std::unique(values.begin(), values.end(), [](double left, double right) { return std::abs(left - right) <= 1e-12; }),
        values.end());
    return values;
}

void RunSymmetricEigen(std::size_t width)
{
    const KroneckerOperator op{ width, -1.0, 2.0, -1.0 };
    const auto analytic = op.AnalyticEigenvalues();
    const double scale = analytic.front();
    const std::size_t size = op.GetSize();
    std::printf("-- symmetric eigen: Poisson %zu^3, lambda max %.10f, lambda min %.10f\n", width, analytic.front(), analytic.back());
    std::vector<double> vector;
    std::vector<double> product(size);
    double value = 0.0;
    char extra[96];

    // 基準 1: 冪乗法で最大固有値。上位の固有値は 1 − O(1/w²) の比で並ぶため収束が遅く、適用回数の上限で止まり得ます。
    const Row power = Measure("power (largest)", size, false, [&]()
    {
        return PowerIteration(op, EigenTolerance, scale, EigenMaxApplications, vector, product, value);
    });
    std::snprintf(extra, sizeof(extra), "error=%.2e", std::abs(value - analytic.front()) / scale);
    std::printf("%-30s %s\n", "  power (largest)", extra);
    (void)power;

    // 基準 2: 逆反復で最小固有値。各反復で既存 MatrixFree CG により A·y = v を解きます（相対真残差 1e-12）。
    // CG の適用回数（終了時の真残差の計算を含む）を apply に合計します。
    std::size_t applyCount = 0;
    const CountingOperator<KroneckerOperator> counted{ &op, &applyCount };
    std::vector<double> solution(size);
    math::IterativeSolveOptions<double> options;
    options.m_Tolerance = 1e-12;
    options.m_MaxIterations = 20000;
    const Row inverse = Measure("inverse iteration + CG", size, false, [&]()
    {
        vector = MakeDeterministicVector(size, 1);
        const double initialNorm = Norm(vector);
        for (double& component : vector)
        {
            component /= initialNorm;
        }
        applyCount = 0;
        Row row;
        row.m_Status = math::MatrixFreeStatus::IterationLimit;
        while (applyCount < EigenMaxApplications)
        {
            (void)counted.Apply(vector, product);
            value = Dot(vector, product);
            double residual = 0.0;
            for (std::size_t i = 0; i < size; ++i)
            {
                residual += (product[i] - value * vector[i]) * (product[i] - value * vector[i]);
            }
            if (std::sqrt(residual) <= EigenTolerance * scale)
            {
                row.m_Status = math::MatrixFreeStatus::Converged;
                break;
            }
            std::ranges::fill(solution, 0.0);
            const auto result = math::SolveMatrixFreeCG<double>(counted, vector, solution, options);
            if (result.m_Status != math::MatrixFreeStatus::Converged)
            {
                row.m_Status = result.m_Status;
                break;
            }
            ++row.m_Iterations;
            const double norm = Norm(solution);
            for (std::size_t i = 0; i < size; ++i)
            {
                vector[i] = solution[i] / norm;
            }
        }
        row.m_ApplyCount = applyCount;
        return row;
    });
    std::snprintf(extra, sizeof(extra), "error=%.2e", std::abs(value - analytic.back()) / scale);
    std::printf("%-30s %s\n", "  inverse iteration + CG", extra);
    Check(inverse.m_Status == math::MatrixFreeStatus::Converged && std::abs(value - analytic.back()) <= 1e-9 * scale,
        "inverse iteration: smallest eigenvalue");

    // AC06: Lanczos（thick restart）で両端の EigenCount 個。基底 m = 20（既定）と 40。
    // 単一ベクトルの Krylov 法のため重複固有値は原則 1 回だけ現れ、丸め誤差で 2 回目以降が現れることもあります（LanczosEigenSolver.h）。
    // 対称なので |θ − λ| ≤ ‖A·y − θ·y‖ ≤ tolerance·scale（Bauer–Fike）。analytic は降順、distinct はその重複を除いたものです。
    const auto distinct = RemoveDuplicates(analytic);
    std::vector<double> values(EigenCount);
    std::vector<double> vectors(size * EigenCount);
    math::LanczosWorkspace<double> workspace;
    for (const math::LanczosTarget target : { math::LanczosTarget::Largest, math::LanczosTarget::Smallest })
    {
        for (const std::size_t basisSize : { std::size_t(20), std::size_t(40) })
        {
            const bool isLargest = target == math::LanczosTarget::Largest;
            char label[64];
            std::snprintf(label, sizeof(label), "Lanczos m=%zu (%s %zu)", basisSize, isLargest == true ? "largest" : "smallest", EigenCount);
            math::LanczosOptions<double> lanczosOptions;
            lanczosOptions.m_Target = target;
            lanczosOptions.m_BasisSize = basisSize;
            lanczosOptions.m_Tolerance = EigenTolerance;
            lanczosOptions.m_MaxRestarts = EigenMaxApplications / basisSize;
            std::size_t restarts = 0;
            const Row row = Measure(label, size, true, [&]()
            {
                const auto result = math::SolveLanczosEigen<double>(op, values, vectors, workspace, lanczosOptions);
                restarts = result.m_Restarts;
                return Row{ result.m_Restarts, result.m_OperatorApplications, workspace.GetStorageBytes(), result.m_Status };
            });
            double error = 0.0;
            const bool isBracketed = IsSpectrumBracketed(values, analytic, distinct, isLargest, EigenTolerance, scale, error);
            std::printf("  %-28s restarts=%zu error=%.2e\n", label, restarts, error);
            Check(row.m_Status == math::MatrixFreeStatus::Converged && error <= EigenTolerance && isBracketed == true, label);
        }
    }
}

void RunNonsymmetricEigen(std::size_t width)
{
    // 1 次元: 拡散 1、上流移流 0.5（下 −1.5、対角 2.5、上 −1）。lower·upper = 1.5 > 0 で固有値は実数です。
    const KroneckerOperator op{ width, -1.5, 2.5, -1.0 };
    const auto analytic = op.AnalyticEigenvalues();
    const double scale = analytic.front();
    const std::size_t size = op.GetSize();
    std::printf("-- nonsymmetric eigen: upwind advection-diffusion %zu^3, lambda max %.10f\n", width, analytic.front());
    std::vector<double> vector;
    std::vector<double> product(size);
    double value = 0.0;
    char extra[96];
    const Row power = Measure("power (largest magnitude)", size, false, [&]()
    {
        return PowerIteration(op, EigenTolerance, scale, EigenMaxApplications, vector, product, value);
    });
    std::snprintf(extra, sizeof(extra), "error=%.2e", std::abs(value - analytic.front()) / scale);
    std::printf("%-30s %s\n", "  power (largest magnitude)", extra);
    (void)power;

    // AC07: Arnoldi（implicit restart）で両端の EigenCount 個（最大絶対値 = 最大実部、最小実部）。基底 m = 20 と 40。
    // 固有値は実数で、Lanczos と同じく重複固有値の現れ方に依存しない判定を使います。この演算子は非正規
    // （1 次元の固有ベクトルの条件数がおよそ 1.5^(w/2)）なので、残差 EigenTolerance に対し固有値の差は
    // NonnormalAllowance·scale まで許します（解析解との差 error は出力して記録します）。
    const auto distinct = RemoveDuplicates(analytic);
    std::vector<std::complex<double>> values(EigenCount);
    std::vector<std::complex<double>> vectors(size * EigenCount);
    std::vector<double> realParts(EigenCount);
    math::ArnoldiWorkspace<double> workspace;
    for (const math::ArnoldiTarget target : { math::ArnoldiTarget::LargestMagnitude, math::ArnoldiTarget::SmallestReal })
    {
        for (const std::size_t basisSize : { std::size_t(20), std::size_t(40) })
        {
            const bool isLargest = target == math::ArnoldiTarget::LargestMagnitude;
            char label[64];
            std::snprintf(label, sizeof(label), "Arnoldi m=%zu (%s %zu)", basisSize, isLargest == true ? "largest" : "smallest", EigenCount);
            math::ArnoldiOptions<double> options;
            options.m_Target = target;
            options.m_BasisSize = basisSize;
            options.m_Tolerance = EigenTolerance;
            options.m_MaxRestarts = EigenMaxApplications / basisSize;
            std::size_t restarts = 0;
            const Row row = Measure(label, size, true, [&]()
            {
                const auto result = math::SolveArnoldiEigen<double>(op, values, vectors, workspace, options);
                restarts = result.m_Restarts;
                return Row{ result.m_Restarts, result.m_OperatorApplications, workspace.GetStorageBytes(), result.m_Status };
            });
            double maxImaginary = 0.0;
            for (std::size_t i = 0; i < EigenCount; ++i)
            {
                realParts[i] = values[i].real();
                maxImaginary = std::max(maxImaginary, std::abs(values[i].imag()));
            }
            double error = 0.0;
            const bool isBracketed = IsSpectrumBracketed(realParts, analytic, distinct, isLargest, NonnormalAllowance, scale, error);
            std::printf("  %-28s restarts=%zu error=%.2e max |imag|=%.2e\n", label, restarts, error, maxImaginary / scale);
            Check(row.m_Status == math::MatrixFreeStatus::Converged && error <= NonnormalAllowance && maxImaginary <= NonnormalAllowance * scale &&
                isBracketed == true, label);
        }
    }
}
}

// 計測区間だけ operator new を数えます（単一スレッドで実行するため同期しません）。
void* operator new(std::size_t size)
{
    if (g_IsCounting == true)
    {
        ++g_AllocationCount;
    }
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
    if (g_IsCounting == true)
    {
        ++g_AllocationCount;
    }
    return std::malloc(size == 0 ? 1 : size);
}

void operator delete(void* pMemory) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory, const std::nothrow_t&) noexcept
{
    std::free(pMemory);
}

int main(int argc, char** argv)
{
    const bool isQuick = argc > 1 && std::strcmp(argv[1], "--quick") == 0;
    const std::size_t small = isQuick ? 8 : 16;
    const std::size_t large = isQuick ? 16 : 32;
    for (const std::size_t width : { small, large })
    {
        RunLeastSquares(width, 0.0);
        RunLeastSquares(width, 0.1);
        RunSymmetricEigen(width);
        RunNonsymmetricEigen(width);
    }
    if (g_FailureCount != 0)
    {
        std::printf("AdvancedCandidatesSpectralBenchmarks: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("AdvancedCandidatesSpectralBenchmarks: all checks passed\n");
    return 0;
}
