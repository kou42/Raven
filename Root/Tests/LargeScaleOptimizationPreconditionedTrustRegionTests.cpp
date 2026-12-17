// Large Scale Optimization ロードマップ LA02 の検証です（前処理付き trust region 型 Newton-CG、Roadmap §15）。
// - 判定は assert ではなく Check で行い、失敗数を終了コードで返します（Release / NDEBUG でも同じ検証が有効）。
// - 独立参照は LA01 の MinimizeTrustRegionNewtonCG（恒等の前処理との比較）、既知解、手計算した 1 反復目の刻み、
//   刻みの M ノルムを M から直接計算した値（漸化式 (5.11)〜(5.13) の確認）です。
// - 事前に固定した閾値は各 Check に記載しています。
#include "Raven/Math/Numerical/Optimization/PreconditionedTrustRegionNewtonCG.h"
#include "Raven/Math/Numerical/Optimization/TrustRegionNewtonCG.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <random>
#include <span>
#include <vector>
using namespace Raven;

namespace
{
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

// 恒等の前処理 M = I です。
template<class T>
struct IdentityPreconditioner
{
    bool Apply(std::span<const T>, std::span<const T> residual, std::span<T> output) const
    {
        std::copy(residual.begin(), residual.end(), output.begin());
        return true;
    }
};

// 固定の対角 M = diag(m) の前処理です。失敗注入: m_FailAt 回目の Apply が false（m_ReturnsNaN なら NaN、
// m_IsIndefinite なら −r を返して rᵀM⁻¹r < 0）。
template<class T>
struct DiagonalPreconditioner
{
    std::vector<T> m_Diagonal;
    std::size_t m_FailAt = 0;
    bool m_ReturnsNaN = false;
    bool m_IsIndefinite = false;
    mutable std::size_t m_Calls = 0;

    bool Apply(std::span<const T>, std::span<const T> residual, std::span<T> output) const
    {
        ++m_Calls;
        if (m_FailAt != 0 && m_Calls == m_FailAt)
        {
            if (m_ReturnsNaN == true)
            {
                std::fill(output.begin(), output.end(), std::numeric_limits<T>::quiet_NaN());
                return true;
            }
            if (m_IsIndefinite == true)
            {
                for (std::size_t i = 0; i < residual.size(); ++i)
                {
                    output[i] = -residual[i];
                }
                return true;
            }
            return false;
        }
        for (std::size_t i = 0; i < residual.size(); ++i)
        {
            output[i] = residual[i] / m_Diagonal[i];
        }
        return true;
    }
};

// 対角の二次関数 ½Σdᵢ(xᵢ − cᵢ)²（最小点 c）。dᵢ は distinct 個の値を繰り返します（LA01 のテストと同じ構成）。
template<class T>
struct DiagonalQuadratic
{
    std::vector<T> m_Diagonal;
    std::vector<T> m_Center;

    DiagonalQuadratic(std::size_t size, std::size_t distinct)
    {
        std::mt19937_64 random(11);
        std::uniform_real_distribution<double> center(-1.0, 1.0);
        for (std::size_t i = 0; i < size; ++i)
        {
            m_Diagonal.push_back(static_cast<T>(1 + 10 * (i % distinct)));
            m_Center.push_back(static_cast<T>(center(random)));
        }
    }

    std::size_t GetSize() const
    {
        return m_Diagonal.size();
    }

    bool Evaluate(std::span<const T> x, T& value, std::span<T> gradient) const
    {
        value = 0;
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            const T difference = x[i] - m_Center[i];
            value += T(0.5) * m_Diagonal[i] * difference * difference;
            gradient[i] = m_Diagonal[i] * difference;
        }
        return true;
    }

    bool Apply(std::span<const T>, std::span<const T> direction, std::span<T> product) const
    {
        for (std::size_t i = 0; i < direction.size(); ++i)
        {
            product[i] = m_Diagonal[i] * direction[i];
        }
        return true;
    }
};

// 拡張 Rosenbrock Σ[100(x₂ᵢ₊₁ − x₂ᵢ²)² + (1 − x₂ᵢ)²]（最小点 x = 1）と解析 Hessian 作用。
// m_Scale ≠ 1 では偶数番目（0 始まりで奇数添字）の変数を σ 倍した g(y) = f(S·y) を表します（最小点 y = S⁻¹·1、LA00 C と同じ問題）。
struct Rosenbrock
{
    std::size_t m_Size = 0;
    double m_Scale = 1.0;

