// Large Scale Optimization ロードマップ LA03 の検証です（変数 scaling: 前処理付き L-BFGS と line search 型 Newton-CG、Roadmap §16）。
// - 判定は assert ではなく Check で行い、失敗数を終了コードで返します（Release / NDEBUG でも同じ検証が有効）。
// - 独立参照は前処理なしの MinimizeLBFGS・MinimizeNewtonCG（恒等の前処理との完全一致、変数変換に対する不変性）、既知解、
//   手計算した 1 反復目の刻みです。
// - 事前に固定した閾値は各 Check に記載しています。
#include "Raven/Math/Numerical/Optimization/DiagonalScaling.h"
#include "Raven/Math/Numerical/Optimization/DynamicLbfgs.h"
#include "Raven/Math/Numerical/Optimization/NewtonCG.h"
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

// 以下の問題と前処理は LA02 のテスト（LargeScaleOptimizationPreconditionedTrustRegionTests.cpp）と同じ定義です。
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

double MaxDifference(std::span<const double> left, std::span<const double> right)
{
    double difference = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        difference = std::max(difference, std::abs(left[i] - right[i]));
    }
    return difference;
}

bool IsSameCount(const math::LargeScaleOptimizationResult<double>& left, const math::LargeScaleOptimizationResult<double>& right)
{
    return left.m_Status == right.m_Status && left.m_Iterations == right.m_Iterations && left.m_Evaluations == right.m_Evaluations &&
        left.m_HessianProducts == right.m_HessianProducts && left.m_NegativeCurvatureSteps == right.m_NegativeCurvatureSteps;
}

void PrintResult(const char* name, const math::LargeScaleOptimizationResult<double>& result, double error)
{
    std::printf("%-44s iter=%-5zu evals=%-5zu Hv=%-5zu neg=%-4zu error=%.2e status=%s\n", name, result.m_Iterations, result.m_Evaluations,
        result.m_HessianProducts, result.m_NegativeCurvatureSteps, error, StatusName(result.m_Status));
}

// 恒等の前処理では、前処理なしの MinimizeLBFGS と反復・評価回数・終了状態が同じで、解が全成分で等しいこと
// （閾値: 回数の一致と解の完全一致。M⁻¹q = q のため計算は同じ演算列になります）。
template<class TProblem>
void CompareLbfgsWithIdentity(const char* name, const TProblem& problem, const std::vector<double>& start)
{
    math::LbfgsOptions<double> options;
    options.m_Base.m_Tolerance = 1e-8;
    options.m_Base.m_MaxIterations = 5000;
    math::LbfgsWorkspace<double> workspace;
    std::vector<double> plain = start;
    std::vector<double> preconditioned = start;
    const auto plainResult = math::MinimizeLBFGS(problem, std::span<double>(plain), workspace, options);
    const auto result = math::MinimizePreconditionedLBFGS(problem, IdentityPreconditioner<double>{}, std::span<double>(preconditioned), workspace, options);
    Check(IsSameCount(plainResult, result), name);
    Check(plain == preconditioned, name);
    std::printf("LBFGS identity %-28s iter=%zu evals=%zu (plain iter=%zu evals=%zu) status=%s max|dx|=%.2e\n", name, result.m_Iterations,
        result.m_Evaluations, plainResult.m_Iterations, plainResult.m_Evaluations, StatusName(result.m_Status), MaxDifference(plain, preconditioned));
}

