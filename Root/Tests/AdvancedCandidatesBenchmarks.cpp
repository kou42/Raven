// Advanced Numerical ロードマップ §6 Advanced Candidates の計測です（AC00〜AC03）。
// AC00 は解法を追加せず、既存の GMRES（AN01）と MatrixFree CG/PCG だけで、次の 3 種類の問題の基準値を取ります。
// AC01 以降は同じ問題に BiCGSTAB（AC01）、ILU(0)/IC(0)（AC02）、MINRES（AC03）の行を加えます。
// - 非対称: 陰的輸送演算子 A = I − T（AN02）。速度の大きさを変えて非対称性（セル Péclet 数）を強めます。
// - 前処理の効果: 3D Poisson（7 点、Dirichlet 外周、CSR）。係数一様・異方性・高コントラストの 3 種です。
// - 対称不定値: 疎な KKT 系 [L Aᵀ; A 0]（L は Poisson、A は互いに素な 2×2×2 ブロックの平均拘束）。
//   既存の呼出元はない合成問題です（Math の KKT は固定次元の dense LU のみ）。
//
// ビルド: AdvancedNumericalBenchmarks と同じ Physics の .cpp を一緒にコンパイルしてリンクします（スクリプト参照）。
// 計測値は最適化を有効にした構成（Release / -O2 -DNDEBUG）で読みます。--quick は格子を小さくした確認用です。
//
// 出力: n（未知数）、solve（同じ workspace を再利用した求解時間、TimingSamples 回の中央値）、iter（反復数。
// 1 反復の定義は解法ごとに異なり、GMRES は Arnoldi 1 ステップ、CG/PCG は探索方向 1 本）、apply（演算子の適用回数）、
// residual（終了時の相対真残差）、memory（workspace・前処理の保持容量）、alloc cold / warm（求解区間内の operator new 回数）。
// 時間は実行環境に強く依存するため参考値とし、反復数・適用回数・割当回数・容量を主な指標にします。
//
// 判定: 収束を期待するケースの収束と報告残差、workspace を持つ解法の warm 割当 0 回、反復数の決定性、
// CSR への組み立てと元の演算子の一致を Check で確認します（assert ではないため Release でも有効です）。
#include "Raven/Math/Numerical/LinearAlgebra/BiCGStabSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/GmresSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/IncompleteFactorization.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/MinresSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include "Raven/Physics/Numerical/Transport/GridTransport.h"
#include "Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <random>
#include <span>
#include <vector>
using namespace Raven;
using namespace Raven::ph::numerical;

namespace
{
constexpr std::size_t TimingSamples = 5;
constexpr double Tolerance = 1e-10;
constexpr std::size_t MaxIterations = 20000;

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

// 演算子の適用回数を数える包装です。解法の内部に手を入れずに Apply 回数を比べるために使います。
template<class TOperator>
struct CountingOperator
{
    const TOperator* m_pOperator = nullptr;
    mutable std::size_t m_ApplyCount = 0;