    std::size_t GetSize() const
    {
        return m_Size;
    }

    double Factor(std::size_t i) const
    {
        return (i % 2 == 1) ? m_Scale : 1.0;
    }

    bool Evaluate(std::span<const double> y, double& value, std::span<double> gradient) const
    {
        value = 0.0;
        for (std::size_t i = 0; i + 1 < y.size(); i += 2)
        {
            const double x0 = y[i];
            const double x1 = m_Scale * y[i + 1];
            const double a = x1 - x0 * x0;
            const double b = 1.0 - x0;
            value += 100.0 * a * a + b * b;
            gradient[i] = -400.0 * x0 * a - 2.0 * b;
            gradient[i + 1] = m_Scale * 200.0 * a;
        }
        return true;
    }

    bool Apply(std::span<const double> y, std::span<const double> direction, std::span<double> product) const
    {
        for (std::size_t i = 0; i + 1 < y.size(); i += 2)
        {
            const double x0 = y[i];
            const double x1 = m_Scale * y[i + 1];
            const double h00 = 1200.0 * x0 * x0 - 400.0 * x1 + 2.0;
            const double h01 = -400.0 * x0;
            const double d1 = m_Scale * direction[i + 1];
            product[i] = h00 * direction[i] + h01 * d1;
            product[i + 1] = m_Scale * (h01 * direction[i] + 200.0 * d1);
        }
        return true;
    }
};

std::vector<double> RosenbrockStart(const Rosenbrock& problem)
{
    std::vector<double> y(problem.m_Size);
    for (std::size_t i = 0; i + 1 < problem.m_Size; i += 2)
    {
        y[i] = -1.2;
        y[i + 1] = 1.0 / problem.m_Scale;
    }
    return y;
}

// 非凸関数 f = ½x₀² − ½x₁² + ¼x₁⁴。最小点は (0, ±1)（f = −¼）、Hessian は diag(1, 3x₁² − 1)（LA01 のテストと同じ）。
// 失敗注入: m_FailEvaluateAt 回目の Evaluate が false、m_FailHessianAt 回目の Apply が false を返します。
struct SaddleProblem
{
    std::size_t m_FailEvaluateAt = 0;
    std::size_t m_FailHessianAt = 0;
    mutable std::size_t m_EvaluateCalls = 0;
    mutable std::size_t m_HessianCalls = 0;

    std::size_t GetSize() const
    {
        return 2;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        ++m_EvaluateCalls;
        if (m_FailEvaluateAt != 0 && m_EvaluateCalls == m_FailEvaluateAt)
        {
            return false;
        }
        const double square = x[1] * x[1];
        value = 0.5 * x[0] * x[0] - 0.5 * square + 0.25 * square * square;
        gradient[0] = x[0];
        gradient[1] = -x[1] + square * x[1];
        return true;
    }

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        ++m_HessianCalls;
        if (m_FailHessianAt != 0 && m_HessianCalls == m_FailHessianAt)
        {
            return false;
        }
        product[0] = direction[0];
        product[1] = (3.0 * x[1] * x[1] - 1.0) * direction[1];
        return true;
    }
};

// 勾配の符号を偽る問題 f = ½‖x‖²、報告する勾配は −x。試行は常に棄却されます（LA01 のテストと同じ）。
struct MisleadingProblem
{
    std::size_t GetSize() const
    {
        return 2;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        value = 0.5 * (x[0] * x[0] + x[1] * x[1]);
        gradient[0] = -x[0];
        gradient[1] = -x[1];
        return true;
    }

    bool Apply(std::span<const double>, std::span<const double> direction, std::span<double> product) const
    {
        product[0] = direction[0];
        product[1] = direction[1];
        return true;
    }
};

double MaxDifference(std::span<const double> left, std::span<const double> right)
{
    double difference = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        difference = std::max(difference, std::abs(left[i] - right[i]));
    }
    return difference;
}