// 恒等の前処理では、前処理なしの MinimizeNewtonCG と回数・終了状態が同じで、解が全成分で等しいこと（閾値は上と同じ）。
template<class TProblem>
void CompareNewtonWithIdentity(const char* name, const TProblem& problem, const std::vector<double>& start, double maxForcing, double tolerance)
{
    math::NewtonCgOptions<double> options;
    options.m_Base.m_Tolerance = tolerance;
    options.m_Base.m_MaxIterations = 5000;
    options.m_MaxForcing = maxForcing;
    math::NewtonCgWorkspace<double> workspace;
    std::vector<double> plain = start;
    std::vector<double> preconditioned = start;
    const auto plainResult = math::MinimizeNewtonCG(problem, problem, std::span<double>(plain), workspace, options);
    const auto result = math::MinimizePreconditionedNewtonCG(problem, problem, IdentityPreconditioner<double>{}, std::span<double>(preconditioned),
        workspace, options);
    Check(IsSameCount(plainResult, result), name);
    Check(plain == preconditioned, name);
    std::printf("NewtonCG identity %-25s iter=%zu evals=%zu Hv=%zu neg=%zu (plain iter=%zu Hv=%zu) status=%s max|dx|=%.2e\n", name,
        result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, result.m_NegativeCurvatureSteps, plainResult.m_Iterations,
        plainResult.m_HessianProducts, StatusName(result.m_Status), MaxDifference(plain, preconditioned));
}

void TestIdentityMatchesPlain()
{
    const Rosenbrock rosenbrock{1000, 1.0};
    const Rosenbrock scaled{1000, 1e-2};
    const DiagonalQuadratic<double> quadratic(1000, 5);
    CompareLbfgsWithIdentity("Rosenbrock n=1000", rosenbrock, RosenbrockStart(rosenbrock));
    CompareLbfgsWithIdentity("Rosenbrock sigma 1e-2", scaled, RosenbrockStart(scaled));
    CompareLbfgsWithIdentity("quadratic n=1000", quadratic, std::vector<double>(1000, 0.0));
    CompareNewtonWithIdentity("Rosenbrock forcing 0.5", rosenbrock, RosenbrockStart(rosenbrock), 0.5, 1e-8);
    CompareNewtonWithIdentity("Rosenbrock forcing 1e-6", rosenbrock, RosenbrockStart(rosenbrock), 1e-6, 1e-8);
    CompareNewtonWithIdentity("quadratic n=1000", quadratic, std::vector<double>(1000, 0.0), 0.5, 1e-10);
    // 鞍点の初期点では 1 反復目に負曲率になり、前処理付きの代替方向 −M⁻¹∇f が −∇f と一致することも確認します。
    const SaddleProblem saddle;
    CompareNewtonWithIdentity("saddle (0, 0.5)", saddle, {0.0, 0.5}, 0.5, 1e-10);
}

// 変数変換に対する不変性: 偶数番目の変数を σ = 2⁻⁷ 倍した拡張 Rosenbrock g(y) = f(S·y) に M = S² を与えた前処理付き L-BFGS は、
// 変数変換 x = S·y を通して f の前処理なし L-BFGS と同じ反復になります（σ が 2 のべき乗なので S 倍・S⁻² 倍は丸めを生じません）。
// 閾値: 反復・評価回数・終了状態が同じ、max|S·y − x| <= 1e−12。
void TestLbfgsScalingInvariance()
{
    const double sigma = 1.0 / 128.0;
    const Rosenbrock original{1000, 1.0};
    const Rosenbrock scaled{1000, sigma};
    std::vector<double> diagonal(1000);
    for (std::size_t i = 0; i < 1000; ++i)
    {
        diagonal[i] = scaled.Factor(i) * scaled.Factor(i);
    }
    const auto scaling = math::DiagonalScaling<double>::FromDiagonal(diagonal);
    Check(scaling.has_value() == true, "invariance scaling created");
    if (scaling.has_value() == false)
    {
        return;
    }
    math::LbfgsOptions<double> options;
    options.m_Base.m_Tolerance = 1e-8;
    options.m_Base.m_MaxIterations = 5000;
    math::LbfgsWorkspace<double> workspace;
    std::vector<double> x = RosenbrockStart(original);
    const auto plainResult = math::MinimizeLBFGS(original, std::span<double>(x), workspace, options);
    std::vector<double> y = RosenbrockStart(scaled);
    const auto result = math::MinimizePreconditionedLBFGS(scaled, *scaling, std::span<double>(y), workspace, options);
    double difference = 0.0;
    for (std::size_t i = 0; i < 1000; ++i)
    {
        difference = std::max(difference, std::abs(scaled.Factor(i) * y[i] - x[i]));
    }
    Check(result.m_Status == plainResult.m_Status && result.m_Iterations == plainResult.m_Iterations &&
        result.m_Evaluations == plainResult.m_Evaluations, "LBFGS scaling invariance counts");
    Check(difference <= 1e-12, "LBFGS scaling invariance solution");
    std::printf("LBFGS invariance sigma=2^-7: plain iter=%zu evals=%zu | scaled M=S^2 iter=%zu evals=%zu | max|Sy - x|=%.2e\n",
        plainResult.m_Iterations, plainResult.m_Evaluations, result.m_Iterations, result.m_Evaluations, difference);
}