    std::size_t GetSize() const
    {
        return m_pOperator->GetSize();
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        ++m_ApplyCount;
        return m_pOperator->Apply(input, output);
    }
};

using Sparse = math::SparseMatrix<double>;

// 求解 1 種類の計測です。solve(solution, applyCount) は MatrixFreeResult を返し、workspace は呼出側の lambda が保持します。
// memoryBytes は求解後に読みます（workspace の容量は 1 回目の求解で決まるため）。workspace と前処理の保持容量の和です。
struct MeasureOptions
{
    bool m_ExpectConverged = true;
    bool m_HasWorkspace = true;
};

template<class TSolve, class TMemory>
void Measure(const char* label, std::size_t size, const MeasureOptions& measureOptions,
    TSolve&& solve, TMemory&& memoryBytes)
{
    std::vector<double> solution(size);
    std::size_t applyCount = 0;
    // cold: 新しい workspace で 1 回目。初期値は 0 です。
    std::ranges::fill(solution, 0.0);
    g_AllocationCount = 0;
    g_IsCounting = true;
    const auto first = solve(solution, applyCount);
    g_IsCounting = false;
    const std::size_t coldAllocations = g_AllocationCount;
    const std::size_t firstApplyCount = applyCount;
    std::vector<double> times;
    std::size_t warmAllocations = 0;
    math::MatrixFreeResult<double> result = first;
    for (std::size_t sample = 0; sample < TimingSamples; ++sample)
    {
        std::ranges::fill(solution, 0.0);
        applyCount = 0;
        g_AllocationCount = 0;
        g_IsCounting = true;
        const auto start = std::chrono::steady_clock::now();
        result = solve(solution, applyCount);
        const auto end = std::chrono::steady_clock::now();
        g_IsCounting = false;
        warmAllocations = std::max(warmAllocations, g_AllocationCount);
        times.push_back(Milliseconds(end - start));
    }
    std::printf("%-34s n=%8zu solve=%9.2fms iter=%6zu apply=%6zu residual=%.2e memory=%10zu B alloc cold=%zu warm=%zu %s\n",
        label, size, Median(times), result.m_Iterations, applyCount, result.m_RelativeResidual, memoryBytes(),
        coldAllocations, warmAllocations, StatusName(result.m_Status));
    if (measureOptions.m_ExpectConverged == true)
    {
        Check(result.m_Status == math::MatrixFreeStatus::Converged && result.m_RelativeResidual <= Tolerance, label);
    }
    Check(first.m_Iterations == result.m_Iterations && firstApplyCount == applyCount && first.m_Status == result.m_Status,
        "deterministic iteration count");
    // 既存 MatrixFree CG/PCG は呼出ごとに作業配列を確保する設計のため、warm 0 回の判定は workspace を持つ解法だけに行います。
    Check(measureOptions.m_HasWorkspace == false || warmAllocations == 0, "workspace solver: warm solve allocates nothing");
}

std::vector<double> MakeRandomVector(std::size_t size, std::uint32_t seed)
{
    std::mt19937 engine(seed);
    std::uniform_real_distribution<double> distribution(0.0, 1.0);
    std::vector<double> values(size);
    for (double& value : values)
    {
        value = distribution(engine);
    }
    return values;
}

double MaxApplyDifference(const ImplicitGridTransportOperator& op, const Sparse& matrix, std::uint32_t seed)
{
    const std::size_t size = op.GetSize();
    const auto input = MakeRandomVector(size, seed);
    std::vector<double> expected(size);
    std::vector<double> actual(size);
    if (op.Apply(input, expected) == false || matrix.Apply(input, actual) == false)
    {
        return std::numeric_limits<double>::infinity();
    }
    double maximum = 0.0;
    for (std::size_t i = 0; i < size; ++i)
    {
        maximum = std::max(maximum, std::abs(expected[i] - actual[i]));
    }
    return maximum;
}

// ---- 非対称: 陰的輸送演算子 ----

struct TransportProblem
{
    std::uint32_t m_Width = 0;
    ImplicitGridTransportOperator m_Operator;
    std::vector<double> m_Rhs;
};

// AN03 と同じ設定（拡散 0.5、dt = 1、固定 seed）で、面速度を [−speed, speed] の一様乱数にします。
TransportProblem MakeTransport(std::uint32_t width, float speed)
{
    const GridIndex extent{ width, width, width };
    const GridPosition spacing{ 1.0, 1.0, 1.0 };
    const GridPosition diffusion{ 0.5, 0.5, 0.5 };
    const std::size_t count = std::size_t(width) * width * width;
    std::mt19937 engine(2026);
    std::uniform_real_distribution<float> distribution(-speed, speed);
    std::vector<math::Vec3> velocity(count);
    for (math::Vec3& face : velocity)
    {
        face = math::Vec3(distribution(engine), distribution(engine), distribution(engine));
    }
    auto op = ImplicitGridTransportOperator::Create(extent, spacing, 1.0, diffusion, velocity);
    if (op.has_value() == false)
    {
        std::printf("FAILED: transport construction\n");
        std::exit(1);
    }
    return { width, std::move(*op), MakeRandomVector(count, 7) };
}

// 7 点ステンシルの演算子を、7 色の探査ベクトルで CSR に組み立てます。
// 色 (x + 2y + 3z) mod 7 は、マンハッタン距離 2 以内の異なるセルで必ず異なります（距離 2 以内の変位 d について
// dx + 2dy + 3dz は ±1〜±6 のいずれかで 7 の倍数にならない）。同じ行に非零を持つ 2 列は距離 2 以内なので、
// 色ごとの探査 A·e_c の各行には、その行の近傍のうち色 c のセル 1 個の列だけが現れます。
std::optional<Sparse> AssembleTransport(const TransportProblem& problem)
{
    const std::size_t width = problem.m_Width;
    const std::size_t size = problem.m_Operator.GetSize();
    const auto color = [&](std::size_t cell)
    {
        const std::size_t x = cell % width;
        const std::size_t y = (cell / width) % width;
        const std::size_t z = cell / (width * width);
        return (x + 2 * y + 3 * z) % 7;
    };
    std::vector<Sparse::Entry> entries;
    std::vector<double> probe(size);
    std::vector<double> product(size);
    for (std::size_t c = 0; c < 7; ++c)
    {
        for (std::size_t cell = 0; cell < size; ++cell)
        {
            probe[cell] = color(cell) == c ? 1.0 : 0.0;
        }
        if (problem.m_Operator.Apply(probe, product) == false)
        {
            return std::nullopt;
        }
        for (std::size_t row = 0; row < size; ++row)
        {
            if (product[row] == 0.0)
            {
                continue;
            }
            const std::size_t x = row % width;
            const std::size_t y = (row / width) % width;
            const std::size_t z = row / (width * width);
            const std::size_t stride[3] = { 1, width, width * width };
            const std::size_t coordinate[3] = { x, y, z };
            std::size_t column = size;
            if (color(row) == c)
            {
                column = row;
            }
            for (std::size_t axis = 0; axis < 3 && column == size; ++axis)
            {
                if (coordinate[axis] > 0 && color(row - stride[axis]) == c)
                {
                    column = row - stride[axis];
                }
                else if (coordinate[axis] + 1 < width && color(row + stride[axis]) == c)
                {
                    column = row + stride[axis];
                }
            }
            if (column == size)
            {
                return std::nullopt;
            }
            entries.push_back({ row, column, product[row] });
        }
    }
    return Sparse::FromCOO(size, size, entries);
}

// ---- 前処理の効果: 3D Poisson ----

enum class PoissonKind
{
    Uniform,
    // z 方向の係数を 1e-2 にします（強い異方性で Jacobi が効きにくい典型）。
    Anisotropic,
    // 8×8×8 ブロックの市松模様で係数 1 と 1e4 を交互にし、面係数は調和平均にします。
    Contrast
};

const char* PoissonName(PoissonKind kind)
{
    switch (kind)
    {
    case PoissonKind::Uniform:
        return "uniform";
    case PoissonKind::Anisotropic:
        return "aniso";
    case PoissonKind::Contrast:
        return "contrast";
    }
    return "unknown";
}

// −∇·(k∇u) の 7 点差分（格子幅 1、外周は Dirichlet 0 で外側の面も係数を持つ）。SPD の M 行列です。
std::vector<Sparse::Entry> MakePoissonEntries(std::uint32_t width, PoissonKind kind)
{
    const std::size_t w = width;
    const std::size_t size = w * w * w;
    const auto coefficient = [&](std::size_t x, std::size_t y, std::size_t z)
    {
        if (kind != PoissonKind::Contrast)
        {
            return 1.0;
        }
        return ((x / 8 + y / 8 + z / 8) % 2) == 0 ? 1.0 : 1e4;
    };
    const double axisScale[3] = { 1.0, 1.0, kind == PoissonKind::Anisotropic ? 1e-2 : 1.0 };
    std::vector<Sparse::Entry> entries;
    entries.reserve(size * 7);
    for (std::size_t z = 0; z < w; ++z)
    {
        for (std::size_t y = 0; y < w; ++y)
        {
            for (std::size_t x = 0; x < w; ++x)
            {
                const std::size_t row = x + w * (y + w * z);
                const std::size_t coordinate[3] = { x, y, z };
                const std::size_t stride[3] = { 1, w, w * w };
                const double own = coefficient(x, y, z);
                double diagonal = 0.0;
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    for (const int direction : { -1, 1 })
                    {
                        const bool isInside = direction < 0 ? coordinate[axis] > 0 : coordinate[axis] + 1 < w;
                        double face = own;
                        if (isInside == true)
                        {
                            std::size_t neighbor[3] = { x, y, z };
                            neighbor[axis] = direction < 0 ? coordinate[axis] - 1 : coordinate[axis] + 1;
                            const double other = coefficient(neighbor[0], neighbor[1], neighbor[2]);
                            face = 2.0 * own * other / (own + other);
                        }
                        face *= axisScale[axis];
                        diagonal += face;
                        if (isInside == true)
                        {
                            const std::size_t column = direction < 0 ? row - stride[axis] : row + stride[axis];
                            entries.push_back({ row, column, -face });
                        }
                    }
                }
                entries.push_back({ row, row, diagonal });
            }
        }
    }
    return entries;
}

