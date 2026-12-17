// Large Scale Optimization ロードマップ LA00 の計測です（Phase 3 Advanced Candidates、Roadmap §6・§13）。
// LA01 で C・D に trust region 型 Newton-CG（MinimizeTrustRegionNewtonCG）の行を追加しました（Roadmap §14）。
// LA02 で C・D に前処理付き trust region 型（MinimizePreconditionedTrustRegionNewtonCG）の行（PrecTR）を追加しました（Roadmap §15）。
// C の前処理は問題ごとの固定対角（二次関数は Hessian の対角 dᵢ、σ 倍 Rosenbrock は S² = diag(1, σ², …)）、
// D の前処理は現在点の Hessian 対角の絶対値（下限付き、JacobiPreconditioner）です。判定は決定性のみで、結果は記録だけです。
// LA03 で C・D に同じ前処理を使う前処理付き L-BFGS（LBFGS-M）と line search 型 Newton-CG（NewtonCG-M）の行を追加しました（Roadmap §16）。
// 解法を追加せず、既存の公開 API（LO02 の MinimizeLBFGS、LO03 の MinimizeNewtonCG、前進・逆モード AD）だけで、
// 無拘束系の Advanced Candidates（matrix-free HVP、変数 scaling、trust region）の判断材料を取ります。
// - A. HVP の費用: 拡張 Rosenbrock（固定次元 N）で、f・解析勾配・逆モード勾配（ReverseGradient）・解析 H·v・
//   勾配の前進差分 H·v・前進モード AD の H·v（AutoHessianVectorProduct、f の HyperDual 評価 N 回）の 1 回あたり時間を比べます。
// - B. Newton-CG の Hessian 作用の作り方: 同じ問題を MinimizeNewtonCG で解き、解析・勾配差分・前進 AD の 3 通りで
//   反復数、評価回数、Hessian 作用回数、時間を比べます。
// - C. 変数 scaling: 条件数 κ を変えた対角二次関数と、偶数番目の変数を σ 倍した拡張 Rosenbrock で、
//   MinimizeLBFGS / MinimizeNewtonCG の反復・評価回数の増え方を記録します（scaling の機能は追加しません）。
// - D. 非凸: 連鎖 Rosenbrock、二重井戸の連鎖、拡張 Rosenbrock で、Newton-CG の負曲率の回数と直線探索の後退回数を記録します
//   （trust region の要否の判断材料）。
//
// 出力: iter（受理した反復数）、evals（Evaluate 回数）、Hv（Hessian 作用回数）、neg（負曲率で打ち切った外側反復数）、
// back（Newton-CG の直線探索で刻みを縮めた回数 = evals − 1 − iter）、time（TimingSamples 回の中央値）、
// error（既知解との最大絶対誤差）。時間は実行環境に強く依存するため参考値とし、反復数・評価回数を主な指標にします。
//
// 判定は assert ではなく Check で行い（Release でも有効）、閾値は各 Check に記載した値で事前に固定しています。
// ビルド: Math のヘッダーのみです（追加の .cpp は不要）。--quick は問題を小さくした確認用です。
#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h"
#include "Raven/Math/AutomaticDifferentiation/Reverse/ReverseGradient.h"
#include "Raven/Math/Numerical/Optimization/DynamicLbfgs.h"
#include "Raven/Math/Numerical/Optimization/NewtonCG.h"
#include "Raven/Math/Numerical/Optimization/PreconditionedTrustRegionNewtonCG.h"
#include "Raven/Math/Numerical/Optimization/TrustRegionNewtonCG.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <span>
#include <utility>
#include <vector>
using namespace Raven;

namespace
{
constexpr std::size_t TimingSamples = 5;

int g_FailureCount = 0;
bool g_IsQuick = false;
// 計測対象の計算が最適化で消えないよう、結果を足し込む先です。
volatile double g_Sink = 0.0;

void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

double Median(std::vector<double> values)
{
    std::ranges::sort(values);
    return values[values.size() / 2];
}

// run を TimingSamples 回実行し、時間（ミリ秒）の中央値を返します。
template<class TRun>
double MeasureMilliseconds(TRun&& run)
{
    std::vector<double> times;
    for (std::size_t sample = 0; sample < TimingSamples; ++sample)
    {
        const auto start = std::chrono::steady_clock::now();
        run();
        const auto end = std::chrono::steady_clock::now();
        times.push_back(std::chrono::duration<double, std::milli>(end - start).count());
    }
    return Median(std::move(times));
}

using Status = math::LargeScaleOptimizationStatus;

const char* StatusName(Status status)
{
    switch (status)
    {
    case Status::Converged:
        return "Converged";
    case Status::IterationLimit:
        return "IterationLimit";
    case Status::InvalidInput:
        return "InvalidInput";
    case Status::EvaluationFailure:
        return "EvaluationFailure";
    case Status::NonFinite:
        return "NonFinite";
    case Status::LineSearchFailed:
        return "LineSearchFailed";
    }
    return "Unknown";
}

double MaxAbs(std::span<const double> values)
{
    double result = 0.0;
    for (const double value : values)
    {
        result = std::max(result, std::abs(value));
    }
    return result;
}

double Norm2(std::span<const double> values)
{
    double sum = 0.0;
    for (const double value : values)
    {
        sum += value * value;
    }
    return std::sqrt(sum);
}

// ---- 拡張 Rosenbrock ----
// f(x) = Σ_{i 偶数} [100(x_{i+1} − x_i²)² + (1 − x_i)²]（n は偶数）。最小点は x = 1、f = 0。

// double・HyperDual・逆モード Variable のいずれでも評価できる形です。
// Variable は double からの構築を持たないため、和は最初の項から始めます。
struct RosenbrockGeneric
{
    template<class TArray>
    auto operator()(const TArray& x) const
    {
        auto term = [&](std::size_t i)
        {
            const auto a = x[i + 1] - x[i] * x[i];
            const auto b = 1.0 - x[i];
            return 100.0 * a * a + b * b;
        };
        auto sum = term(0);
        for (std::size_t i = 2; i + 1 < x.size(); i += 2)
        {
            sum = sum + term(i);
        }
        return sum;
    }
};

void RosenbrockGradient(std::span<const double> x, std::span<double> gradient)
{
    for (std::size_t i = 0; i + 1 < x.size(); i += 2)
    {
        const double a = x[i + 1] - x[i] * x[i];
        gradient[i] = -400.0 * x[i] * a - 2.0 * (1.0 - x[i]);
        gradient[i + 1] = 200.0 * a;
    }
}

void RosenbrockHessianProduct(std::span<const double> x, std::span<const double> direction, std::span<double> product)
{
    for (std::size_t i = 0; i + 1 < x.size(); i += 2)
    {
        const double h00 = 1200.0 * x[i] * x[i] - 400.0 * x[i + 1] + 2.0;
        const double h01 = -400.0 * x[i];
        product[i] = h00 * direction[i] + h01 * direction[i + 1];
        product[i + 1] = h01 * direction[i] + 200.0 * direction[i + 1];
    }
}

std::vector<double> RosenbrockStart(std::size_t size)
{
    std::vector<double> x(size);
    for (std::size_t i = 0; i + 1 < size; i += 2)
    {
        x[i] = -1.2;
        x[i + 1] = 1.0;
    }
    return x;
}

// 勾配の前進差分 (∇f(x + h·v) − ∇f(x)) / h。h = √ε(1 + ‖x‖∞) / ‖v‖∞（LO01・LO04 と同じ規則）。
// ∇f(x) は呼出側が渡します（Newton-CG では現在点の勾配を保持できるため、H·v 1 回あたりの追加の勾配評価は 1 回です）。
void DifferenceHessianProduct(std::span<const double> x, std::span<const double> gradientAtX, std::span<const double> direction,
    std::span<double> shifted, std::span<double> product)
{
    const double step = std::sqrt(std::numeric_limits<double>::epsilon()) * (1.0 + MaxAbs(x)) / MaxAbs(direction);
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        shifted[i] = x[i] + step * direction[i];
    }
    RosenbrockGradient(shifted, product);
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        product[i] = (product[i] - gradientAtX[i]) / step;
    }
}

