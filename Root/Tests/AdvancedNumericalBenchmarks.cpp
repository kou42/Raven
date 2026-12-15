// Advanced Numerical ロードマップ AN03 の計測です（AN00 Baseline §8「反復数・時間・workspace・割当回数の分離計測」）。
//
// ビルド: AdvancedNumericalTransportTests と同じ Physics の .cpp を一緒にコンパイルしてリンクします（スクリプト参照）。
// 計測値は最適化を有効にした構成（Release / -O2 -DNDEBUG）で読みます。
//
// 対象: 陰的輸送演算子 A = I − T（AN02）。速度は固定 seed の一様乱数、dt は陽的経路が UnstableStep を返す大きさです。
// - n: 未知数（セル数）。build: ImplicitGridTransportOperator::Create の時間。
// - solve: 同じ workspace を再利用した 2 回目以降の求解時間（TimingSamples 回の中央値）。
// - iter: Arnoldi ステップ総数。residual: 終了時の相対真残差。
// - workspace: GmresWorkspace::GetStorageBytes（容量 × 要素サイズ）。
// - alloc cold / warm: 求解区間内の operator new の回数（cold は新しい workspace、warm は再利用）。
// 参考として、速度 0（対称）の同じ格子で既存 MatrixFree CG（Jacobi 前処理）の反復数と時間も出力します。
// 時間は実行環境に強く依存するため参考値とし、反復数・割当回数・workspace を主な指標にします。
//
// 判定: 全ケースの収束、報告残差が許容値以下、GMRES の warm の割当 0 回を assert ではなく Check で確認します。
#include "Raven/Math/Numerical/LinearAlgebra/GmresSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Physics/Numerical/Transport/GridTransport.h"
#include "Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <random>
#include <vector>
using namespace Raven;
using namespace Raven::ph::numerical;