// √(Σ mᵢ(aᵢ − bᵢ)²)、刻み a − b の M ノルムを M から直接計算します。
double DiagonalNorm(std::span<const double> diagonal, std::span<const double> a, std::span<const double> b)
{
    double sum = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const double difference = a[i] - b[i];
        sum += diagonal[i] * difference * difference;
    }
    return std::sqrt(sum);
}

// 恒等の前処理では LA01 と同じ反復になること（閾値: 反復・評価・作用・負曲率の回数と終了状態が同じ、
// 解の差 max|Δx| <= 1e−12·max(1, max|x|)）。M ノルムを漸化式で更新するため丸めの順序が LA01 と異なり、完全一致は求めません。
template<class TProblem>
void CompareWithIdentity(const char* name, const TProblem& problem, const std::vector<double>& start, const math::TrustRegionOptions<double>& options)
{
    math::TrustRegionWorkspace<double> plainWorkspace;
    math::PreconditionedTrustRegionWorkspace<double> workspace;
    std::vector<double> plain = start;
    std::vector<double> preconditioned = start;
    const auto plainResult = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(plain), plainWorkspace, options);
    const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, IdentityPreconditioner<double>{},
        std::span<double>(preconditioned), workspace, options);
    double scale = 1.0;
    for (const double value : plain)
    {
        scale = std::max(scale, std::abs(value));
    }
    const double difference = MaxDifference(plain, preconditioned);
    const bool isSameCount = result.m_Status == plainResult.m_Status && result.m_Iterations == plainResult.m_Iterations &&
        result.m_Evaluations == plainResult.m_Evaluations && result.m_HessianProducts == plainResult.m_HessianProducts &&
        result.m_NegativeCurvatureSteps == plainResult.m_NegativeCurvatureSteps;
    Check(isSameCount, name);
    Check(difference <= 1e-12 * scale, name);
    std::printf("identity vs LA01 %-28s LA01 iter=%zu evals=%zu Hv=%zu neg=%zu %s | LA02 iter=%zu evals=%zu Hv=%zu neg=%zu %s | max|dx|=%.2e\n",
        name, plainResult.m_Iterations, plainResult.m_Evaluations, plainResult.m_HessianProducts, plainResult.m_NegativeCurvatureSteps,
        StatusName(plainResult.m_Status), result.m_Iterations, result.m_Evaluations, result.m_HessianProducts,
        result.m_NegativeCurvatureSteps, StatusName(result.m_Status), difference);
}

void TestIdentityMatchesTrustRegion()
{
    {
        const Rosenbrock problem{1000, 1.0};
        for (const double maxForcing : {0.5, 1e-6})
        {
            math::TrustRegionOptions<double> options;
            options.m_Base.m_Tolerance = 1e-8;
            options.m_MaxForcing = maxForcing;
            CompareWithIdentity(maxForcing == 0.5 ? "Rosenbrock forcing 0.5" : "Rosenbrock forcing 1e-6", problem, RosenbrockStart(problem), options);
        }
    }
    {
        const Rosenbrock problem{1000, 1e-2};
        math::TrustRegionOptions<double> options;
        options.m_Base.m_Tolerance = 1e-8;
        CompareWithIdentity("Rosenbrock sigma 1e-2", problem, RosenbrockStart(problem), options);
    }
    {
        const SaddleProblem problem;
        math::TrustRegionOptions<double> options;
        options.m_Base.m_Tolerance = 1e-10;
        CompareWithIdentity("saddle (0, 0.5)", problem, {0.0, 0.5}, options);
    }
    {
        const DiagonalQuadratic<double> problem(1000, 5);
        math::TrustRegionOptions<double> options;
        options.m_Base.m_Tolerance = 1e-10;
        CompareWithIdentity("quadratic n=1000", problem, std::vector<double>(1000, 0.0), options);
    }
}

