// Large Scale Optimization ロードマップ LO01 の計測です（Phase 3、LO00 Baseline §6）。
// 解法を追加せず、既存の公開 API だけで次の基準値を取ります。LO02 以降は同じ問題に動的次元の解法の行を加えます。
// - 拡張 Rosenbrock: 既存の固定次元 LBFGS<8> / BFGS / NewtonMinimize。既知解 x = 1。
// - 3D Poisson 二次エネルギー ½xᵀAx − bᵀx: 最小点は A·x = b の解なので、既存 MatrixFree CG / PCG（Jacobi）の反復数を基準にします。
// - HVP: 前進モード AutoHessianVectorProduct（f の HyperDual 評価 N 回）と勾配の前進差分（勾配 2 回）を、
//   AutoHessian·v と解析 Hessian·v に対して比較します。
// - CVT: 既存 OptimizeCvt2D の Lloyd / LBFGS（Geometry Sampling。GeometrySamplingBenchmarks.cpp と同じ入力を含む）。
//
// ビルド: CVT のため Geometry の .cpp を一緒にコンパイルしてリンクします（test-windows-math.ps1 の $samplingSources と同じ組）。
// 計測値は最適化を有効にした構成（Release / -O2 -DNDEBUG）で読みます。--quick は問題を小さくした確認用です。
//
// 出力: iter（反復数）、f / g / H（目的関数・勾配・Hessian の評価回数）、time（TimingSamples 回の中央値）、
// alloc（計測区間内の operator new 回数）、error（既知解との最大絶対誤差）。
// 時間は実行環境に強く依存するため参考値とし、反復数・評価回数・割当回数を主な指標にします。
//
// 判定: 既知解への収束、評価回数の決定性、HVP の参照との一致、CVT のエネルギー単調減少を Check で確認します
// （assert ではないため Release でも有効です）。
#include "Raven/Geometry/Sampling/Sampling.h"
#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include "Raven/Math/Numerical/Optimization/GradientOptimizer.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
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
bool g_IsQuick = false;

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

const char* StatusName(math::IterativeStatus status)
{
    switch (status)
    {
    case math::IterativeStatus::Converged:
        return "Converged";
    case math::IterativeStatus::MaxIterations:
        return "MaxIterations";
    case math::IterativeStatus::SingularMatrix:
        return "SingularMatrix";
    case math::IterativeStatus::LineSearchFailed:
        return "LineSearchFailed";
    case math::IterativeStatus::NonFinite:
        return "NonFinite";
    case math::IterativeStatus::InvalidArgument:
        return "InvalidArgument";
    case math::IterativeStatus::StepSizeUnderflow:
        return "StepSizeUnderflow";
    }
    return "Unknown";
}

// 計測区間を TimingSamples 回繰り返し、時間の中央値と最後の 1 回の割当回数を返します。
struct Timing
{
    double m_Milliseconds = 0.0;
    std::size_t m_Allocations = 0;
};

template<class TRun>
Timing MeasureTime(TRun&& run)
{
    std::vector<double> times;
    Timing timing;
    for (std::size_t sample = 0; sample < TimingSamples; ++sample)
    {
        g_AllocationCount = 0;
        g_IsCounting = true;
        const auto start = std::chrono::steady_clock::now();
        run();
        const auto end = std::chrono::steady_clock::now();
        g_IsCounting = false;
        times.push_back(Milliseconds(end - start));
        timing.m_Allocations = g_AllocationCount;
    }
    timing.m_Milliseconds = Median(std::move(times));
    return timing;
}