Sparse MakePoisson(std::uint32_t width, PoissonKind kind)
{
    const std::size_t size = std::size_t(width) * width * width;
    const auto entries = MakePoissonEntries(width, kind);
    auto matrix = Sparse::FromCOO(size, size, entries);
    if (matrix.has_value() == false)
    {
        std::printf("FAILED: Poisson construction\n");
        std::exit(1);
    }
    return std::move(*matrix);
}

// ---- 対称不定値: 疎 KKT ----

struct KktProblem
{
    std::size_t m_PrimalSize = 0;
    std::size_t m_ConstraintCount = 0;
    Sparse m_Matrix;
    // ブロック対角の SPD 前処理用の対角: 前半は diag(L)、後半は Schur 補体 A·diag(L)⁻¹·Aᵀ の対角です。
    std::vector<double> m_BlockDiagonal;
    std::vector<double> m_Rhs;
};

// [L Aᵀ; A 0]。A は各座標が偶数番目の 2×2×2 ブロック（互いに素）の平均を拘束する行で、行フルランクです。
// L が SPD で A が行フルランクなので KKT 行列は正則な対称不定値行列（正の固有値 n 個、負の固有値 m 個）です。
KktProblem MakeKkt(std::uint32_t width)
{
    const std::size_t w = width;
    const std::size_t primal = w * w * w;
    auto entries = MakePoissonEntries(width, PoissonKind::Uniform);
    std::vector<double> diagonal(primal, 0.0);
    for (const auto& entry : entries)
    {
        if (entry.m_Row == entry.m_Column)
        {
            diagonal[entry.m_Row] += entry.m_Value;
        }
    }
    std::vector<double> schur;
    std::size_t constraint = 0;
    for (std::size_t bz = 0; bz + 1 < w; bz += 4)
    {
        for (std::size_t by = 0; by + 1 < w; by += 4)
        {
            for (std::size_t bx = 0; bx + 1 < w; bx += 4)
            {
                const std::size_t row = primal + constraint;
                double schurDiagonal = 0.0;
                for (std::size_t dz = 0; dz < 2; ++dz)
                {
                    for (std::size_t dy = 0; dy < 2; ++dy)
                    {
                        for (std::size_t dx = 0; dx < 2; ++dx)
                        {
                            const std::size_t cell = (bx + dx) + w * ((by + dy) + w * (bz + dz));
                            constexpr double weight = 1.0 / 8.0;
                            entries.push_back({ row, cell, weight });
                            entries.push_back({ cell, row, weight });
                            schurDiagonal += weight * weight / diagonal[cell];
                        }
                    }
                }
                schur.push_back(schurDiagonal);
                ++constraint;
            }
        }
    }
    const std::size_t size = primal + constraint;
    auto matrix = Sparse::FromCOO(size, size, entries);
    if (matrix.has_value() == false)
    {
        std::printf("FAILED: KKT construction\n");
        std::exit(1);
    }
    KktProblem problem{ primal, constraint, std::move(*matrix), {}, MakeRandomVector(size, 11) };
    problem.m_BlockDiagonal = diagonal;
    problem.m_BlockDiagonal.insert(problem.m_BlockDiagonal.end(), schur.begin(), schur.end());
    return problem;
}