// M = ∇²f（対角二次関数の Hessian そのもの）なら、前処理後の CG は 1 反復で厳密に解きます。
// 閾値: 外側 1 反復（評価 2 回）、Hessian 作用 1 回、解の誤差 1e−12 以下。
void TestExactPreconditioner()
{
    const DiagonalQuadratic<double> problem(1000, 5);
    const DiagonalPreconditioner<double> preconditioner{problem.m_Diagonal};
    std::vector<double> solution(1000, 0.0);
    math::TrustRegionOptions<double> options;
    options.m_Base.m_Tolerance = 1e-10;
    options.m_InitialRadius = 1e6;
    options.m_MaxForcing = 1e-12;
    math::PreconditionedTrustRegionWorkspace<double> workspace;
    const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace, options);
    Check(result.m_Status == Status::Converged, "exact preconditioner converged");
    Check(result.m_Iterations == 1 && result.m_Evaluations == 2, "exact preconditioner one iteration");
    Check(result.m_HessianProducts == 1, "exact preconditioner one Hessian product");
    Check(MaxDifference(solution, problem.m_Center) <= 1e-12, "exact preconditioner solution");
    std::printf("exact preconditioner n=1000: iter=%zu Hv=%zu preconditioner calls=%zu error=%.2e\n", result.m_Iterations,
        result.m_HessianProducts, preconditioner.m_Calls, MaxDifference(solution, problem.m_Center));
}

// 境界上の刻みの M ノルムが Δ に一致すること（M を直接使って計算した値と比べ、漸化式 (5.11)〜(5.13) を確認します）。
// - 1 反復目で境界を越える場合: Δ₀ = 0.1（閾値 |‖p‖_M − 0.1| <= 1e−14）。
// - 内側 CG が数反復してから境界を越える場合: 内側を最後まで解いた刻みの M ノルム N を測り、Δ₀ = 0.9·N で解き直します
//   （閾値 |‖p‖_M − Δ₀| <= 1e−12·Δ₀、内側の Hessian 作用 3 回以上）。M は Hessian と異なる対角にします。
void TestBoundaryStep()
{
    const DiagonalQuadratic<double> problem(100, 5);
    DiagonalPreconditioner<double> preconditioner;
    for (std::size_t i = 0; i < 100; ++i)
    {
        preconditioner.m_Diagonal.push_back(1.0 + static_cast<double>(i % 7));
    }
    const std::vector<double> start(100, 0.0);
    double initialValue = 0.0;
    std::vector<double> gradient(100);
    (void)problem.Evaluate(start, initialValue, gradient);
    math::PreconditionedTrustRegionWorkspace<double> workspace;
    {
        std::vector<double> solution = start;
        math::TrustRegionOptions<double> options;
        options.m_Base.m_MaxIterations = 1;
        options.m_InitialRadius = 0.1;
        const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace, options);
        const double norm = DiagonalNorm(preconditioner.m_Diagonal, solution, start);
        Check(result.m_Status == Status::IterationLimit && result.m_Iterations == 1, "boundary one iteration");
        Check(std::abs(norm - 0.1) <= 1e-14, "boundary M-norm equals radius");
        Check(result.m_Objective < initialValue, "boundary step decreases objective");
    }
    math::TrustRegionOptions<double> options;
    options.m_Base.m_MaxIterations = 1;
    options.m_MaxForcing = 1e-12;
    options.m_InitialRadius = 1e6;
    std::vector<double> interior = start;
    const auto interiorResult = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(interior), workspace, options);
    const double fullNorm = DiagonalNorm(preconditioner.m_Diagonal, interior, start);
    options.m_InitialRadius = 0.9 * fullNorm;
    std::vector<double> solution = start;
    const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace, options);
    const double norm = DiagonalNorm(preconditioner.m_Diagonal, solution, start);
    Check(result.m_Iterations == 1 && result.m_HessianProducts >= 3, "boundary after several CG iterations");
    Check(std::abs(norm - options.m_InitialRadius) <= 1e-12 * options.m_InitialRadius, "boundary M-norm recurrence");
    Check(result.m_Objective < initialValue, "boundary recurrence step decreases objective");
    std::printf("boundary recurrence: interior Hv=%zu ||p||_M=%.6f, radius=%.6f Hv=%zu ||p||_M=%.15f\n", interiorResult.m_HessianProducts,
        fullNorm, options.m_InitialRadius, result.m_HessianProducts, norm);
}