// ---- A. HVP の費用 ----
// 点 x と方向 v は固定 seed で選びます。1 回の計算が短いため、Repeats 回まとめて計り 1 回あたりに直します。
template<std::size_t N>
void MeasureHessianVectorCost()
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
    const std::span<const double> xSpan(x.data(), N);
    const std::span<const double> directionSpan(direction.data(), N);

    std::vector<double> reference(N);
    RosenbrockHessianProduct(xSpan, directionSpan, reference);
    const double referenceNorm = MaxAbs(reference);
    std::vector<double> gradient(N);
    RosenbrockGradient(xSpan, gradient);
    const double gradientNorm = MaxAbs(gradient);

    // 逆モード勾配と解析勾配の一致（相対 1e−12 以下）。
    math::Tape<double> tape;
    const auto reverse = math::ReverseGradient(tape, RosenbrockGeneric{}, x);
    double reverseError = 0.0;
    for (std::size_t i = 0; i < N; ++i)
    {
        reverseError = std::max(reverseError, std::abs(reverse.m_Gradient[i] - gradient[i]));
    }
    Check(reverse.m_IsValid && reverseError <= 1e-12 * gradientNorm, "reverse gradient matches analytic");

    // 前進 AD の H·v と解析 H·v の一致（相対 1e−12 以下）。f の評価回数は N 回。
    std::size_t adEvaluations = 0;
    auto counted = [&](const auto& input)
    {
        ++adEvaluations;
        return RosenbrockGeneric{}(input);
    };
    const auto automatic = math::AutoHessianVectorProduct(counted, x, direction);
    double automaticError = 0.0;
    for (std::size_t i = 0; i < N; ++i)
    {
        automaticError = std::max(automaticError, std::abs(automatic[i] - reference[i]));
    }
    Check(adEvaluations == N, "forward AD HVP evaluates f N times");
    Check(automaticError <= 1e-12 * referenceNorm, "forward AD HVP matches analytic");

    // 勾配差分の H·v（相対 1e−5 以下）。
    std::vector<double> shifted(N);
    std::vector<double> difference(N);
    DifferenceHessianProduct(xSpan, gradient, directionSpan, shifted, difference);
    double differenceError = 0.0;
    for (std::size_t i = 0; i < N; ++i)
    {
        differenceError = std::max(differenceError, std::abs(difference[i] - reference[i]));
    }
    Check(differenceError <= 1e-5 * referenceNorm, "difference HVP close to analytic");

    const std::size_t repeats = g_IsQuick ? 20 : std::max<std::size_t>(20, 200000 / (N * N / 8 + N));
    std::vector<double> product(N);
    // 入力が反復の間で不変だと、コンパイラが計算をループの外へ出して 1 回分しか計らない場合があります（clang で確認）。
    // volatile の g_Sink を読んで point[0] を毎回設定し直し、各反復で計算が行われるようにします（0 倍なので値は x と同じです）。
    math::DenseVector<double, N> point = x;
    const std::span<const double> pointSpan(point.data(), N);
    auto touch = [&]()
    {
        point[0] = x[0] + 0.0 * g_Sink;
    };
    const double functionTime = MeasureMilliseconds([&]()
    {
        for (std::size_t r = 0; r < repeats; ++r)
        {
            touch();
            g_Sink = g_Sink + RosenbrockGeneric{}(point);
        }
    });
    const double gradientTime = MeasureMilliseconds([&]()
    {
        for (std::size_t r = 0; r < repeats; ++r)
        {
            touch();
            RosenbrockGradient(pointSpan, product);
            g_Sink = g_Sink + product[0];
        }
    });
    const double reverseTime = MeasureMilliseconds([&]()
    {
        for (std::size_t r = 0; r < repeats; ++r)
        {
            touch();
            const auto value = math::ReverseGradient(tape, RosenbrockGeneric{}, point);
            g_Sink = g_Sink + value.m_Gradient[0];
        }
    });
    const double analyticTime = MeasureMilliseconds([&]()
    {
        for (std::size_t r = 0; r < repeats; ++r)
        {
            touch();
            RosenbrockHessianProduct(pointSpan, directionSpan, product);
            g_Sink = g_Sink + product[0];
        }
    });
    const double differenceTime = MeasureMilliseconds([&]()
    {
        for (std::size_t r = 0; r < repeats; ++r)
        {
            touch();
            DifferenceHessianProduct(pointSpan, gradient, directionSpan, shifted, product);
            g_Sink = g_Sink + product[0];
        }
    });
    const double automaticTime = MeasureMilliseconds([&]()
    {
        for (std::size_t r = 0; r < repeats; ++r)
        {
            touch();
            const auto value = math::AutoHessianVectorProduct(RosenbrockGeneric{}, point, direction);
            g_Sink = g_Sink + value[0];
        }
    });
    auto perCall = [&](double milliseconds)
    {
        return milliseconds * 1e6 / static_cast<double>(repeats);
    };
    const double gradientPerCall = perCall(gradientTime);
    std::printf("HVP cost N=%-4zu (ns/call, ratio to analytic gradient) f=%.1f (%.2f) grad=%.1f (1.00) reverse grad=%.1f (%.2f) "
                "Hv analytic=%.1f (%.2f) Hv difference=%.1f (%.2f) Hv forward AD=%.1f (%.2f)\n",
        N, perCall(functionTime), perCall(functionTime) / gradientPerCall, gradientPerCall,
        perCall(reverseTime), perCall(reverseTime) / gradientPerCall, perCall(analyticTime), perCall(analyticTime) / gradientPerCall,
        perCall(differenceTime), perCall(differenceTime) / gradientPerCall, perCall(automaticTime), perCall(automaticTime) / gradientPerCall);
    std::printf("HVP error N=%-4zu relative to analytic: forward AD=%.2e difference=%.2e (reverse gradient=%.2e, tape nodes=%zu)\n",
        N, automaticError / referenceNorm, differenceError / referenceNorm, reverseError / gradientNorm, reverse.m_NodeCount);
}