namespace
{
constexpr std::size_t TimingSamples = 5;
constexpr double Tolerance = 1e-10;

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

struct Problem
{
    ImplicitGridTransportOperator m_Operator;
    std::vector<double> m_Rhs;
    double m_BuildMilliseconds = 0.0;
};

Problem MakeProblem(std::uint32_t width, bool hasVelocity)
{
    const GridIndex extent{ width, width, width };
    const GridPosition spacing{ 1.0, 1.0, 1.0 };
    const GridPosition diffusion{ 0.5, 0.5, 0.5 };
    const std::size_t count = std::size_t(width) * width * width;
    std::mt19937 engine(2026);
    std::uniform_real_distribution<float> speed(-2.0F, 2.0F);
    std::uniform_real_distribution<double> value(0.0, 1.0);
    std::vector<math::Vec3> velocity;
    if (hasVelocity == true)
    {
        velocity.resize(count);
        for (math::Vec3& face : velocity)
        {
            face = math::Vec3(speed(engine), speed(engine), speed(engine));
        }
    }
    std::vector<double> rhs(count);
    for (double& entry : rhs)
    {
        entry = value(engine);
    }
    const auto start = std::chrono::steady_clock::now();
    auto op = ImplicitGridTransportOperator::Create(extent, spacing, 1.0, diffusion, velocity);
    const auto end = std::chrono::steady_clock::now();
    if (op.has_value() == false)
    {
        std::printf("FAILED: problem construction\n");
        std::exit(1);
    }
    return { std::move(*op), std::move(rhs), Milliseconds(end - start) };
}

template<class TSolve>
void Measure(const char* label, const Problem& problem, bool isGmres, TSolve&& solve)
{
    const std::size_t size = problem.m_Operator.GetSize();
    std::vector<double> solution(size);
    math::GmresWorkspace<double> workspace;
    // cold: 新しい workspace で 1 回目。
    std::ranges::copy(problem.m_Rhs, solution.begin());
    g_AllocationCount = 0;
    g_IsCounting = true;
    const auto first = solve(solution, workspace);
    g_IsCounting = false;
    const std::size_t coldAllocations = g_AllocationCount;
    std::vector<double> times;
    std::size_t warmAllocations = 0;
    math::MatrixFreeResult<double> result = first;
    for (std::size_t sample = 0; sample < TimingSamples; ++sample)
    {
        std::ranges::copy(problem.m_Rhs, solution.begin());
        g_AllocationCount = 0;
        g_IsCounting = true;
        const auto start = std::chrono::steady_clock::now();
        result = solve(solution, workspace);
        const auto end = std::chrono::steady_clock::now();
        g_IsCounting = false;
        warmAllocations = std::max(warmAllocations, g_AllocationCount);
        times.push_back(Milliseconds(end - start));
    }
    std::printf("%-28s n=%8zu build=%8.2fms solve=%9.2fms iter=%5zu residual=%.2e workspace=%10zu B alloc cold=%zu warm=%zu\n",
        label, size, problem.m_BuildMilliseconds, Median(times), result.m_Iterations, result.m_RelativeResidual,
        workspace.GetStorageBytes(), coldAllocations, warmAllocations);
    Check(result.m_Status == math::MatrixFreeStatus::Converged && result.m_RelativeResidual <= Tolerance, label);
    Check(first.m_Iterations == result.m_Iterations, "deterministic iteration count");
    // 既存 MatrixFree PCG は呼出ごとに作業配列を確保する設計のため、warm 0 回の判定は GMRES だけに行います。
    Check(isGmres == false || warmAllocations == 0, "GMRES warm solve allocates nothing");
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

int main()
{
    for (const std::uint32_t width : { 16U, 32U, 64U })
    {
        const Problem problem = MakeProblem(width, true);
        std::vector<double> diagonal(problem.m_Operator.GetSize());
        const bool hasDiagonal = problem.m_Operator.GetDiagonal(diagonal);
        const auto jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
        Check(hasDiagonal == true && jacobi.has_value() == true, "Jacobi construction");
        for (const std::size_t restart : { std::size_t(10), std::size_t(30) })
        {
            math::GmresOptions<double> options;
            options.m_Base.m_Tolerance = Tolerance;
            options.m_Base.m_MaxIterations = 10000;
            options.m_Restart = restart;
            char label[64];
            std::snprintf(label, sizeof(label), "GMRES(%zu) %u^3", restart, width);
            Measure(label, problem, true, [&](std::vector<double>& solution, math::GmresWorkspace<double>& workspace)
            {
                return math::SolveMatrixFreeGMRES<double>(problem.m_Operator, problem.m_Rhs, solution, workspace, options);
            });
            std::snprintf(label, sizeof(label), "GMRES(%zu)+Jacobi %u^3", restart, width);
            Measure(label, problem, true, [&](std::vector<double>& solution, math::GmresWorkspace<double>& workspace)
            {
                return math::SolveMatrixFreePreconditionedGMRES<double>(problem.m_Operator, problem.m_Rhs, solution, *jacobi, workspace, options);
            });
        }
        // 参考: 速度 0（対称）の同じ格子で、既存 MatrixFree PCG と GMRES(30)+Jacobi を比べます。
        const Problem still = MakeProblem(width, false);
        std::vector<double> stillDiagonal(still.m_Operator.GetSize());
        const bool hasStillDiagonal = still.m_Operator.GetDiagonal(stillDiagonal);
        const auto stillJacobi = math::MatrixFreeJacobi<double>::FromDiagonal(stillDiagonal);
        Check(hasStillDiagonal == true && stillJacobi.has_value() == true, "Jacobi construction (still)");
        char label[64];
        std::snprintf(label, sizeof(label), "PCG(Jacobi) still %u^3", width);
        Measure(label, still, false, [&](std::vector<double>& solution, math::GmresWorkspace<double>&)
        {
            math::IterativeSolveOptions<double> options;
            options.m_Tolerance = Tolerance;
            options.m_MaxIterations = 10000;
            return math::SolveMatrixFreePCG<double>(still.m_Operator, still.m_Rhs, solution, *stillJacobi, options);
        });
        std::snprintf(label, sizeof(label), "GMRES(30)+Jacobi still %u^3", width);
        Measure(label, still, true, [&](std::vector<double>& solution, math::GmresWorkspace<double>& workspace)
        {
            math::GmresOptions<double> options;
            options.m_Base.m_Tolerance = Tolerance;
            options.m_Base.m_MaxIterations = 10000;
            return math::SolveMatrixFreePreconditionedGMRES<double>(still.m_Operator, still.m_Rhs, solution, *stillJacobi, workspace, options);
        });
    }
    if (g_FailureCount != 0)
    {
        std::printf("AdvancedNumericalBenchmarks: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("AdvancedNumericalBenchmarks: all checks passed\n");
    return 0;
}