// ---- 拡張 Rosenbrock ----
// f(x) = Σ_{i 奇数番目の組} [100(x₂ᵢ − x₂ᵢ₋₁²)² + (1 − x₂ᵢ₋₁)²]。N は偶数。最小点は x = 1、f = 0。
// 汎用ラムダにして double・Dual・HyperDual のいずれでも評価できるようにします（AD の HVP 計測に使うため）。
struct RosenbrockObjective
{
    template<class TArray>
    auto operator()(const TArray& x) const
    {
        using TValue = typename TArray::value_type;
        TValue sum = TValue(0.0);
        for (std::size_t i = 0; i + 1 < x.size(); i += 2)
        {
            const TValue a = x[i + 1] - x[i] * x[i];
            const TValue b = 1.0 - x[i];
            sum = sum + 100.0 * a * a + b * b;
        }
        return sum;
    }
};

template<std::size_t N>
math::DenseVector<double, N> RosenbrockGradient(const math::DenseVector<double, N>& x)
{
    math::DenseVector<double, N> gradient{};
    for (std::size_t i = 0; i + 1 < N; i += 2)
    {
        const double a = x[i + 1] - x[i] * x[i];
        gradient[i] = -400.0 * x[i] * a - 2.0 * (1.0 - x[i]);
        gradient[i + 1] = 200.0 * a;
    }
    return gradient;
}

template<std::size_t N>
math::DenseMatrix<double, N> RosenbrockHessian(const math::DenseVector<double, N>& x)
{
    math::DenseMatrix<double, N> hessian{};
    for (std::size_t i = 0; i + 1 < N; i += 2)
    {
        hessian[i][i] = 1200.0 * x[i] * x[i] - 400.0 * x[i + 1] + 2.0;
        hessian[i][i + 1] = -400.0 * x[i];
        hessian[i + 1][i] = -400.0 * x[i];
        hessian[i + 1][i + 1] = 200.0;
    }
    return hessian;
}

template<std::size_t N>
math::DenseVector<double, N> RosenbrockStart()
{
    math::DenseVector<double, N> x{};
    for (std::size_t i = 0; i + 1 < N; i += 2)
    {
        x[i] = -1.2;
        x[i + 1] = 1.0;
    }
    return x;
}

// 評価回数を数える包装です。解法の内部に手を入れずに評価回数を比べるために使います。
struct EvaluationCounts
{
    std::size_t m_Function = 0;
    std::size_t m_Gradient = 0;
    std::size_t m_Hessian = 0;
};

enum class FixedMethod
{
    LBFGS8,
    BFGS,
    Newton
};

const char* FixedMethodName(FixedMethod method)
{
    switch (method)
    {
    case FixedMethod::LBFGS8:
        return "LBFGS<8>";
    case FixedMethod::BFGS:
        return "BFGS";
    case FixedMethod::Newton:
        return "NewtonMinimize";
    }
    return "Unknown";
}

template<std::size_t N>
math::OptimizationResult<double, N> RunFixed(FixedMethod method, EvaluationCounts& counts)
{
    constexpr double tolerance = 1e-8;
    const RosenbrockObjective objective;
    auto f = [&](const math::DenseVector<double, N>& x)
    {
        ++counts.m_Function;
        return objective(x);
    };
    auto gradient = [&](const math::DenseVector<double, N>& x)
    {
        ++counts.m_Gradient;
        return RosenbrockGradient<N>(x);
    };
    auto hessian = [&](const math::DenseVector<double, N>& x)
    {
        ++counts.m_Hessian;
        return RosenbrockHessian<N>(x);
    };
    const auto start = RosenbrockStart<N>();
    switch (method)
    {
    case FixedMethod::LBFGS8:
        return math::LBFGS<8>(f, gradient, start, tolerance, 100000);
    case FixedMethod::BFGS:
        return math::BFGS(f, gradient, start, tolerance, 100000);
    case FixedMethod::Newton:
        return math::NewtonMinimize(f, gradient, hessian, start, tolerance, 10000);
    }
    return {};
}