// 負曲率: 初期点 (0, 0.5) で ∇f = (0, −0.375)、Hessian = diag(1, −0.25)、M = diag(1, 4)。
// y = M⁻¹∇f = (0, −0.09375)、d = (0, 0.09375) で 1 反復目に負曲率になり、‖τd‖_M = 2τ·0.09375 = Δ から p = (0, Δ/2) が厳密解です。
// Δ₀ = 0.2 では p = (0, 0.1)、実減少 0.038225、予測減少 0.03875（ρ ≈ 0.986）で受理されます。
// 閾値: x = (0, 0.6) と 1e−15 以内、負曲率 1 回、Hessian 作用 1 回。最後まで解くと (0, 1) に着きます（|x₀| <= 1e−10、|x₁ − 1| <= 1e−10）。
void TestNegativeCurvature()
{
    const SaddleProblem problem;
    const DiagonalPreconditioner<double> preconditioner{{1.0, 4.0}};
    std::vector<double> solution = {0.0, 0.5};
    math::TrustRegionOptions<double> options;
    options.m_Base.m_MaxIterations = 1;
    options.m_InitialRadius = 0.2;
    math::PreconditionedTrustRegionWorkspace<double> workspace;
    const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace, options);
    Check(result.m_Iterations == 1 && result.m_Evaluations == 2, "negative curvature accepted first step");
    Check(std::abs(solution[0]) <= 1e-15 && std::abs(solution[1] - 0.6) <= 1e-15, "negative curvature M-norm boundary step");
    Check(result.m_NegativeCurvatureSteps == 1 && result.m_HessianProducts == 1, "negative curvature counted");

    std::vector<double> full = {0.0, 0.5};
    math::TrustRegionOptions<double> fullOptions;
    fullOptions.m_Base.m_Tolerance = 1e-10;
    const auto fullResult = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(full), workspace, fullOptions);
    Check(fullResult.m_Status == Status::Converged, "saddle converged");
    Check(std::abs(full[0]) <= 1e-10 && std::abs(full[1] - 1.0) <= 1e-10, "saddle minimum");
    std::printf("saddle M=diag(1,4): iter=%zu evals=%zu Hv=%zu negative curvature=%zu status=%s\n", fullResult.m_Iterations,
        fullResult.m_Evaluations, fullResult.m_HessianProducts, fullResult.m_NegativeCurvatureSteps, StatusName(fullResult.m_Status));
}

// σ = 1e−2 の拡張 Rosenbrock（n = 1000）に、変数の scale を打ち消す固定対角 M = S² = diag(1, σ², …) を与えた結果を記録します。
// 判定は既知解への収束（max|y − y*|/max(1, |y*|) <= 1e−6）だけで、反復・評価回数は記録のみです（前処理なしの LA01 も並べて表示）。
void TestScaledRosenbrock()
{
    const Rosenbrock problem{1000, 1e-2};
    DiagonalPreconditioner<double> preconditioner;
    std::vector<double> expected(1000);
    for (std::size_t i = 0; i < 1000; ++i)
    {
        preconditioner.m_Diagonal.push_back(problem.Factor(i) * problem.Factor(i));
        expected[i] = 1.0 / problem.Factor(i);
    }
    auto error = [&](const std::vector<double>& y)
    {
        double value = 0.0;
        for (std::size_t i = 0; i < y.size(); ++i)
        {
            value = std::max(value, std::abs(y[i] - expected[i]) / std::max(1.0, std::abs(expected[i])));
        }
        return value;
    };
    math::TrustRegionOptions<double> options;
    options.m_Base.m_Tolerance = 1e-8;
    options.m_Base.m_MaxIterations = 20000;
    math::TrustRegionWorkspace<double> plainWorkspace;
    std::vector<double> plain = RosenbrockStart(problem);
    const auto plainResult = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(plain), plainWorkspace, options);
    math::PreconditionedTrustRegionWorkspace<double> workspace;
    std::vector<double> solution = RosenbrockStart(problem);
    const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace, options);
    Check(result.m_Status == Status::Converged && error(solution) <= 1e-6, "scaled Rosenbrock with S^2 preconditioner converged");
    std::printf("Rosenbrock sigma=1e-2 n=1000 LA01:        iter=%zu evals=%zu Hv=%zu neg=%zu error=%.2e status=%s\n", plainResult.m_Iterations,
        plainResult.m_Evaluations, plainResult.m_HessianProducts, plainResult.m_NegativeCurvatureSteps, error(plain), StatusName(plainResult.m_Status));
    std::printf("Rosenbrock sigma=1e-2 n=1000 LA02 M=S^2:  iter=%zu evals=%zu Hv=%zu neg=%zu error=%.2e status=%s\n", result.m_Iterations,
        result.m_Evaluations, result.m_HessianProducts, result.m_NegativeCurvatureSteps, error(solution), StatusName(result.m_Status));
}