// ---- B. Newton-CG の Hessian 作用の作り方 ----

// 動的次元の拡張 Rosenbrock。Evaluate のたびに最後の点と勾配を保持し、勾配差分の H·v が ∇f(x) を再計算しないようにします。
struct RosenbrockObjective
{
    std::size_t m_Size = 0;
    mutable std::vector<double> m_LastPoint;
    mutable std::vector<double> m_LastGradient;

    std::size_t GetSize() const
    {
        return m_Size;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        value = 0.0;
        for (std::size_t i = 0; i + 1 < x.size(); i += 2)
        {
            const double a = x[i + 1] - x[i] * x[i];
            const double b = 1.0 - x[i];
            value += 100.0 * a * a + b * b;
        }
        RosenbrockGradient(x, gradient);
        m_LastPoint.assign(x.begin(), x.end());
        m_LastGradient.assign(gradient.begin(), gradient.end());
        return true;
    }
};

struct AnalyticHessian
{
    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        RosenbrockHessianProduct(x, direction, product);
        return true;
    }
};

// MinimizeNewtonCG は Apply の x に直前に Evaluate した点を渡すため、そこで保持した勾配を ∇f(x) として使います。
// 保持した点と x が一致しない場合は勾配を計算し直し、その回数も数えます。
struct DifferenceHessian
{
    const RosenbrockObjective* m_pObjective = nullptr;
    mutable std::vector<double> m_Shifted;
    mutable std::vector<double> m_Gradient;
    mutable std::size_t m_GradientEvaluations = 0;

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        m_Shifted.resize(x.size());
        const bool isCached = std::ranges::equal(x, m_pObjective->m_LastPoint);
        if (isCached == false)
        {
            m_Gradient.resize(x.size());
            RosenbrockGradient(x, m_Gradient);
            ++m_GradientEvaluations;
        }
        const std::span<const double> gradientAtX = isCached ? std::span<const double>(m_pObjective->m_LastGradient) : std::span<const double>(m_Gradient);
        DifferenceHessianProduct(x, gradientAtX, direction, m_Shifted, product);
        ++m_GradientEvaluations;
        return true;
    }
};

template<std::size_t N>
struct ForwardAutoHessian
{
    mutable std::size_t m_FunctionEvaluations = 0;

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        math::DenseVector<double, N> point{};
        math::DenseVector<double, N> vector{};
        std::copy(x.begin(), x.end(), point.begin());
        std::copy(direction.begin(), direction.end(), vector.begin());
        const auto value = math::AutoHessianVectorProduct(RosenbrockGeneric{}, point, vector);
        std::copy(value.begin(), value.end(), product.begin());
        m_FunctionEvaluations += N;
        return true;
    }
};

template<std::size_t N>
void MeasureNewtonHessianVariants()
{
    math::NewtonCgOptions<double> options;
    options.m_Base.m_Tolerance = 1e-8;
    math::NewtonCgWorkspace<double> workspace;
    workspace.Reserve(N);

    auto solve = [&](const auto& hessian, RosenbrockObjective& objective, std::vector<double>& solution)
    {
        solution = RosenbrockStart(N);
        return math::MinimizeNewtonCG(objective, hessian, std::span<double>(solution), workspace, options);
    };
    auto knownError = [](const std::vector<double>& solution)
    {
        double error = 0.0;
        for (const double value : solution)
        {
            error = std::max(error, std::abs(value - 1.0));
        }
        return error;
    };

    RosenbrockObjective objective{N, {}, {}};
    std::vector<double> solution;

    const AnalyticHessian analytic;
    const auto analyticResult = solve(analytic, objective, solution);
    const double analyticError = knownError(solution);
    const std::vector<double> analyticSolution = solution;
    const double analyticTime = MeasureMilliseconds([&]()
    {
        std::vector<double> again;
        const auto repeated = solve(analytic, objective, again);
        Check(repeated.m_Iterations == analyticResult.m_Iterations, "Newton analytic deterministic");
    });

    DifferenceHessian difference;
    difference.m_pObjective = &objective;
    const auto differenceResult = solve(difference, objective, solution);
    const double differenceError = knownError(solution);
    const std::size_t differenceGradients = difference.m_GradientEvaluations;
    const double differenceTime = MeasureMilliseconds([&]()
    {
        std::vector<double> again;
        const auto repeated = solve(difference, objective, again);
        Check(repeated.m_Iterations == differenceResult.m_Iterations, "Newton difference deterministic");
    });

    const ForwardAutoHessian<N> automatic;
    const auto automaticResult = solve(automatic, objective, solution);
    const double automaticError = knownError(solution);
    double automaticToAnalytic = 0.0;
    for (std::size_t i = 0; i < N; ++i)
    {
        automaticToAnalytic = std::max(automaticToAnalytic, std::abs(solution[i] - analyticSolution[i]));
    }
    const std::size_t automaticFunctions = automatic.m_FunctionEvaluations;
    const double automaticTime = MeasureMilliseconds([&]()
    {
        std::vector<double> again;
        const auto repeated = solve(automatic, objective, again);
        Check(repeated.m_Iterations == automaticResult.m_Iterations, "Newton forward AD deterministic");
    });

    // 3 通りとも既知解へ収束（max|x − 1| ≤ 1e−6）。前進 AD は解析と同じ反復数。
    Check(analyticResult.m_Status == Status::Converged && analyticError <= 1e-6, "Newton analytic converged");
    Check(differenceResult.m_Status == Status::Converged && differenceError <= 1e-6, "Newton difference converged");
    Check(automaticResult.m_Status == Status::Converged && automaticError <= 1e-6, "Newton forward AD converged");
    Check(automaticResult.m_Iterations == analyticResult.m_Iterations, "Newton forward AD iterations equal analytic");
    Check(differenceGradients == differenceResult.m_HessianProducts, "difference HVP uses one extra gradient per product");

    auto print = [&](const char* name, const math::LargeScaleOptimizationResult<double>& result, const char* extraName,
                     std::size_t extra, double error, double milliseconds)
    {
        std::printf("NewtonCG Rosenbrock n=%-4zu Hv=%-10s iter=%-3zu evals=%-4zu Hv=%-5zu %s=%-7zu neg=%-3zu time=%9.3f ms error=%.2e status=%s\n",
            N, name, result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, extraName, extra,
            result.m_NegativeCurvatureSteps, milliseconds, error, StatusName(result.m_Status));
    };
    print("analytic", analyticResult, "extra", 0, analyticError, analyticTime);
    print("difference", differenceResult, "grad", differenceGradients, differenceError, differenceTime);
    print("forward AD", automaticResult, "f(HD)", automaticFunctions, automaticError, automaticTime);
    std::printf("NewtonCG Rosenbrock n=%-4zu forward AD vs analytic: max|x difference|=%.2e\n", N, automaticToAnalytic);
}