template<std::size_t N>
void MeasureRosenbrock()
{
    for (const FixedMethod method : {FixedMethod::LBFGS8, FixedMethod::BFGS, FixedMethod::Newton})
    {
        EvaluationCounts counts;
        const auto result = RunFixed<N>(method, counts);
        double error = 0.0;
        for (const double value : result.m_Value)
        {
            error = std::max(error, std::abs(value - 1.0));
        }
        EvaluationCounts repeated;
        const Timing timing = MeasureTime([&]()
        {
            repeated = {};
            const auto again = RunFixed<N>(method, repeated);
            Check(again.m_Iterations == result.m_Iterations, "Rosenbrock deterministic iterations");
        });
        Check(result.m_Status == math::IterativeStatus::Converged, "Rosenbrock converged");
        Check(error <= 1e-6, "Rosenbrock known solution");
        Check(repeated.m_Function == counts.m_Function && repeated.m_Gradient == counts.m_Gradient, "Rosenbrock deterministic evaluations");
        Check(result.m_FunctionEvaluations == counts.m_Function && result.m_GradientEvaluations == counts.m_Gradient, "Rosenbrock reported evaluations");
        std::printf("Rosenbrock N=%-3zu %-15s iter=%-6zu f=%-6zu g=%-6zu H=%-5zu time=%9.4f ms alloc=%zu error=%.2e status=%s\n",
            N, FixedMethodName(method), result.m_Iterations, counts.m_Function, counts.m_Gradient, counts.m_Hessian,
            timing.m_Milliseconds, timing.m_Allocations, error, StatusName(result.m_Status));
    }
}

// ---- HVP ----
// 点 x と方向 v を固定 seed で選び、H·v を 4 通りで求めて比較します。
// 参照は解析 Hessian·v。AutoHessian·v は前進モードで Hessian 全体（N(N+1)/2 回評価）を作ってから掛けます。
template<std::size_t N>
void MeasureHessianVectorProduct()
{
    std::mt19937_64 random(4242);
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    math::DenseVector<double, N> x{};
    math::DenseVector<double, N> direction{};
    for (std::size_t i = 0; i < N; ++i)
    {
        x[i] = 1.0 + 0.5 * distribution(random);
        direction[i] = distribution(random);
    }
    const auto reference = math::DenseMultiply(RosenbrockHessian<N>(x), direction);
    double referenceNorm = 0.0;
    for (const double value : reference)
    {
        referenceNorm = std::max(referenceNorm, std::abs(value));
    }

    std::size_t adEvaluations = 0;
    auto countedObjective = [&](const auto& input)
    {
        ++adEvaluations;
        return RosenbrockObjective{}(input);
    };
    const auto automatic = math::AutoHessianVectorProduct(countedObjective, x, direction);
    const std::size_t hvpEvaluations = adEvaluations;
    adEvaluations = 0;
    const auto fullHessian = math::AutoHessian(countedObjective, x);
    const std::size_t hessianEvaluations = adEvaluations;
    const auto fromHessian = math::DenseMultiply(fullHessian, direction);

    // 勾配の前進差分 (∇f(x + h·v) − ∇f(x)) / h。h = √ε·(1 + ‖x‖∞) / ‖v‖∞ とします（刻みの記録用の固定規則）。
    double xNorm = 0.0;
    double vNorm = 0.0;
    for (std::size_t i = 0; i < N; ++i)
    {
        xNorm = std::max(xNorm, std::abs(x[i]));
        vNorm = std::max(vNorm, std::abs(direction[i]));
    }
    const double step = std::sqrt(std::numeric_limits<double>::epsilon()) * (1.0 + xNorm) / vNorm;
    math::DenseVector<double, N> shifted{};
    for (std::size_t i = 0; i < N; ++i)
    {
        shifted[i] = x[i] + step * direction[i];
    }
    const auto gradientAtX = RosenbrockGradient<N>(x);
    const auto gradientAtShifted = RosenbrockGradient<N>(shifted);
    math::DenseVector<double, N> difference{};
    for (std::size_t i = 0; i < N; ++i)
    {
        difference[i] = (gradientAtShifted[i] - gradientAtX[i]) / step;
    }

    auto relativeError = [&](const math::DenseVector<double, N>& value)
    {
        double error = 0.0;
        for (std::size_t i = 0; i < N; ++i)
        {
            error = std::max(error, std::abs(value[i] - reference[i]));
        }
        return error / referenceNorm;
    };
    const double automaticError = relativeError(automatic);
    const double hessianError = relativeError(fromHessian);
    const double differenceError = relativeError(difference);
    const Timing automaticTiming = MeasureTime([&]()
    {
        const auto value = math::AutoHessianVectorProduct(RosenbrockObjective{}, x, direction);
        Check(std::isfinite(value[0]), "HVP finite");
    });
    const Timing differenceTiming = MeasureTime([&]()
    {
        const auto value = RosenbrockGradient<N>(shifted);
        Check(std::isfinite(value[0]), "gradient finite");
    });
    Check(hvpEvaluations == N, "AutoHessianVectorProduct evaluates N times");
    Check(hessianEvaluations == N * (N + 1) / 2, "AutoHessian evaluates N(N+1)/2 times");
    Check(automaticError <= 1e-12, "AutoHessianVectorProduct matches analytic");
    Check(hessianError <= 1e-12, "AutoHessian matches analytic");
    Check(differenceError <= 1e-5, "finite difference HVP matches analytic");
    std::printf("HVP N=%-3zu AutoHessianVectorProduct evals=%-4zu relerr=%.2e time=%.5f ms | AutoHessian*v evals=%-5zu relerr=%.2e | "
                "gradient forward difference gradients=2 h=%.3e relerr=%.2e time(1 gradient)=%.5f ms\n",
        N, hvpEvaluations, automaticError, automaticTiming.m_Milliseconds, hessianEvaluations, hessianError,
        step, differenceError, differenceTiming.m_Milliseconds);
}