// float でも同じ API で解けることを確認します（閾値: 誤差 1e−4 以下、許容値 1e−4）。
void TestFloat()
{
    const DiagonalQuadratic<float> problem(64, 4);
    DiagonalPreconditioner<float> preconditioner;
    for (std::size_t i = 0; i < 64; ++i)
    {
        preconditioner.m_Diagonal.push_back(1.0f + static_cast<float>(i % 3));
    }
    std::vector<float> solution(64, 0.0f);
    math::TrustRegionOptions<float> options;
    options.m_Base.m_Tolerance = 1e-4f;
    math::PreconditionedTrustRegionWorkspace<float> workspace;
    const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<float>(solution), workspace, options);
    float error = 0.0f;
    for (std::size_t i = 0; i < solution.size(); ++i)
    {
        error = std::max(error, std::abs(solution[i] - problem.m_Center[i]));
    }
    Check(result.m_Status == Status::Converged && error <= 1e-4f, "float quadratic");
}

void TestFailures()
{
    math::PreconditionedTrustRegionWorkspace<double> workspace;
    const IdentityPreconditioner<double> identity;
    // 引数違反は InvalidInput で、解を変更しません（LA01 と同じ 7 種）。
    {
        const SaddleProblem problem;
        auto invalid = [&](const math::TrustRegionOptions<double>& options, std::size_t size, const char* name)
        {
            std::vector<double> solution(size, 0.5);
            const std::vector<double> before = solution;
            const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, identity, std::span<double>(solution), workspace, options);
            Check(result.m_Status == Status::InvalidInput && solution == before && result.m_Evaluations == 0, name);
        };
        math::TrustRegionOptions<double> options;
        invalid(options, 3, "invalid size mismatch");
        options.m_InitialRadius = 0.0;
        invalid(options, 2, "invalid zero radius");
        options = {};
        options.m_InitialRadius = 2.0;
        options.m_MaxRadius = 1.0;
        invalid(options, 2, "invalid radius above max");
        options = {};
        options.m_MaxRadius = std::numeric_limits<double>::infinity();
        invalid(options, 2, "invalid infinite max radius");
        options = {};
        options.m_AcceptanceRatio = 0.25;
        invalid(options, 2, "invalid acceptance ratio");
        options = {};
        options.m_MaxForcing = 1.0;
        invalid(options, 2, "invalid forcing");
        options = {};
        options.m_Base.m_Tolerance = std::numeric_limits<double>::quiet_NaN();
        invalid(options, 2, "invalid tolerance");
    }
    // 評価と Hessian 作用の失敗。
    {
        SaddleProblem problem;
        problem.m_FailEvaluateAt = 1;
        std::vector<double> solution = {0.0, 0.5};
        const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, identity, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::EvaluationFailure && result.m_Evaluations == 1, "initial evaluation failure");
    }
    {
        SaddleProblem problem;
        problem.m_FailEvaluateAt = 2;
        std::vector<double> solution = {0.0, 0.5};
        const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, identity, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::EvaluationFailure && solution[1] == 0.5, "trial evaluation failure keeps last point");
    }
    {
        SaddleProblem problem;
        problem.m_FailHessianAt = 1;
        std::vector<double> solution = {0.0, 0.5};
        const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, identity, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::EvaluationFailure && result.m_HessianProducts == 1, "Hessian failure");
    }
    // 前処理の失敗: 1 回目（内側の開始時）の false・NaN・不定値、2 回目（内側の途中）の false。
    // 内側の途中で失敗させるため、2 回目の前処理が必要になる問題（境界・打ち切りに 1 反復で届かない対角二次関数）を使います。
    {
        const DiagonalQuadratic<double> problem(100, 5);
        auto run = [&](DiagonalPreconditioner<double> preconditioner, Status expected, std::size_t expectedProducts, const char* name)
        {
            preconditioner.m_Diagonal.assign(100, 1.0);
            std::vector<double> solution(100, 0.0);
            math::TrustRegionOptions<double> options;
            options.m_InitialRadius = 1e6;
            options.m_MaxForcing = 1e-12;
            const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace, options);
            Check(result.m_Status == expected && result.m_HessianProducts == expectedProducts && result.m_Iterations == 0, name);
            Check(std::all_of(solution.begin(), solution.end(), [](double value)
            {
                return value == 0.0;
            }), name);
        };
        DiagonalPreconditioner<double> failing;
        failing.m_FailAt = 1;
        run(failing, Status::EvaluationFailure, 0, "preconditioner failure at start");
        failing.m_ReturnsNaN = true;
        run(failing, Status::NonFinite, 0, "preconditioner NaN");
        failing.m_ReturnsNaN = false;
        failing.m_IsIndefinite = true;
        run(failing, Status::EvaluationFailure, 0, "preconditioner not positive definite");
        failing.m_IsIndefinite = false;
        failing.m_FailAt = 2;
        run(failing, Status::EvaluationFailure, 1, "preconditioner failure inside CG");
    }
    // 常に棄却される問題では、LA01 と同じく半径が下限を下回って LineSearchFailed になり、解は初期点のままです。
    {
        const MisleadingProblem problem;
        std::vector<double> solution = {1.0, -2.0};
        const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, identity, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::LineSearchFailed && result.m_Iterations == 0, "radius collapse");
        Check(solution[0] == 1.0 && solution[1] == -2.0, "radius collapse keeps start");
        std::printf("radius collapse: evaluations=%zu\n", result.m_Evaluations);
    }
    // M = 1e40·I では ‖p‖₂ = Δ·1e−20 となり、Δ₀ = 1 の最初の試行点が丸めで x と等しくなります。
    // 半径の下限（ε·max(1, ‖x‖₂) ≈ 5e−16）には届かないため、「試行点が現在点と等しい」判定で終わることを確認します
    // （閾値: LineSearchFailed、評価 2 回、解は初期点のまま）。
    {
        const MisleadingProblem problem;
        const DiagonalPreconditioner<double> large{{1e40, 1e40}};
        std::vector<double> solution = {1.0, -2.0};
        const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, large, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::LineSearchFailed && result.m_Evaluations == 2, "vanishing step terminates");
        Check(solution[0] == 1.0 && solution[1] == -2.0, "vanishing step keeps start");
    }
}