// M = ∇²f（対角二次関数の Hessian そのもの）なら、前処理付き CG は 1 反復で厳密に解き、Newton-CG は 1 反復で最小点に着きます。
// 前処理付き L-BFGS の初回方向 −M⁻¹∇f も厳密な Newton 方向なので、直線探索の初期刻み 1 で最小点に着きます。
// 閾値: Newton-CG は外側 1 反復（評価 2 回）・Hessian 作用 1 回・誤差 1e−12 以下、L-BFGS は 1 反復・誤差 1e−12 以下。
void TestExactPreconditioner()
{
    const DiagonalQuadratic<double> problem(1000, 5);
    const auto scaling = math::DiagonalScaling<double>::FromDiagonal(problem.m_Diagonal);
    Check(scaling.has_value() == true, "exact scaling created");
    if (scaling.has_value() == false)
    {
        return;
    }
    {
        std::vector<double> solution(1000, 0.0);
        math::NewtonCgOptions<double> options;
        options.m_Base.m_Tolerance = 1e-10;
        options.m_MaxForcing = 1e-12;
        math::NewtonCgWorkspace<double> workspace;
        const auto result = math::MinimizePreconditionedNewtonCG(problem, problem, *scaling, std::span<double>(solution), workspace, options);
        Check(result.m_Status == Status::Converged && result.m_Iterations == 1 && result.m_Evaluations == 2, "exact Newton one iteration");
        Check(result.m_HessianProducts == 1, "exact Newton one Hessian product");
        Check(MaxDifference(solution, problem.m_Center) <= 1e-12, "exact Newton solution");
        PrintResult("exact M NewtonCG quadratic n=1000", result, MaxDifference(solution, problem.m_Center));
    }
    {
        std::vector<double> solution(1000, 0.0);
        math::LbfgsOptions<double> options;
        options.m_Base.m_Tolerance = 1e-10;
        math::LbfgsWorkspace<double> workspace;
        const auto result = math::MinimizePreconditionedLBFGS(problem, *scaling, std::span<double>(solution), workspace, options);
        Check(result.m_Status == Status::Converged && result.m_Iterations == 1, "exact LBFGS one iteration");
        Check(MaxDifference(solution, problem.m_Center) <= 1e-12, "exact LBFGS solution");
        PrintResult("exact M LBFGS quadratic n=1000", result, MaxDifference(solution, problem.m_Center));
    }
}