// ---- 3D Poisson 二次エネルギー ----
// A は 7 点 Laplacian（Dirichlet 外周、格子 side³、対角 6）。x* を固定 seed で選び b = A·x* とします。
// ½xᵀAx − bᵀx の最小点は x* で、勾配 A·x − b の零点です。既存 CG / PCG の反復数を最適化側の基準値として記録します。
using Sparse = math::SparseMatrix<double>;

Sparse BuildPoisson(std::size_t side)
{
    const std::size_t size = side * side * side;
    std::vector<Sparse::Entry> entries;
    entries.reserve(size * 7);
    auto index = [side](std::size_t i, std::size_t j, std::size_t k)
    {
        return (k * side + j) * side + i;
    };
    for (std::size_t k = 0; k < side; ++k)
    {
        for (std::size_t j = 0; j < side; ++j)
        {
            for (std::size_t i = 0; i < side; ++i)
            {
                const std::size_t row = index(i, j, k);
                entries.push_back({row, row, 6.0});
                if (i > 0)
                {
                    entries.push_back({row, index(i - 1, j, k), -1.0});
                }
                if (i + 1 < side)
                {
                    entries.push_back({row, index(i + 1, j, k), -1.0});
                }
                if (j > 0)
                {
                    entries.push_back({row, index(i, j - 1, k), -1.0});
                }
                if (j + 1 < side)
                {
                    entries.push_back({row, index(i, j + 1, k), -1.0});
                }
                if (k > 0)
                {
                    entries.push_back({row, index(i, j, k - 1), -1.0});
                }
                if (k + 1 < side)
                {
                    entries.push_back({row, index(i, j, k + 1), -1.0});
                }
            }
        }
    }
    auto matrix = Sparse::FromCOO(size, size, entries);
    if (matrix.has_value() == false)
    {
        std::printf("FAILED: Poisson assembly\n");
        std::exit(1);
    }
    return std::move(*matrix);
}

struct CountingOperator
{
    const Sparse* m_pMatrix = nullptr;
    mutable std::size_t m_ApplyCount = 0;