// ---- LA02: 前処理 ----

// 固定の対角 M = diag(m) の前処理です（M⁻¹r = r / m）。
struct FixedDiagonalPreconditioner
{
    std::vector<double> m_Diagonal;

    bool Apply(std::span<const double>, std::span<const double> residual, std::span<double> output) const
    {
        for (std::size_t i = 0; i < residual.size(); ++i)
        {
            output[i] = residual[i] / m_Diagonal[i];
        }
        return true;
    }
};

// 現在点の Hessian 対角の絶対値を M とする前処理です（問題の HessianDiagonal を使います）。
// 非凸問題では対角が 0 や負になるため、|hᵢᵢ| に下限 JacobiFloor·max(1, max|hⱼⱼ|) を設けて正定値にします（計測用の選択で、判定しません）。
template<class TProblem>
struct JacobiPreconditioner
{
    static constexpr double JacobiFloor = 1e-6;

    const TProblem* m_pProblem = nullptr;
    mutable std::vector<double> m_Diagonal;

    bool Apply(std::span<const double> x, std::span<const double> residual, std::span<double> output) const
    {
        m_Diagonal.resize(x.size());
        m_pProblem->HessianDiagonal(x, std::span<double>(m_Diagonal));
        double largest = 1.0;
        for (const double value : m_Diagonal)
        {
            largest = std::max(largest, std::abs(value));
        }
        const double floor = JacobiFloor * largest;
        for (std::size_t i = 0; i < residual.size(); ++i)
        {
            output[i] = residual[i] / std::max(std::abs(m_Diagonal[i]), floor);
        }
        return true;
    }
};

// ---- C. 変数 scaling ----

// 対角二次関数 ½Σdᵢ(xᵢ − 1)²、dᵢ = κ^{i/(n−1)}（条件数 κ）。最小点 x = 1、f = 0。
struct ScaledQuadratic
{
    std::vector<double> m_Diagonal;

    ScaledQuadratic(std::size_t size, double condition)
    {
        for (std::size_t i = 0; i < size; ++i)
        {
            m_Diagonal.push_back(std::pow(condition, static_cast<double>(i) / static_cast<double>(size - 1)));
        }
    }

    std::size_t GetSize() const
    {
        return m_Diagonal.size();
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        value = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            const double difference = x[i] - 1.0;
            value += 0.5 * m_Diagonal[i] * difference * difference;
            gradient[i] = m_Diagonal[i] * difference;
        }
        return true;
    }

    bool Apply(std::span<const double>, std::span<const double> direction, std::span<double> product) const
    {
        for (std::size_t i = 0; i < direction.size(); ++i)
        {
            product[i] = m_Diagonal[i] * direction[i];
        }
        return true;
    }
};

// 偶数番目の変数を σ 倍した拡張 Rosenbrock g(y) = f(S·y)、S = diag(1, σ, 1, σ, …)。最小点 y = S⁻¹·1。
// ∇g = S·∇f(Sy)、∇²g·v = S·∇²f(Sy)·S·v。
struct ScaledRosenbrock
{
    std::size_t m_Size = 0;
    double m_Scale = 1.0;
    mutable std::vector<double> m_Point;
    mutable std::vector<double> m_Vector;

    std::size_t GetSize() const
    {
        return m_Size;
    }

    double Factor(std::size_t i) const
    {
        return (i % 2 == 1) ? m_Scale : 1.0;
    }

    void ToOriginal(std::span<const double> y, std::vector<double>& x) const
    {
        x.resize(y.size());
        for (std::size_t i = 0; i < y.size(); ++i)
        {
            x[i] = Factor(i) * y[i];
        }
    }

    bool Evaluate(std::span<const double> y, double& value, std::span<double> gradient) const
    {
        ToOriginal(y, m_Point);
        value = 0.0;
        for (std::size_t i = 0; i + 1 < m_Point.size(); i += 2)
        {
            const double a = m_Point[i + 1] - m_Point[i] * m_Point[i];
            const double b = 1.0 - m_Point[i];
            value += 100.0 * a * a + b * b;
        }
        RosenbrockGradient(m_Point, gradient);
        for (std::size_t i = 0; i < y.size(); ++i)
        {
            gradient[i] *= Factor(i);
        }
        return true;
    }

    bool Apply(std::span<const double> y, std::span<const double> direction, std::span<double> product) const
    {
        ToOriginal(y, m_Point);
        ToOriginal(direction, m_Vector);
        RosenbrockHessianProduct(m_Point, m_Vector, product);
        for (std::size_t i = 0; i < y.size(); ++i)
        {
            product[i] *= Factor(i);
        }
        return true;
    }
};