math::GmresOptions<double> MakeGmresOptions(std::size_t restart)
{
    math::GmresOptions<double> options;
    options.m_Base.m_Tolerance = Tolerance;
    options.m_Base.m_MaxIterations = MaxIterations;
    options.m_Restart = restart;
    return options;
}

math::IterativeSolveOptions<double> MakeBaseOptions()
{
    math::IterativeSolveOptions<double> options;
    options.m_Tolerance = Tolerance;
    options.m_MaxIterations = MaxIterations;
    return options;
}

// GMRES(m) と右前処理を計測します。workspace は lambda が所有し、計測の全サンプルで再利用します。
template<class TOperator, class TPreconditioner>
void MeasureGmres(const char* label, const TOperator& op, std::span<const double> rhs, std::size_t restart,
    const TPreconditioner& preconditioner, std::size_t preconditionerBytes, const MeasureOptions& measureOptions = {})
{
    math::GmresWorkspace<double> workspace;
    const auto options = MakeGmresOptions(restart);
    Measure(label, op.GetSize(), measureOptions, [&](std::vector<double>& solution, std::size_t& applyCount)
    {
        const CountingOperator<TOperator> counting{ &op };
        const auto result = math::SolveMatrixFreePreconditionedGMRES<double>(counting, rhs, solution, preconditioner, workspace, options);
        applyCount = counting.m_ApplyCount;
        return result;
    }, [&]()
    {
        return workspace.GetStorageBytes() + preconditionerBytes;
    });
}