// 負曲率: 初期点 (0, 0.5) で ∇f = (0, −0.375)、Hessian = diag(1, −0.25)、M = diag(1, 4)。
// 内側 1 反復目の方向 d = −M⁻¹∇f = (0, 0.09375) で負曲率になり、p = d です。Armijo の初期刻み 1 で受理されます
// （f: −0.109375 → 約 −0.1452）。閾値: x = (0, 0.59375) と 1e−15 以内、負曲率 1 回、Hessian 作用 1 回、評価 2 回。
// 最後まで解くと (0, 1) に着きます（|x₀| <= 1e−8、|x₁ − 1| <= 1e−8）。
void TestNegativeCurvature()
{
    const SaddleProblem problem;
    const std::vector<double> diagonal = {1.0, 4.0};
    const auto scaling = math::DiagonalScaling<double>::FromDiagonal(diagonal);
    Check(scaling.has_value() == true, "saddle scaling created");
    if (scaling.has_value() == false)
    {
        return;
    }
    math::NewtonCgWorkspace<double> workspace;
    std::vector<double> solution = {0.0, 0.5};
    math::NewtonCgOptions<double> options;
    options.m_Base.m_MaxIterations = 1;
    const auto result = math::MinimizePreconditionedNewtonCG(problem, problem, *scaling, std::span<double>(solution), workspace, options);
    Check(result.m_Iterations == 1 && result.m_Evaluations == 2, "negative curvature accepted first step");
    Check(std::abs(solution[0]) <= 1e-15 && std::abs(solution[1] - 0.59375) <= 1e-15, "negative curvature preconditioned steepest descent");
    Check(result.m_NegativeCurvatureSteps == 1 && result.m_HessianProducts == 1, "negative curvature counted");

    std::vector<double> full = {0.0, 0.5};
    math::NewtonCgOptions<double> fullOptions;
    fullOptions.m_Base.m_Tolerance = 1e-10;
    const auto fullResult = math::MinimizePreconditionedNewtonCG(problem, problem, *scaling, std::span<double>(full), workspace, fullOptions);
    Check(fullResult.m_Status == Status::Converged && std::abs(full[0]) <= 1e-8 && std::abs(full[1] - 1.0) <= 1e-8, "saddle minimum");
    PrintResult("saddle M=diag(1,4) NewtonCG", fullResult, std::abs(full[1] - 1.0));
}