// 同じ workspace を再利用した 2 回目の最小化では割当が発生しないこと、保持容量が 8n 要素であることを確認します。
void TestWorkspace()
{
    const Rosenbrock problem{1000, 1.0};
    DiagonalPreconditioner<double> preconditioner;
    for (std::size_t i = 0; i < 1000; ++i)
    {
        preconditioner.m_Diagonal.push_back((i % 2 == 0) ? 2.0 : 1.0);
    }
    math::PreconditionedTrustRegionWorkspace<double> workspace;
    std::vector<double> solution = RosenbrockStart(problem);
    math::TrustRegionOptions<double> options;
    options.m_Base.m_Tolerance = 1e-8;
    (void)math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace, options);
    Check(workspace.GetStorageBytes() == 8 * 1000 * sizeof(double), "workspace storage 8n");
    solution = RosenbrockStart(problem);
    g_AllocationCount = 0;
    g_IsCounting = true;
    const auto result = math::MinimizePreconditionedTrustRegionNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace, options);
    g_IsCounting = false;
    Check(result.m_Status == Status::Converged, "warm run converged");
    Check(g_AllocationCount == 0, "warm run allocates nothing");
}
}

// 計測区間だけ operator new を数えます（単一スレッドで実行するため同期しません）。
// 標準ライブラリが nothrow 版を使う場合に delete と対応が崩れないよう、nothrow 版も置き換えます。
void* operator new(std::size_t size)
{
    if (g_IsCounting)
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

int main()
{
    TestIdentityMatchesTrustRegion();
    TestExactPreconditioner();
    TestBoundaryStep();
    TestNegativeCurvature();
    TestScaledRosenbrock();
    TestFloat();
    TestFailures();
    TestWorkspace();
    if (g_FailureCount != 0)
    {
        std::printf("LA02 preconditioned trust region: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("LA02 preconditioned trust region: all checks passed\n");
    return 0;
}