// BiCGSTAB（AC01）と右前処理を計測します。workspace はベクトル 6 本の固定量です。
template<class TOperator, class TPreconditioner>
void MeasureBiCGStab(const char* label, const TOperator& op, std::span<const double> rhs,
    const TPreconditioner& preconditioner, std::size_t preconditionerBytes, const MeasureOptions& measureOptions = {})
{
    math::BiCGStabWorkspace<double> workspace;
    const auto options = MakeBaseOptions();
    Measure(label, op.GetSize(), measureOptions, [&](std::vector<double>& solution, std::size_t& applyCount)
    {
        const CountingOperator<TOperator> counting{ &op };
        const auto result = math::SolveMatrixFreePreconditionedBiCGSTAB<double>(counting, rhs, solution, preconditioner, workspace, options);
        applyCount = counting.m_ApplyCount;
        return result;
    }, [&]()
    {
        return workspace.GetStorageBytes() + preconditionerBytes;
    });
}

// MINRES（AC03）と SPD 前処理を計測します。workspace はベクトル 6 本の固定量です。
template<class TOperator, class TPreconditioner>
void MeasureMinres(const char* label, const TOperator& op, std::span<const double> rhs,
    const TPreconditioner& preconditioner, std::size_t preconditionerBytes, const MeasureOptions& measureOptions = {})
{
    math::MinresWorkspace<double> workspace;
    const auto options = MakeBaseOptions();
    Measure(label, op.GetSize(), measureOptions, [&](std::vector<double>& solution, std::size_t& applyCount)
    {
        const CountingOperator<TOperator> counting{ &op };
        const auto result = math::SolveMatrixFreePreconditionedMINRES<double>(counting, rhs, solution, preconditioner, workspace, options);
        applyCount = counting.m_ApplyCount;
        return result;
    }, [&]()
    {
        return workspace.GetStorageBytes() + preconditionerBytes;
    });
}

template<class TOperator, class TPreconditioner>
void MeasurePcg(const char* label, const TOperator& op, std::span<const double> rhs, const TPreconditioner& preconditioner,
    std::size_t preconditionerBytes, MeasureOptions measureOptions = {})
{
    measureOptions.m_HasWorkspace = false;
    const auto options = MakeBaseOptions();
    Measure(label, op.GetSize(), measureOptions, [&](std::vector<double>& solution, std::size_t& applyCount)
    {
        const CountingOperator<TOperator> counting{ &op };
        const auto result = math::SolveMatrixFreePCG<double>(counting, rhs, solution, preconditioner, options);
        applyCount = counting.m_ApplyCount;
        return result;
    }, [&]()
    {
        // PCG は求解ごとに作業配列 4 本を確保します（MatrixFreeSolver.inl）。保持容量としては前処理だけを数えます。
        return preconditionerBytes;
    });
}

struct Identity
{
    bool operator()(std::span<const double> input, std::span<double> output) const
    {
        std::ranges::copy(input, output.begin());
        return true;
    }
};

math::MatrixFreeJacobi<double> MakeJacobi(std::span<const double> diagonal)
{
    auto jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    if (jacobi.has_value() == false)
    {
        std::printf("FAILED: Jacobi construction\n");
        std::exit(1);
    }
    return std::move(*jacobi);
}

// KKT 用のブロック対角 SPD 前処理: 前半（primal）は L の IC(0)、後半（拘束）は Schur 補体の対角の逆数です。
// 両ブロックとも SPD なので全体も SPD で、MINRES の前処理契約を満たします。
struct BlockIncompleteCholesky
{
    const math::IncompleteCholesky0<double>* m_pPrimal = nullptr;
    std::span<const double> m_SchurDiagonal;