// σ = 1e−2 の拡張 Rosenbrock（n = 1000、LA00 C と同じ問題）に、変数の scale を打ち消す M = S² = diag(1, σ², …) を与えます。
// 判定は既知解への収束（max|y − y*|/max(1, |y*|) <= 1e−6）だけで、反復・評価回数は前処理なしと並べて記録します。
void TestScaledRosenbrock()
{
    const Rosenbrock problem{1000, 1e-2};
    std::vector<double> diagonal(1000);
    std::vector<double> expected(1000);
    for (std::size_t i = 0; i < 1000; ++i)
    {
        diagonal[i] = problem.Factor(i) * problem.Factor(i);
        expected[i] = 1.0 / problem.Factor(i);
    }
    const auto scaling = math::DiagonalScaling<double>::FromDiagonal(diagonal);
    Check(scaling.has_value() == true, "S^2 scaling created");
    if (scaling.has_value() == false)
    {
        return;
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
    {
        math::LbfgsOptions<double> options;
        options.m_Base.m_Tolerance = 1e-8;
        options.m_Base.m_MaxIterations = 20000;
        math::LbfgsWorkspace<double> workspace;
        std::vector<double> plain = RosenbrockStart(problem);
        const auto plainResult = math::MinimizeLBFGS(problem, std::span<double>(plain), workspace, options);
        std::vector<double> solution = RosenbrockStart(problem);
        const auto result = math::MinimizePreconditionedLBFGS(problem, *scaling, std::span<double>(solution), workspace, options);
        Check(result.m_Status == Status::Converged && error(solution) <= 1e-6, "scaled Rosenbrock LBFGS with S^2 converged");
        PrintResult("Rosenbrock sigma=1e-2 LBFGS", plainResult, error(plain));
        PrintResult("Rosenbrock sigma=1e-2 LBFGS M=S^2", result, error(solution));
    }
    {
        math::NewtonCgOptions<double> options;
        options.m_Base.m_Tolerance = 1e-8;
        options.m_Base.m_MaxIterations = 20000;
        math::NewtonCgWorkspace<double> workspace;
        std::vector<double> plain = RosenbrockStart(problem);
        const auto plainResult = math::MinimizeNewtonCG(problem, problem, std::span<double>(plain), workspace, options);
        std::vector<double> solution = RosenbrockStart(problem);
        const auto result = math::MinimizePreconditionedNewtonCG(problem, problem, *scaling, std::span<double>(solution), workspace, options);
        Check(result.m_Status == Status::Converged && error(solution) <= 1e-6, "scaled Rosenbrock NewtonCG with S^2 converged");
        PrintResult("Rosenbrock sigma=1e-2 NewtonCG", plainResult, error(plain));
        PrintResult("Rosenbrock sigma=1e-2 NewtonCG M=S^2", result, error(solution));
    }
}

// DiagonalScaling の生成と Apply の検査です。
void TestDiagonalScaling()
{
    auto rejects = [](std::vector<double> diagonal, const char* name)
    {
        Check(math::DiagonalScaling<double>::FromDiagonal(diagonal).has_value() == false, name);
    };
    rejects({}, "scaling rejects empty");
    rejects({1.0, 0.0}, "scaling rejects zero");
    rejects({1.0, -2.0}, "scaling rejects negative");
    rejects({1.0, std::numeric_limits<double>::quiet_NaN()}, "scaling rejects NaN");
    rejects({1.0, std::numeric_limits<double>::infinity()}, "scaling rejects infinity");
    rejects({1.0, 1e-320}, "scaling rejects overflowing inverse");
    const std::vector<double> diagonal = {2.0, 4.0, 0.5};
    const auto scaling = math::DiagonalScaling<double>::FromDiagonal(diagonal);
    Check(scaling.has_value() == true && scaling->GetSize() == 3, "scaling created");
    if (scaling.has_value() == false)
    {
        return;
    }
    const std::vector<double> residual = {1.0, -2.0, 3.0};
    std::vector<double> output(3);
    // 閾値: 2 のべき乗の対角なので M⁻¹r は厳密に (0.5, −0.5, 6)。
    Check(scaling->Apply(residual, residual, output) == true && output == std::vector<double>{0.5, -0.5, 6.0}, "scaling apply");
    std::vector<double> shorter(2);
    Check(scaling->Apply(residual, residual, shorter) == false, "scaling rejects size mismatch");
}

// float でも同じ API で解けることを確認します（閾値: 誤差 1e−4 以下、許容値 1e−4）。
void TestFloat()
{
    const DiagonalQuadratic<float> problem(64, 4);
    std::vector<float> diagonal(64);
    for (std::size_t i = 0; i < 64; ++i)
    {
        diagonal[i] = 1.0f + static_cast<float>(i % 3);
    }
    const auto scaling = math::DiagonalScaling<float>::FromDiagonal(diagonal);
    Check(scaling.has_value() == true, "float scaling created");
    if (scaling.has_value() == false)
    {
        return;
    }
    auto error = [&](const std::vector<float>& solution)
    {
        float value = 0.0f;
        for (std::size_t i = 0; i < solution.size(); ++i)
        {
            value = std::max(value, std::abs(solution[i] - problem.m_Center[i]));
        }
        return value;
    };
    {
        std::vector<float> solution(64, 0.0f);
        math::LbfgsOptions<float> options;
        options.m_Base.m_Tolerance = 1e-4f;
        math::LbfgsWorkspace<float> workspace;
        const auto result = math::MinimizePreconditionedLBFGS(problem, *scaling, std::span<float>(solution), workspace, options);
        Check(result.m_Status == Status::Converged && error(solution) <= 1e-4f, "float LBFGS");
    }
    {
        std::vector<float> solution(64, 0.0f);
        math::NewtonCgOptions<float> options;
        options.m_Base.m_Tolerance = 1e-4f;
        math::NewtonCgWorkspace<float> workspace;
        const auto result = math::MinimizePreconditionedNewtonCG(problem, problem, *scaling, std::span<float>(solution), workspace, options);
        Check(result.m_Status == Status::Converged && error(solution) <= 1e-4f, "float NewtonCG");
    }
}

// 前処理の失敗注入（false・NaN・不定値）と引数違反です。問題は対角二次関数 n = 100（M = I の対角前処理）。
// - 1 回目の呼出で失敗: どちらの解法も反復 0 回で、解は初期点のまま。
// - L-BFGS の 2 回目（組を採用した後の yᵀM⁻¹y）で失敗: 反復 1 回で止まり、解は受理した点。
// - Newton-CG の 2 回目（内側 CG の途中）で失敗: 反復 0 回、Hessian 作用 1 回。
void TestFailures()
{
    const DiagonalQuadratic<double> problem(100, 5);
    auto makeFailing = [](std::size_t failAt, bool returnsNaN, bool isIndefinite)
    {
        DiagonalPreconditioner<double> preconditioner;
        preconditioner.m_Diagonal.assign(100, 1.0);
        preconditioner.m_FailAt = failAt;
        preconditioner.m_ReturnsNaN = returnsNaN;
        preconditioner.m_IsIndefinite = isIndefinite;
        return preconditioner;
    };
    struct Case
    {
        std::size_t m_FailAt;
        bool m_ReturnsNaN;
        bool m_IsIndefinite;
        Status m_Expected;
        const char* m_Name;
    };
    const Case cases[] = {
        {1, false, false, Status::EvaluationFailure, "preconditioner failure at start"},
        {1, true, false, Status::NonFinite, "preconditioner NaN at start"},
        {1, false, true, Status::EvaluationFailure, "preconditioner not positive definite at start"},
    };
    for (const Case& failure : cases)
    {
        {
            const auto preconditioner = makeFailing(failure.m_FailAt, failure.m_ReturnsNaN, failure.m_IsIndefinite);
            std::vector<double> solution(100, 0.0);
            math::LbfgsWorkspace<double> workspace;
            const auto result = math::MinimizePreconditionedLBFGS(problem, preconditioner, std::span<double>(solution), workspace);
            Check(result.m_Status == failure.m_Expected && result.m_Iterations == 0 && result.m_Evaluations == 1, failure.m_Name);
            Check(std::all_of(solution.begin(), solution.end(), [](double value)
            {
                return value == 0.0;
            }), failure.m_Name);
        }
        {
            const auto preconditioner = makeFailing(failure.m_FailAt, failure.m_ReturnsNaN, failure.m_IsIndefinite);
            std::vector<double> solution(100, 0.0);
            math::NewtonCgWorkspace<double> workspace;
            const auto result = math::MinimizePreconditionedNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace);
            Check(result.m_Status == failure.m_Expected && result.m_Iterations == 0 && result.m_HessianProducts == 0, failure.m_Name);
            Check(std::all_of(solution.begin(), solution.end(), [](double value)
            {
                return value == 0.0;
            }), failure.m_Name);
        }
    }
    {
        const auto preconditioner = makeFailing(2, false, false);
        std::vector<double> solution(100, 0.0);
        math::LbfgsWorkspace<double> workspace;
        const auto result = math::MinimizePreconditionedLBFGS(problem, preconditioner, std::span<double>(solution), workspace);
        const bool hasMoved = std::any_of(solution.begin(), solution.end(), [](double value)
        {
            return value != 0.0;
        });
        Check(result.m_Status == Status::EvaluationFailure && result.m_Iterations == 1 && hasMoved == true, "LBFGS preconditioner failure at gamma update");
    }
    {
        const auto preconditioner = makeFailing(2, false, true);
        std::vector<double> solution(100, 0.0);
        math::LbfgsWorkspace<double> workspace;
        const auto result = math::MinimizePreconditionedLBFGS(problem, preconditioner, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::EvaluationFailure && result.m_Iterations == 1, "LBFGS indefinite at gamma update");
    }
    {
        const auto preconditioner = makeFailing(2, false, false);
        std::vector<double> solution(100, 0.0);
        math::NewtonCgOptions<double> options;
        options.m_MaxForcing = 1e-12;
        math::NewtonCgWorkspace<double> workspace;
        const auto result = math::MinimizePreconditionedNewtonCG(problem, problem, preconditioner, std::span<double>(solution), workspace, options);
        Check(result.m_Status == Status::EvaluationFailure && result.m_Iterations == 0 && result.m_HessianProducts == 1, "NewtonCG preconditioner failure inside CG");
    }
    // 引数違反は InvalidInput で、前処理を呼ばず解を変更しません。
    {
        const auto preconditioner = makeFailing(0, false, false);
        std::vector<double> solution(99, 0.0);
        math::LbfgsWorkspace<double> lbfgsWorkspace;
        const auto lbfgs = math::MinimizePreconditionedLBFGS(problem, preconditioner, std::span<double>(solution), lbfgsWorkspace);
        math::NewtonCgWorkspace<double> newtonWorkspace;
        const auto newton = math::MinimizePreconditionedNewtonCG(problem, problem, preconditioner, std::span<double>(solution), newtonWorkspace);
        Check(lbfgs.m_Status == Status::InvalidInput && newton.m_Status == Status::InvalidInput && preconditioner.m_Calls == 0, "invalid size mismatch");
        math::LbfgsOptions<double> options;
        options.m_History = 0;
        std::vector<double> sized(100, 0.0);
        const auto zeroHistory = math::MinimizePreconditionedLBFGS(problem, preconditioner, std::span<double>(sized), lbfgsWorkspace, options);
        Check(zeroHistory.m_Status == Status::InvalidInput, "invalid zero history");
        math::NewtonCgOptions<double> newtonOptions;
        newtonOptions.m_MaxForcing = 1.0;
        const auto badForcing = math::MinimizePreconditionedNewtonCG(problem, problem, preconditioner, std::span<double>(sized), newtonWorkspace, newtonOptions);
        Check(badForcing.m_Status == Status::InvalidInput, "invalid forcing");
    }
}