    std::size_t GetSize() const
    {
        return m_pMatrix->GetSize();
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        ++m_ApplyCount;
        return m_pMatrix->Apply(input, output);
    }
};

double Energy(const Sparse& matrix, std::span<const double> rhs, std::span<const double> x)
{
    std::vector<double> product(x.size());
    if (matrix.Apply(x, product) == false)
    {
        return std::numeric_limits<double>::quiet_NaN();
    }
    double energy = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        energy += 0.5 * x[i] * product[i] - rhs[i] * x[i];
    }
    return energy;
}

void MeasurePoisson(std::size_t side)
{
    const Sparse matrix = BuildPoisson(side);
    const std::size_t size = matrix.GetSize();
    std::mt19937_64 random(777);
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    std::vector<double> exact(size);
    for (double& value : exact)
    {
        value = distribution(random);
    }
    std::vector<double> rhs(size);
    Check(matrix.Apply(exact, rhs), "Poisson rhs");
    const double exactEnergy = Energy(matrix, rhs, exact);
    std::vector<double> diagonal(size, 6.0);
    const auto jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    Check(jacobi.has_value(), "Poisson Jacobi");
    math::IterativeSolveOptions<double> options;
    options.m_Tolerance = 1e-10;
    options.m_MaxIterations = 20000;
    for (const bool isPreconditioned : {false, true})
    {
        CountingOperator op{&matrix};
        std::vector<double> solution(size, 0.0);
        auto solve = [&]()
        {
            std::ranges::fill(solution, 0.0);
            op.m_ApplyCount = 0;
            if (isPreconditioned)
            {
                return math::SolveMatrixFreePCG<double>(op, rhs, solution, *jacobi, options);
            }
            return math::SolveMatrixFreeCG<double>(op, rhs, solution, options);
        };
        const auto result = solve();
        const std::size_t applyCount = op.m_ApplyCount;
        double error = 0.0;
        for (std::size_t i = 0; i < size; ++i)
        {
            error = std::max(error, std::abs(solution[i] - exact[i]));
        }
        const double energyGap = Energy(matrix, rhs, solution) - exactEnergy;
        const Timing timing = MeasureTime([&]()
        {
            const auto again = solve();
            Check(again.m_Iterations == result.m_Iterations, "Poisson deterministic iterations");
        });
        Check(result.m_Status == math::MatrixFreeStatus::Converged, "Poisson converged");
        Check(error <= 1e-7, "Poisson known solution");
        std::printf("Poisson n=%-7zu %-9s iter=%-5zu apply=%-5zu time=%9.3f ms alloc=%zu residual=%.2e error=%.2e energy-gap=%.2e vectors(n doubles)=%s\n",
            size, isPreconditioned ? "PCG(Jac)" : "CG", result.m_Iterations, applyCount, timing.m_Milliseconds, timing.m_Allocations,
            result.m_RelativeResidual, error, energyGap, isPreconditioned ? "x,b + r,z,p,Ap" : "x,b + r,p,Ap");
    }
}