    bool operator()(std::span<const double> input, std::span<double> output) const
    {
        const std::size_t primal = m_pPrimal->GetSize();
        if (input.size() != primal + m_SchurDiagonal.size() || output.size() != input.size())
        {
            return false;
        }
        if ((*m_pPrimal)(input.first(primal), output.first(primal)) == false)
        {
            return false;
        }
        for (std::size_t i = 0; i < m_SchurDiagonal.size(); ++i)
        {
            output[primal + i] = input[primal + i] / m_SchurDiagonal[i];
        }
        return true;
    }
};

void RunTransport(std::uint32_t width)
{
    for (const float speed : { 2.0F, 8.0F })
    {
        const TransportProblem problem = MakeTransport(width, speed);
        const std::size_t size = problem.m_Operator.GetSize();
        std::vector<double> diagonal(size);
        Check(problem.m_Operator.GetDiagonal(diagonal) == true, "transport diagonal");
        const auto jacobi = MakeJacobi(diagonal);
        const auto start = std::chrono::steady_clock::now();
        const auto matrix = AssembleTransport(problem);
        const auto end = std::chrono::steady_clock::now();
        Check(matrix.has_value() == true, "transport CSR assembly");
        if (matrix.has_value() == false)
        {
            continue;
        }
        // 組み立てた CSR は元の演算子と丸め誤差の範囲で一致する必要があります（事前固定の閾値 1e-12）。
        const double difference = MaxApplyDifference(problem.m_Operator, *matrix, 99);
        Check(difference <= 1e-12, "transport CSR matches operator");
        std::printf("transport %u^3 speed=%.0f: CSR nnz=%zu assemble=%.2fms max|A_csr x - A x|=%.2e\n",
            width, speed, matrix->GetColumnIndices().size(), Milliseconds(end - start), difference);
        char label[64];
        for (const std::size_t restart : { std::size_t(10), std::size_t(30) })
        {
            std::snprintf(label, sizeof(label), "GMRES(%zu)+Jacobi T%u s%.0f", restart, width, speed);
            MeasureGmres(label, problem.m_Operator, problem.m_Rhs, restart, jacobi, size * sizeof(double));
        }
        std::snprintf(label, sizeof(label), "BiCGSTAB+Jacobi T%u s%.0f", width, speed);
        MeasureBiCGStab(label, problem.m_Operator, problem.m_Rhs, jacobi, size * sizeof(double));
        // ILU(0)（AC02）は組み立てた CSR から作ります。分解時間は求解時間に含めず別に出力します。
        const auto factorStart = std::chrono::steady_clock::now();
        const auto ilu = math::IncompleteLU0<double>::FromMatrix(*matrix);
        const auto factorEnd = std::chrono::steady_clock::now();
        Check(ilu.has_value() == true, "transport ILU(0)");
        if (ilu.has_value() == false)
        {
            continue;
        }
        std::printf("transport %u^3 speed=%.0f: ILU(0) factor=%.2fms storage=%zu B\n", width, speed, Milliseconds(factorEnd - factorStart),
            ilu->GetStorageBytes());
        std::snprintf(label, sizeof(label), "GMRES(10)+ILU0 T%u s%.0f", width, speed);
        MeasureGmres(label, problem.m_Operator, problem.m_Rhs, 10, *ilu, ilu->GetStorageBytes());
        std::snprintf(label, sizeof(label), "BiCGSTAB+ILU0 T%u s%.0f", width, speed);
        MeasureBiCGStab(label, problem.m_Operator, problem.m_Rhs, *ilu, ilu->GetStorageBytes());
    }
}

void RunPoisson(std::uint32_t width)
{
    for (const PoissonKind kind : { PoissonKind::Uniform, PoissonKind::Anisotropic, PoissonKind::Contrast })
    {
        const Sparse matrix = MakePoisson(width, kind);
        const std::size_t size = matrix.GetSize();
        const auto rhs = MakeRandomVector(size, 5);
        std::vector<double> diagonal(size);
        Check(matrix.GetDiagonal(diagonal) == true, "Poisson diagonal");
        const auto jacobi = MakeJacobi(diagonal);
        std::printf("Poisson %u^3 %s: nnz=%zu\n", width, PoissonName(kind), matrix.GetColumnIndices().size());
        char label[64];
        std::snprintf(label, sizeof(label), "CG P%u %s", width, PoissonName(kind));
        MeasurePcg(label, matrix, rhs, Identity{}, 0);
        std::snprintf(label, sizeof(label), "PCG(Jacobi) P%u %s", width, PoissonName(kind));
        MeasurePcg(label, matrix, rhs, jacobi, size * sizeof(double));
        const auto factorStart = std::chrono::steady_clock::now();
        const auto ic = math::IncompleteCholesky0<double>::FromMatrix(matrix);
        const auto factorEnd = std::chrono::steady_clock::now();
        Check(ic.has_value() == true, "Poisson IC(0)");
        if (ic.has_value() == false)
        {
            continue;
        }
        std::printf("Poisson %u^3 %s: IC(0) factor=%.2fms storage=%zu B\n", width, PoissonName(kind), Milliseconds(factorEnd - factorStart),
            ic->GetStorageBytes());
        std::snprintf(label, sizeof(label), "PCG(IC0) P%u %s", width, PoissonName(kind));
        MeasurePcg(label, matrix, rhs, *ic, ic->GetStorageBytes());
    }
}