// 解析 Hessian 作用の実装誤りを計測結果と取り違えないよう、点 x で Apply と勾配の中心差分を比べます（固定 seed の方向、相対 1e−6 以下）。
template<class TProblem>
void CheckHessianProduct(const TProblem& problem, std::span<const double> x, const char* name)
{
    const std::size_t size = x.size();
    std::mt19937_64 random(99);
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    std::vector<double> direction(size);
    for (double& value : direction)
    {
        value = distribution(random);
    }
    std::vector<double> product(size);
    (void)problem.Apply(x, direction, product);
    const double step = 1e-5 * (1.0 + MaxAbs(x)) / MaxAbs(direction);
    std::vector<double> plus(size);
    std::vector<double> minus(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        plus[i] = x[i] + step * direction[i];
        minus[i] = x[i] - step * direction[i];
    }
    std::vector<double> gradientPlus(size);
    std::vector<double> gradientMinus(size);
    double value = 0.0;
    (void)problem.Evaluate(plus, value, gradientPlus);
    (void)problem.Evaluate(minus, value, gradientMinus);
    double error = 0.0;
    for (std::size_t i = 0; i < size; ++i)
    {
        error = std::max(error, std::abs((gradientPlus[i] - gradientMinus[i]) / (2.0 * step) - product[i]));
    }
    Check(error <= 1e-6 * std::max(1.0, MaxAbs(product)), name);
}

// 初期点の勾配ノルムに対する相対許容値 1e−8 で解き、結果を表示して返します。
template<class TProblem>
void SolveBoth(const char* label, const TProblem& problem, std::vector<double> start, std::span<const double> expected,
    bool requireConvergence, std::vector<double> preconditionerDiagonal)
{
    std::vector<double> gradient(start.size());
    double value = 0.0;
    (void)problem.Evaluate(start, value, gradient);
    const double tolerance = 1e-8 * Norm2(gradient);
    CheckHessianProduct(problem, start, "scaling Hessian product matches gradient difference");

    math::LbfgsOptions<double> lbfgsOptions;
    lbfgsOptions.m_Base.m_Tolerance = tolerance;
    lbfgsOptions.m_Base.m_MaxIterations = 20000;
    math::LbfgsWorkspace<double> lbfgsWorkspace;
    lbfgsWorkspace.Reserve(start.size(), lbfgsOptions.m_History);
    math::NewtonCgOptions<double> newtonOptions;
    newtonOptions.m_Base.m_Tolerance = tolerance;
    newtonOptions.m_Base.m_MaxIterations = 20000;
    math::NewtonCgWorkspace<double> newtonWorkspace;
    newtonWorkspace.Reserve(start.size());

    auto error = [&](const std::vector<double>& solution)
    {
        double result = 0.0;
        for (std::size_t i = 0; i < solution.size(); ++i)
        {
            result = std::max(result, std::abs(solution[i] - expected[i]) / std::max(1.0, std::abs(expected[i])));
        }
        return result;
    };

    std::vector<double> lbfgsSolution = start;
    const auto lbfgs = math::MinimizeLBFGS(problem, std::span<double>(lbfgsSolution), lbfgsWorkspace, lbfgsOptions);
    const double lbfgsTime = MeasureMilliseconds([&]()
    {
        std::vector<double> again = start;
        const auto repeated = math::MinimizeLBFGS(problem, std::span<double>(again), lbfgsWorkspace, lbfgsOptions);
        Check(repeated.m_Iterations == lbfgs.m_Iterations && repeated.m_Evaluations == lbfgs.m_Evaluations, "scaling LBFGS deterministic");
    });
    std::vector<double> newtonSolution = start;
    const auto newton = math::MinimizeNewtonCG(problem, problem, std::span<double>(newtonSolution), newtonWorkspace, newtonOptions);
    const double newtonTime = MeasureMilliseconds([&]()
    {
        std::vector<double> again = start;
        const auto repeated = math::MinimizeNewtonCG(problem, problem, std::span<double>(again), newtonWorkspace, newtonOptions);
        Check(repeated.m_Iterations == newton.m_Iterations && repeated.m_HessianProducts == newton.m_HessianProducts, "scaling Newton deterministic");
    });
    // LA01: trust region 型 Newton-CG（既定の Δ₀ = 1、強制項上限 0.5 は line search 型と同じ）。基準構成でも判定せず記録のみです。
    math::TrustRegionOptions<double> trustOptions;
    trustOptions.m_Base.m_Tolerance = tolerance;
    trustOptions.m_Base.m_MaxIterations = 20000;
    math::TrustRegionWorkspace<double> trustWorkspace;
    trustWorkspace.Reserve(start.size());
    std::vector<double> trustSolution = start;
    const auto trust = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(trustSolution), trustWorkspace, trustOptions);
    const double trustTime = MeasureMilliseconds([&]()
    {
        std::vector<double> again = start;
        const auto repeated = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(again), trustWorkspace, trustOptions);
        Check(repeated.m_Iterations == trust.m_Iterations && repeated.m_HessianProducts == trust.m_HessianProducts, "scaling trust region deterministic");
    });
    // LA02: 前処理付き trust region 型（固定対角 M、Δ₀ = 1 は M ノルムの値）。判定は決定性のみで、結果は記録のみです。
    const FixedDiagonalPreconditioner preconditioner{std::move(preconditionerDiagonal)};
    math::PreconditionedTrustRegionWorkspace<double> preconditionedWorkspace;
    preconditionedWorkspace.Reserve(start.size());
    std::vector<double> preconditionedSolution = start;
    const auto preconditioned = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner,
        std::span<double>(preconditionedSolution), preconditionedWorkspace, trustOptions);
    const double preconditionedTime = MeasureMilliseconds([&]()
    {
        std::vector<double> again = start;
        const auto repeated = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(again),
            preconditionedWorkspace, trustOptions);
        Check(repeated.m_Iterations == preconditioned.m_Iterations && repeated.m_HessianProducts == preconditioned.m_HessianProducts,
            "scaling preconditioned trust region deterministic");
    });
    // LA03: 同じ固定対角 M を使う前処理付き L-BFGS と line search 型 Newton-CG。判定は決定性のみで、結果は記録のみです。
    std::vector<double> scaledLbfgsSolution = start;
    const auto scaledLbfgs = math::MinimizePreconditionedLBFGS(problem, preconditioner, std::span<double>(scaledLbfgsSolution), lbfgsWorkspace,
        lbfgsOptions);
    const double scaledLbfgsTime = MeasureMilliseconds([&]()
    {
        std::vector<double> again = start;
        const auto repeated = math::MinimizePreconditionedLBFGS(problem, preconditioner, std::span<double>(again), lbfgsWorkspace, lbfgsOptions);
        Check(repeated.m_Iterations == scaledLbfgs.m_Iterations && repeated.m_Evaluations == scaledLbfgs.m_Evaluations,
            "scaling preconditioned LBFGS deterministic");
    });
    std::vector<double> scaledNewtonSolution = start;
    const auto scaledNewton = math::MinimizePreconditionedNewtonCG(problem, problem, preconditioner, std::span<double>(scaledNewtonSolution),
        newtonWorkspace, newtonOptions);
    const double scaledNewtonTime = MeasureMilliseconds([&]()
    {
        std::vector<double> again = start;
        const auto repeated = math::MinimizePreconditionedNewtonCG(problem, problem, preconditioner, std::span<double>(again), newtonWorkspace,
            newtonOptions);
        Check(repeated.m_Iterations == scaledNewton.m_Iterations && repeated.m_HessianProducts == scaledNewton.m_HessianProducts,
            "scaling preconditioned Newton deterministic");
    });
    const double lbfgsError = error(lbfgsSolution);
    const double newtonError = error(newtonSolution);
    // 基準の構成（κ = 1、σ = 1）では両方が収束し、相対誤差 1e−6 以下であることを確認します。他の構成は記録のみです。
    if (requireConvergence)
    {
        Check(lbfgs.m_Status == Status::Converged && lbfgsError <= 1e-6, "scaling baseline LBFGS converged");
        Check(newton.m_Status == Status::Converged && newtonError <= 1e-6, "scaling baseline Newton converged");
    }
    std::printf("%-32s LBFGS    iter=%-6zu evals=%-6zu time=%9.3f ms error=%.2e status=%s\n",
        label, lbfgs.m_Iterations, lbfgs.m_Evaluations, lbfgsTime, lbfgsError, StatusName(lbfgs.m_Status));
    std::printf("%-32s NewtonCG iter=%-6zu evals=%-6zu Hv=%-6zu neg=%-3zu time=%9.3f ms error=%.2e status=%s\n",
        label, newton.m_Iterations, newton.m_Evaluations, newton.m_HessianProducts, newton.m_NegativeCurvatureSteps,
        newtonTime, newtonError, StatusName(newton.m_Status));
    std::printf("%-32s TrustCG  iter=%-6zu evals=%-6zu Hv=%-6zu neg=%-3zu time=%9.3f ms error=%.2e status=%s\n",
        label, trust.m_Iterations, trust.m_Evaluations, trust.m_HessianProducts, trust.m_NegativeCurvatureSteps,
        trustTime, error(trustSolution), StatusName(trust.m_Status));
    std::printf("%-32s PrecTR   iter=%-6zu evals=%-6zu Hv=%-6zu neg=%-3zu time=%9.3f ms error=%.2e status=%s\n",
        label, preconditioned.m_Iterations, preconditioned.m_Evaluations, preconditioned.m_HessianProducts,
        preconditioned.m_NegativeCurvatureSteps, preconditionedTime, error(preconditionedSolution), StatusName(preconditioned.m_Status));
    std::printf("%-32s LBFGS-M  iter=%-6zu evals=%-6zu time=%9.3f ms error=%.2e status=%s\n",
        label, scaledLbfgs.m_Iterations, scaledLbfgs.m_Evaluations, scaledLbfgsTime, error(scaledLbfgsSolution), StatusName(scaledLbfgs.m_Status));
    std::printf("%-32s NewtonCG-M iter=%-6zu evals=%-6zu Hv=%-6zu neg=%-3zu time=%9.3f ms error=%.2e status=%s\n",
        label, scaledNewton.m_Iterations, scaledNewton.m_Evaluations, scaledNewton.m_HessianProducts, scaledNewton.m_NegativeCurvatureSteps,
        scaledNewtonTime, error(scaledNewtonSolution), StatusName(scaledNewton.m_Status));
}