// workspace の保持容量が前処理なしと同じで、同じ workspace を再利用した 2 回目の最小化では割当が発生しないことを確認します。
void TestWorkspace()
{
    const Rosenbrock problem{1000, 1.0};
    std::vector<double> diagonal(1000);
    for (std::size_t i = 0; i < 1000; ++i)
    {
        diagonal[i] = (i % 2 == 0) ? 2.0 : 1.0;
    }
    const auto scaling = math::DiagonalScaling<double>::FromDiagonal(diagonal);
    Check(scaling.has_value() == true, "workspace scaling created");
    if (scaling.has_value() == false)
    {
        return;
    }
    {
        math::LbfgsOptions<double> options;
        options.m_Base.m_Tolerance = 1e-8;
        math::LbfgsWorkspace<double> workspace;
        std::vector<double> solution = RosenbrockStart(problem);
        (void)math::MinimizePreconditionedLBFGS(problem, *scaling, std::span<double>(solution), workspace, options);
        // 2·m·n + 2·m + 4·n（MinimizeLBFGS と同じ）。
        Check(workspace.GetStorageBytes() == (2 * 8 * 1000 + 2 * 8 + 4 * 1000) * sizeof(double), "LBFGS workspace storage unchanged");
        solution = RosenbrockStart(problem);
        g_AllocationCount = 0;
        g_IsCounting = true;
        const auto result = math::MinimizePreconditionedLBFGS(problem, *scaling, std::span<double>(solution), workspace, options);
        g_IsCounting = false;
        Check(result.m_Status == Status::Converged && g_AllocationCount == 0, "LBFGS warm run allocates nothing");
    }
    {
        math::NewtonCgOptions<double> options;
        options.m_Base.m_Tolerance = 1e-8;
        math::NewtonCgWorkspace<double> workspace;
        std::vector<double> solution = RosenbrockStart(problem);
        (void)math::MinimizePreconditionedNewtonCG(problem, problem, *scaling, std::span<double>(solution), workspace, options);
        Check(workspace.GetStorageBytes() == 7 * 1000 * sizeof(double), "NewtonCG workspace storage 7n unchanged");
        solution = RosenbrockStart(problem);
        g_AllocationCount = 0;
        g_IsCounting = true;
        const auto result = math::MinimizePreconditionedNewtonCG(problem, problem, *scaling, std::span<double>(solution), workspace, options);
        g_IsCounting = false;
        Check(result.m_Status == Status::Converged && g_AllocationCount == 0, "NewtonCG warm run allocates nothing");
    }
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
    TestIdentityMatchesPlain();
    TestLbfgsScalingInvariance();
    TestExactPreconditioner();
    TestNegativeCurvature();
    TestScaledRosenbrock();
    TestDiagonalScaling();
    TestFloat();
    TestFailures();
    TestWorkspace();
    if (g_FailureCount != 0)
    {
        std::printf("LA03 variable scaling: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("LA03 variable scaling: all checks passed\n");
    return 0;
}