void RunKkt(std::uint32_t width)
{
    const KktProblem problem = MakeKkt(width);
    const std::size_t size = problem.m_Matrix.GetSize();
    const auto blockJacobi = MakeJacobi(problem.m_BlockDiagonal);
    std::printf("KKT %u^3: n=%zu (primal %zu + constraints %zu) nnz=%zu\n", width, size, problem.m_PrimalSize,
        problem.m_ConstraintCount, problem.m_Matrix.GetColumnIndices().size());
    char label[64];
    // 既存の SPD 経路（PCG）は不定値の系を前提外とします。収束は期待せず、終了状態を記録します。
    std::snprintf(label, sizeof(label), "PCG(block) K%u", width);
    MeasurePcg(label, problem.m_Matrix, problem.m_Rhs, blockJacobi, size * sizeof(double), { false, false });
    for (const std::size_t restart : { std::size_t(10), std::size_t(30) })
    {
        std::snprintf(label, sizeof(label), "GMRES(%zu)+block K%u", restart, width);
        MeasureGmres(label, problem.m_Matrix, problem.m_Rhs, restart, blockJacobi, size * sizeof(double));
    }
    // BiCGSTAB は対称性を仮定しないため不定値の系にも適用できますが、収束は保証されません。終了状態を記録します。
    std::snprintf(label, sizeof(label), "BiCGSTAB+block K%u", width);
    MeasureBiCGStab(label, problem.m_Matrix, problem.m_Rhs, blockJacobi, size * sizeof(double), { false, true });
    // MINRES（AC03）: 前処理なし、ブロック対角 Jacobi（SPD）、ブロック IC(0)（L の IC(0) と Schur 対角、SPD）。
    std::snprintf(label, sizeof(label), "MINRES K%u", width);
    MeasureMinres(label, problem.m_Matrix, problem.m_Rhs, Identity{}, 0);
    std::snprintf(label, sizeof(label), "MINRES+block K%u", width);
    MeasureMinres(label, problem.m_Matrix, problem.m_Rhs, blockJacobi, size * sizeof(double));
    const Sparse laplacian = MakePoisson(width, PoissonKind::Uniform);
    const auto ic = math::IncompleteCholesky0<double>::FromMatrix(laplacian);
    Check(ic.has_value() == true, "KKT primal IC(0)");
    if (ic.has_value() == true)
    {
        const std::span<const double> schur = std::span<const double>(problem.m_BlockDiagonal).subspan(problem.m_PrimalSize);
        const BlockIncompleteCholesky blockIc{ &*ic, schur };
        const std::size_t bytes = ic->GetStorageBytes() + schur.size() * sizeof(double);
        std::snprintf(label, sizeof(label), "MINRES+blockIC0 K%u", width);
        MeasureMinres(label, problem.m_Matrix, problem.m_Rhs, blockIc, bytes);
        std::snprintf(label, sizeof(label), "GMRES(30)+blockIC0 K%u", width);
        MeasureGmres(label, problem.m_Matrix, problem.m_Rhs, 30, blockIc, bytes);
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
    const std::uint32_t small = isQuick ? 16U : 32U;
    const std::uint32_t large = isQuick ? 24U : 64U;
    for (const std::uint32_t width : { small, large })
    {
        RunTransport(width);
        RunPoisson(width);
        RunKkt(width);
    }
    if (g_FailureCount != 0)
    {
        std::printf("AdvancedCandidatesBenchmarks: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("AdvancedCandidatesBenchmarks: all checks passed\n");
    return 0;
}