void MeasureScaling(std::size_t size)
{
    for (const double condition : {1.0, 1e2, 1e4, 1e6})
    {
        const ScaledQuadratic problem(size, condition);
        const std::vector<double> expected(size, 1.0);
        char label[64];
        std::snprintf(label, sizeof(label), "Quadratic n=%zu kappa=%.0e", size, condition);
        // 前処理は Hessian の対角そのもの（二次関数では M = ∇²f）です。
        SolveBoth(label, problem, std::vector<double>(size, 0.0), expected, condition == 1.0, problem.m_Diagonal);
    }
    for (const double scale : {1e-2, 1.0, 1e2})
    {
        ScaledRosenbrock problem;
        problem.m_Size = size;
        problem.m_Scale = scale;
        std::vector<double> start = RosenbrockStart(size);
        std::vector<double> expected(size, 1.0);
        for (std::size_t i = 0; i < size; ++i)
        {
            start[i] /= problem.Factor(i);
            expected[i] /= problem.Factor(i);
        }
        char label[64];
        std::snprintf(label, sizeof(label), "Rosenbrock n=%zu sigma=%.0e", size, scale);
        // 前処理は変数の scale の 2 乗 S² = diag(1, σ², …) です（g の Hessian S·∇²f·S の S 倍の部分を打ち消す対角）。
        std::vector<double> diagonal(size);
        for (std::size_t i = 0; i < size; ++i)
        {
            diagonal[i] = problem.Factor(i) * problem.Factor(i);
        }
        SolveBoth(label, problem, start, expected, scale == 1.0, std::move(diagonal));
    }
}

// ---- D. 非凸 ----

// 連鎖 Rosenbrock f = Σ_{i=0}^{n−2} [100(x_{i+1} − x_i²)² + (1 − x_i)²]。x = 1 が最小点（n ≥ 4 では別の局所最小点もあります）。
struct ChainedRosenbrock
{
    std::size_t m_Size = 0;

    std::size_t GetSize() const
    {
        return m_Size;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        value = 0.0;
        std::fill(gradient.begin(), gradient.end(), 0.0);
        for (std::size_t i = 0; i + 1 < x.size(); ++i)
        {
            const double a = x[i + 1] - x[i] * x[i];
            const double b = 1.0 - x[i];
            value += 100.0 * a * a + b * b;
            gradient[i] += -400.0 * x[i] * a - 2.0 * b;
            gradient[i + 1] += 200.0 * a;
        }
        return true;
    }

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        std::fill(product.begin(), product.end(), 0.0);
        for (std::size_t i = 0; i + 1 < x.size(); ++i)
        {
            const double h00 = 1200.0 * x[i] * x[i] - 400.0 * x[i + 1] + 2.0;
            const double h01 = -400.0 * x[i];
            product[i] += h00 * direction[i] + h01 * direction[i + 1];
            product[i + 1] += h01 * direction[i] + 200.0 * direction[i + 1];
        }
        return true;
    }

    // LA02 の Jacobi 前処理用の Hessian 対角です。
    void HessianDiagonal(std::span<const double> x, std::span<double> diagonal) const
    {
        std::fill(diagonal.begin(), diagonal.end(), 0.0);
        for (std::size_t i = 0; i + 1 < x.size(); ++i)
        {
            diagonal[i] += 1200.0 * x[i] * x[i] - 400.0 * x[i + 1] + 2.0;
            diagonal[i + 1] += 200.0;
        }
    }
};