// ---- CVT ----
// GeometrySamplingBenchmarks.cpp（CG26 / CG27）と同じ入力: 単位正方形、密度 1 + x、Poisson disk（seed 24）の点。
// OptimizeCvt2D は EvaluateCvt2D の呼出回数と最終勾配を返さないため、反復数・エネルギーを記録し、
// 最終勾配ノルムは終了後に EvaluateCvt2D を 1 回呼んで求めます（計測時間には含めません）。
void MeasureCvt(double minDistance)
{
    geometry::PoissonOptions poisson;
    poisson.m_Seed = 24;
    poisson.m_MinDistance = minDistance;
    const auto points = geometry::SamplePoissonDisk2D(math::DVec2{1, 1}, poisson);
    Check(points.HasValue(), "CVT points");
    if (points.HasValue() == false)
    {
        return;
    }
    const std::vector<math::DVec2> region{math::DVec2{0, 0}, math::DVec2{1, 0}, math::DVec2{1, 1}, math::DVec2{0, 1}};
    for (const auto method : {geometry::CvtMethod::Lloyd, geometry::CvtMethod::LBFGS})
    {
        geometry::CvtOptions options;
        options.m_Method = method;
        options.m_Density = [](const math::DVec2& x)
        {
            return 1 + x[0];
        };
        options.m_GradientTolerance = 1e-6;
        options.m_MaxIterations = 300;
        auto run = [&]()
        {
            return geometry::OptimizeCvt2D(points->m_Points, region, options);
        };
        const auto result = run();
        Check(result.HasValue(), "CVT optimize");
        if (result.HasValue() == false)
        {
            continue;
        }
        bool isMonotone = true;
        for (std::size_t i = 1; i < result->m_Energies.size(); ++i)
        {
            isMonotone = isMonotone && result->m_Energies[i] < result->m_Energies[i - 1];
        }
        Check(isMonotone, "CVT energy decreases");
        const auto finalEvaluation = geometry::EvaluateCvt2D(result->m_Sites, region, options.m_Density);
        Check(finalEvaluation.HasValue(), "CVT final evaluation");
        double gradientNorm = std::numeric_limits<double>::quiet_NaN();
        if (finalEvaluation.HasValue())
        {
            double sum = 0.0;
            for (const auto& g : finalEvaluation->m_Gradient)
            {
                sum += g[0] * g[0] + g[1] * g[1];
            }
            gradientNorm = std::sqrt(sum);
        }
        const Timing timing = MeasureTime([&]()
        {
            const auto again = run();
            Check(again.HasValue() && again->m_Energies.size() == result->m_Energies.size(), "CVT deterministic iterations");
        });
        const char* stop = result->m_Stop == geometry::CvtStop::Converged ? "Converged"
            : result->m_Stop == geometry::CvtStop::IterationLimit ? "IterationLimit" : "LineSearchFailed";
        std::printf("CVT r=%.2f sites=%-4zu n=%-5zu %-6s iter=%-4zu energy %.10f -> %.10f |grad|=%.2e time=%9.3f ms alloc=%zu stop=%s\n",
            minDistance, result->m_Sites.size(), result->m_Sites.size() * 2, method == geometry::CvtMethod::Lloyd ? "Lloyd" : "LBFGS",
            result->m_Energies.size() - 1, result->m_Energies.front(), result->m_Energies.back(), gradientNorm,
            timing.m_Milliseconds, timing.m_Allocations, stop);
    }
}
}

// 計測区間だけ operator new を数えます（単一スレッドで実行するため同期しません）。
// 標準ライブラリが nothrow 版を使う場合（stable_sort の一時領域など）に delete と対応が崩れないよう、nothrow 版も置き換えます。
void* operator new(std::size_t size)
{
    if (g_IsCounting)
    {
        ++g_AllocationCount;
    }
    if (void* pMemory = std::malloc(size == 0 ? 1 : size))
    {
        return pMemory;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    if (g_IsCounting)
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
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--quick") == 0)
        {
            g_IsQuick = true;
        }
    }
    std::printf("LO01 Large Scale Optimization baseline%s\n", g_IsQuick ? " (--quick)" : "");
    MeasureRosenbrock<2>();
    MeasureRosenbrock<8>();
    MeasureRosenbrock<32>();
    MeasureHessianVectorProduct<8>();
    MeasureHessianVectorProduct<32>();
    if (g_IsQuick)
    {
        MeasurePoisson(8);
        MeasureCvt(0.2);
    }
    else
    {
        MeasurePoisson(16);
        MeasurePoisson(32);
        MeasureCvt(0.2);
        MeasureCvt(0.1);
    }
    if (g_FailureCount != 0)
    {
        std::printf("%d check(s) failed\n", g_FailureCount);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