// 二重井戸の連鎖 f = Σ(¼xᵢ⁴ − ½xᵢ²) + ½μΣ(x_{i+1} − xᵢ)²（μ = 0.1）。x = 0 は鞍点（Hessian の固有値は −1 + 0〜4μ）で、
// 全成分が同符号の ±1 で f = −n/4 の最小点になります（符号の切り替わりを含む局所最小点もあります）。初期点は原点近傍の固定 seed の摂動です。
struct DoubleWellChain
{
    std::size_t m_Size = 0;
    double m_Coupling = 0.1;

    std::size_t GetSize() const
    {
        return m_Size;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        value = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            const double square = x[i] * x[i];
            value += 0.25 * square * square - 0.5 * square;
            gradient[i] = square * x[i] - x[i];
        }
        for (std::size_t i = 0; i + 1 < x.size(); ++i)
        {
            const double difference = x[i + 1] - x[i];
            value += 0.5 * m_Coupling * difference * difference;
            gradient[i] -= m_Coupling * difference;
            gradient[i + 1] += m_Coupling * difference;
        }
        return true;
    }

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            product[i] = (3.0 * x[i] * x[i] - 1.0) * direction[i];
        }
        for (std::size_t i = 0; i + 1 < x.size(); ++i)
        {
            const double difference = direction[i + 1] - direction[i];
            product[i] -= m_Coupling * difference;
            product[i + 1] += m_Coupling * difference;
        }
        return true;
    }

    // LA02 の Jacobi 前処理用の Hessian 対角です（結合項は端点で 1 本、内部で 2 本）。
    void HessianDiagonal(std::span<const double> x, std::span<double> diagonal) const
    {
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            const double links = static_cast<double>((i > 0 ? 1 : 0) + (i + 1 < x.size() ? 1 : 0));
            diagonal[i] = 3.0 * x[i] * x[i] - 1.0 + m_Coupling * links;
        }
    }
};

struct ExtendedRosenbrock
{
    std::size_t m_Size = 0;

    std::size_t GetSize() const
    {
        return m_Size;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        value = RosenbrockGeneric{}(x);
        RosenbrockGradient(x, gradient);
        return true;
    }

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        RosenbrockHessianProduct(x, direction, product);
        return true;
    }

    // LA02 の Jacobi 前処理用の Hessian 対角です。
    void HessianDiagonal(std::span<const double> x, std::span<double> diagonal) const
    {
        for (std::size_t i = 0; i + 1 < x.size(); i += 2)
        {
            diagonal[i] = 1200.0 * x[i] * x[i] - 400.0 * x[i + 1] + 2.0;
            diagonal[i + 1] = 200.0;
        }
    }
};

// 勾配ノルムの絶対許容値 1e−6 で解き、Newton-CG（強制項上限 0.5 と 1e−6）と L-BFGS の結果を記録します。
// 判定は 3 方法とも Converged であることと、評価回数の決定性です（どの停留点に着くかは判定しません）。
template<class TProblem>
void MeasureNonconvex(const char* label, const TProblem& problem, const std::vector<double>& start)
{
    const std::size_t size = start.size();
    CheckHessianProduct(problem, start, "nonconvex Hessian product matches gradient difference");
    for (const double maxForcing : {0.5, 1e-6})
    {
        math::NewtonCgOptions<double> options;
        options.m_Base.m_Tolerance = 1e-6;
        options.m_Base.m_MaxIterations = 20000;
        options.m_MaxForcing = maxForcing;
        math::NewtonCgWorkspace<double> workspace;
        workspace.Reserve(size);
        std::vector<double> solution = start;
        const auto result = math::MinimizeNewtonCG(problem, problem, std::span<double>(solution), workspace, options);
        std::vector<double> again = start;
        const auto repeated = math::MinimizeNewtonCG(problem, problem, std::span<double>(again), workspace, options);
        Check(result.m_Status == Status::Converged, "nonconvex Newton converged");
        Check(repeated.m_Evaluations == result.m_Evaluations && repeated.m_HessianProducts == result.m_HessianProducts, "nonconvex Newton deterministic");
        // Newton-CG は外側反復ごとに直線探索を行い、受理した試行も 1 回の評価に数えます（初期点の評価が 1 回）。
        const std::size_t backtracks = result.m_Evaluations - 1 - result.m_Iterations;
        std::printf("%-28s NewtonCG forcing<=%.0e iter=%-5zu evals=%-5zu Hv=%-6zu neg=%-4zu back=%-5zu f=%.10g |grad|=%.2e status=%s\n",
            label, maxForcing, result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, result.m_NegativeCurvatureSteps,
            backtracks, result.m_Objective, result.m_GradientNorm, StatusName(result.m_Status));
    }
    // LA01: trust region 型 Newton-CG（強制項上限 0.5 と 1e−6、Δ₀ = 1）。受理しなかった試行は rejected（= evals − 1 − iter）に数えます。
    for (const double maxForcing : {0.5, 1e-6})
    {
        math::TrustRegionOptions<double> options;
        options.m_Base.m_Tolerance = 1e-6;
        options.m_Base.m_MaxIterations = 20000;
        options.m_MaxForcing = maxForcing;
        math::TrustRegionWorkspace<double> workspace;
        workspace.Reserve(size);
        std::vector<double> solution = start;
        const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace, options);
        std::vector<double> again = start;
        const auto repeated = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(again), workspace, options);
        Check(repeated.m_Evaluations == result.m_Evaluations && repeated.m_HessianProducts == result.m_HessianProducts, "nonconvex trust region deterministic");
        const std::size_t rejected = result.m_Evaluations - 1 - result.m_Iterations;
        std::printf("%-28s TrustCG  forcing<=%.0e iter=%-5zu evals=%-5zu Hv=%-6zu neg=%-4zu rej=%-5zu  f=%.10g |grad|=%.2e status=%s\n",
            label, maxForcing, result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, result.m_NegativeCurvatureSteps,
            rejected, result.m_Objective, result.m_GradientNorm, StatusName(result.m_Status));
    }
    // LA02: 前処理付き trust region 型（Jacobi 前処理、強制項上限 0.5 と 1e−6、Δ₀ = 1）。判定は決定性のみです。
    const JacobiPreconditioner<TProblem> preconditioner{&problem, {}};
    for (const double maxForcing : {0.5, 1e-6})
    {
        math::TrustRegionOptions<double> options;
        options.m_Base.m_Tolerance = 1e-6;
        options.m_Base.m_MaxIterations = 20000;
        options.m_MaxForcing = maxForcing;
        math::PreconditionedTrustRegionWorkspace<double> workspace;
        workspace.Reserve(size);
        std::vector<double> solution = start;
        const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(solution),
            workspace, options);
        std::vector<double> again = start;
        const auto repeated = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(again),
            workspace, options);
        Check(repeated.m_Evaluations == result.m_Evaluations && repeated.m_HessianProducts == result.m_HessianProducts,
            "nonconvex preconditioned trust region deterministic");
        const std::size_t rejected = result.m_Evaluations - 1 - result.m_Iterations;
        std::printf("%-28s PrecTR   forcing<=%.0e iter=%-5zu evals=%-5zu Hv=%-6zu neg=%-4zu rej=%-5zu  f=%.10g |grad|=%.2e status=%s\n",
            label, maxForcing, result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, result.m_NegativeCurvatureSteps,
            rejected, result.m_Objective, result.m_GradientNorm, StatusName(result.m_Status));
    }
    // LA03: 同じ Jacobi 前処理を使う line search 型 Newton-CG と L-BFGS。判定は決定性のみです（収束も判定しません）。
    for (const double maxForcing : {0.5, 1e-6})
    {
        math::NewtonCgOptions<double> options;
        options.m_Base.m_Tolerance = 1e-6;
        options.m_Base.m_MaxIterations = 20000;
        options.m_MaxForcing = maxForcing;
        math::NewtonCgWorkspace<double> workspace;
        workspace.Reserve(size);
        std::vector<double> solution = start;
        const auto result = math::MinimizePreconditionedNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace, options);
        std::vector<double> again = start;
        const auto repeated = math::MinimizePreconditionedNewtonCG(problem, problem, preconditioner, std::span<double>(again), workspace, options);
        Check(repeated.m_Evaluations == result.m_Evaluations && repeated.m_HessianProducts == result.m_HessianProducts,
            "nonconvex preconditioned Newton deterministic");
        const std::size_t backtracks = result.m_Evaluations - 1 - result.m_Iterations;
        std::printf("%-28s NewtonCG-M forcing<=%.0e iter=%-5zu evals=%-5zu Hv=%-6zu neg=%-4zu back=%-5zu f=%.10g |grad|=%.2e status=%s\n",
            label, maxForcing, result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, result.m_NegativeCurvatureSteps,
            backtracks, result.m_Objective, result.m_GradientNorm, StatusName(result.m_Status));
    }
    {
        math::LbfgsOptions<double> options;
        options.m_Base.m_Tolerance = 1e-6;
        options.m_Base.m_MaxIterations = 20000;
        math::LbfgsWorkspace<double> workspace;
        workspace.Reserve(size, options.m_History);
        std::vector<double> solution = start;
        const auto result = math::MinimizePreconditionedLBFGS(problem, preconditioner, std::span<double>(solution), workspace, options);
        std::vector<double> again = start;
        const auto repeated = math::MinimizePreconditionedLBFGS(problem, preconditioner, std::span<double>(again), workspace, options);
        Check(repeated.m_Evaluations == result.m_Evaluations && repeated.m_Iterations == result.m_Iterations, "nonconvex preconditioned LBFGS deterministic");
        std::printf("%-28s LBFGS-M             iter=%-5zu evals=%-5zu                       f=%.10g |grad|=%.2e status=%s\n",
            label, result.m_Iterations, result.m_Evaluations, result.m_Objective, result.m_GradientNorm, StatusName(result.m_Status));
    }
    math::LbfgsOptions<double> options;
    options.m_Base.m_Tolerance = 1e-6;
    options.m_Base.m_MaxIterations = 20000;
    math::LbfgsWorkspace<double> workspace;
    workspace.Reserve(size, options.m_History);
    std::vector<double> solution = start;
    const auto result = math::MinimizeLBFGS(problem, std::span<double>(solution), workspace, options);
    Check(result.m_Status == Status::Converged, "nonconvex LBFGS converged");
    std::printf("%-28s LBFGS               iter=%-5zu evals=%-5zu                       f=%.10g |grad|=%.2e status=%s\n",
        label, result.m_Iterations, result.m_Evaluations, result.m_Objective, result.m_GradientNorm, StatusName(result.m_Status));
}

void MeasureNonconvexProblems(std::size_t size)
{
    char label[64];
    {
        ChainedRosenbrock problem{size};
        std::snprintf(label, sizeof(label), "ChainedRosenbrock n=%zu", size);
        MeasureNonconvex(label, problem, RosenbrockStart(size));
    }
    {
        DoubleWellChain problem;
        problem.m_Size = size;
        std::mt19937_64 random(7);
        std::uniform_real_distribution<double> distribution(-1e-3, 1e-3);
        std::vector<double> start(size);
        for (double& value : start)
        {
            value = distribution(random);
        }
        std::snprintf(label, sizeof(label), "DoubleWellChain n=%zu", size);
        MeasureNonconvex(label, problem, start);
    }
    {
        ExtendedRosenbrock problem{size};
        std::snprintf(label, sizeof(label), "ExtendedRosenbrock n=%zu", size);
        MeasureNonconvex(label, problem, RosenbrockStart(size));
    }
}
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
    std::printf("LA00 Large Scale Optimization Advanced Candidates baseline%s\n", g_IsQuick ? " (--quick)" : "");
    MeasureHessianVectorCost<32>();
    MeasureHessianVectorCost<128>();
    if (g_IsQuick == false)
    {
        MeasureHessianVectorCost<512>();
    }
    MeasureNewtonHessianVariants<32>();
    if (g_IsQuick == false)
    {
        MeasureNewtonHessianVariants<128>();
    }
    const std::size_t size = g_IsQuick ? 100 : 1000;
    MeasureScaling(size);
    MeasureNonconvexProblems(size);
    if (g_FailureCount != 0)
    {
        std::printf("%d check(s) failed\n", g_FailureCount);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
