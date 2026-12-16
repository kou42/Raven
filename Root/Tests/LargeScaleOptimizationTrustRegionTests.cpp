// Large Scale Optimization ロードマップ LA01 の検証です（trust region 型 Newton-CG、Roadmap §14）。
// - 判定は assert ではなく Check で行い、失敗数を終了コードで返します（Release / NDEBUG でも同じ検証が有効）。
// - 独立参照は既知解と、手計算した 1 反復目の刻み（二次モデルと境界の解析解）です。
// - 事前に固定した閾値は各 Check に記載しています。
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

// 対角の二次関数 ½Σdᵢ(xᵢ − cᵢ)²（最小点 c）。dᵢ は distinct 個の値を繰り返します（CG が distinct 反復で厳密に解くため）。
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
struct Rosenbrock
{
    std::size_t m_Size = 0;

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
            gradient[i] = -400.0 * x[i] * a - 2.0 * b;
            gradient[i + 1] = 200.0 * a;
        }
        return true;
    }

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        for (std::size_t i = 0; i + 1 < x.size(); i += 2)
        {
            const double h00 = 1200.0 * x[i] * x[i] - 400.0 * x[i + 1] + 2.0;
            const double h01 = -400.0 * x[i];
            product[i] = h00 * direction[i] + h01 * direction[i + 1];
            product[i + 1] = h01 * direction[i] + 200.0 * direction[i + 1];
        }
        return true;
    }
};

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

// 非凸関数 f = ½x₀² − ½x₁² + ¼x₁⁴。最小点は (0, ±1)（f = −¼）、Hessian は diag(1, 3x₁² − 1)。
// 失敗注入: m_FailEvaluateAt 回目の Evaluate が false、m_InfinityAbove より大きい x₁ で目的値 +∞、
// m_FailHessianAt 回目の Apply が false（m_HessianReturnsNaN なら NaN）を返します。
struct SaddleProblem
{
    std::size_t m_FailEvaluateAt = 0;
    std::size_t m_FailHessianAt = 0;
    bool m_HessianReturnsNaN = false;
    double m_InfinityAbove = std::numeric_limits<double>::infinity();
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
        if (x[1] > m_InfinityAbove)
        {
            value = std::numeric_limits<double>::infinity();
        }
        gradient[0] = x[0];
        gradient[1] = -x[1] + square * x[1];
        return true;
    }

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        ++m_HessianCalls;
        if (m_FailHessianAt != 0 && m_HessianCalls == m_FailHessianAt)
        {
            if (m_HessianReturnsNaN == false)
            {
                return false;
            }
            product[0] = std::numeric_limits<double>::quiet_NaN();
            product[1] = 0.0;
            return true;
        }
        product[0] = direction[0];
        product[1] = (3.0 * x[1] * x[1] - 1.0) * direction[1];
        return true;
    }
};

// 勾配の符号を偽る問題 f = ½‖x‖²、報告する勾配は −x。モデルは減少を予測するが実際の f は増えるため、試行は常に棄却されます。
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

// 半径が十分大きく強制項が小さければ、内側 CG がほぼ厳密に解き 1 反復で最小点に着きます（LO03 の同名テストと同じ構成）。
// 丸めのため CG は distinct 回で残差 0 にはならないので、Hessian 作用の回数は判定せず表示だけします。
void TestQuadraticOneIteration()
{
    const DiagonalQuadratic<double> problem(1000, 3);
    std::vector<double> solution(1000, 0.0);
    math::TrustRegionOptions<double> options;
    options.m_Base.m_Tolerance = 1e-10;
    options.m_InitialRadius = 1e6;
    options.m_MaxForcing = 1e-12;
    math::TrustRegionWorkspace<double> workspace;
    const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace, options);
    // 閾値: 1 反復、解の誤差 1e−10 以下（LO03 と同じ）。
    Check(result.m_Status == Status::Converged, "quadratic converged");
    Check(result.m_Iterations == 1 && result.m_Evaluations == 2, "quadratic one iteration");
    Check(MaxDifference(solution, problem.m_Center) <= 1e-10, "quadratic solution");
    Check(result.m_NegativeCurvatureSteps == 0, "quadratic no negative curvature");
    std::printf("quadratic n=1000: iter=%zu Hv=%zu error=%.2e\n", result.m_Iterations, result.m_HessianProducts,
        MaxDifference(solution, problem.m_Center));
}

// 半径が小さいと、CG が境界を越える時点で境界上の点を返します。1 反復目の刻みの長さは Δ₀ に一致します。
void TestBoundaryStep()
{
    const DiagonalQuadratic<double> problem(100, 5);
    std::vector<double> solution(100, 0.0);
    const std::vector<double> start = solution;
    math::TrustRegionOptions<double> options;
    options.m_Base.m_MaxIterations = 1;
    options.m_InitialRadius = 0.1;
    math::TrustRegionWorkspace<double> workspace;
    const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace, options);
    double norm = 0.0;
    for (std::size_t i = 0; i < solution.size(); ++i)
    {
        norm += (solution[i] - start[i]) * (solution[i] - start[i]);
    }
    norm = std::sqrt(norm);
    // 閾値: 1 反復で IterationLimit、刻みの長さ |‖p‖ − 0.1| <= 1e−14、目的値が減少。
    double initialValue = 0.0;
    std::vector<double> gradient(100);
    (void)problem.Evaluate(start, initialValue, gradient);
    Check(result.m_Status == Status::IterationLimit && result.m_Iterations == 1, "boundary one iteration");
    Check(std::abs(norm - 0.1) <= 1e-14, "boundary step length equals radius");
    Check(result.m_Objective < initialValue, "boundary step decreases objective");
}

// 負曲率: 初期点 (0, 0.5) では ∇f = (0, −0.375)、Hessian = diag(1, −0.25)。内側 1 反復目で負曲率になり、
// p = Δ·(−∇f)/‖∇f‖ = (0, Δ) が厳密解です。Δ₀ = 0.2 では ρ > ¾ で受理されます。
void TestNegativeCurvature()
{
    const SaddleProblem problem;
    std::vector<double> solution = {0.0, 0.5};
    math::TrustRegionOptions<double> options;
    options.m_Base.m_MaxIterations = 1;
    options.m_InitialRadius = 0.2;
    math::TrustRegionWorkspace<double> workspace;
    const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace, options);
    // 閾値: x = (0, 0.7) と 1e−15 以内、負曲率 1 回、Hessian 作用 1 回。
    Check(result.m_Iterations == 1 && result.m_Evaluations == 2, "negative curvature accepted first step");
    Check(std::abs(solution[0]) <= 1e-15 && std::abs(solution[1] - 0.7) <= 1e-15, "negative curvature boundary step");
    Check(result.m_NegativeCurvatureSteps == 1 && result.m_HessianProducts == 1, "negative curvature counted");

    // 最後まで解くと最小点 (0, 1) に着きます（閾値: |x₀| <= 1e−10、|x₁ − 1| <= 1e−10、|f + ¼| <= 1e−14）。
    std::vector<double> full = {0.0, 0.5};
    math::TrustRegionOptions<double> fullOptions;
    fullOptions.m_Base.m_Tolerance = 1e-10;
    const auto fullResult = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(full), workspace, fullOptions);
    Check(fullResult.m_Status == Status::Converged, "saddle converged");
    Check(std::abs(full[0]) <= 1e-10 && std::abs(full[1] - 1.0) <= 1e-10 && std::abs(fullResult.m_Objective + 0.25) <= 1e-14, "saddle minimum");
    if (fullResult.m_Status != Status::Converged)
    {
        std::printf("saddle status=%d |grad|=%.3e\n", static_cast<int>(fullResult.m_Status), fullResult.m_GradientNorm);
    }
    std::printf("saddle (0, 0.5): iter=%zu evals=%zu Hv=%zu negative curvature=%zu x=(%.3e, %.15f)\n", fullResult.m_Iterations,
        fullResult.m_Evaluations, fullResult.m_HessianProducts, fullResult.m_NegativeCurvatureSteps, full[0], full[1]);
}

// 棄却: Δ₀ = 1 では p = (0, 1)、x + p = (0, 1.5) で f が増えるため棄却され、Δ ← ¼‖p‖ = 0.25 になります。
// 次の p = (0, 0.25) は ρ ≈ 0.917 で受理されます。目的値が +∞ になる試行（x₁ > 1.2）も同じく棄却されることを確認します。
void TestRejection()
{
    for (const bool isInfinite : {false, true})
    {
        SaddleProblem problem;
        if (isInfinite == true)
        {
            problem.m_InfinityAbove = 1.2;
        }
        std::vector<double> solution = {0.0, 0.5};
        math::TrustRegionOptions<double> options;
        options.m_Base.m_MaxIterations = 1;
        math::TrustRegionWorkspace<double> workspace;
        const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace, options);
        // 閾値: 評価 3 回（初期点、棄却、受理）、受理 1 回、作用 2 回、負曲率 2 回、x = (0, 0.75) と 1e−15 以内。
        Check(result.m_Status == Status::IterationLimit, "rejection iteration limit");
        Check(result.m_Evaluations == 3 && result.m_Iterations == 1, "rejection evaluations");
        Check(result.m_HessianProducts == 2 && result.m_NegativeCurvatureSteps == 2, "rejection products");
        Check(std::abs(solution[0]) <= 1e-15 && std::abs(solution[1] - 0.75) <= 1e-15, "rejection shrunk step");
    }
}

// 拡張 Rosenbrock n = 1000 を既知解へ解きます（閾値: max|x − 1| <= 1e−6）。
void TestRosenbrock()
{
    const Rosenbrock problem{1000};
    for (const double maxForcing : {0.5, 1e-6})
    {
        std::vector<double> solution = RosenbrockStart(1000);
        math::TrustRegionOptions<double> options;
        options.m_Base.m_Tolerance = 1e-8;
        options.m_MaxForcing = maxForcing;
        math::TrustRegionWorkspace<double> workspace;
        const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace, options);
        const std::vector<double> ones(1000, 1.0);
        const double error = MaxDifference(solution, ones);
        Check(result.m_Status == Status::Converged && error <= 1e-6, "Rosenbrock n=1000 known solution");
        std::printf("Rosenbrock n=1000 max forcing %.0e: iter=%zu evals=%zu Hv=%zu negative curvature=%zu error=%.3e\n", maxForcing,
            result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, result.m_NegativeCurvatureSteps, error);
    }
}

// float でも同じ API で解けることを確認します（閾値: 誤差 1e−4 以下、許容値 1e−4）。
void TestFloat()
{
    const DiagonalQuadratic<float> problem(64, 4);
    std::vector<float> solution(64, 0.0f);
    math::TrustRegionOptions<float> options;
    options.m_Base.m_Tolerance = 1e-4f;
    math::TrustRegionWorkspace<float> workspace;
    const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<float>(solution), workspace, options);
    float error = 0.0f;
    for (std::size_t i = 0; i < solution.size(); ++i)
    {
        error = std::max(error, std::abs(solution[i] - problem.m_Center[i]));
    }
    Check(result.m_Status == Status::Converged && error <= 1e-4f, "float quadratic");
}

void TestFailures()
{
    math::TrustRegionWorkspace<double> workspace;
    // 引数違反は InvalidInput で、解を変更しません。
    {
        const SaddleProblem problem;
        auto invalid = [&](const math::TrustRegionOptions<double>& options, std::size_t size, const char* name)
        {
            std::vector<double> solution(size, 0.5);
            const std::vector<double> before = solution;
            const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace, options);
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
    // 初期点の評価失敗、試行点の評価失敗、Hessian 作用の失敗・NaN。
    {
        SaddleProblem problem;
        problem.m_FailEvaluateAt = 1;
        std::vector<double> solution = {0.0, 0.5};
        const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::EvaluationFailure && result.m_Evaluations == 1, "initial evaluation failure");
    }
    {
        SaddleProblem problem;
        problem.m_FailEvaluateAt = 2;
        std::vector<double> solution = {0.0, 0.5};
        const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::EvaluationFailure && solution[1] == 0.5, "trial evaluation failure keeps last point");
    }
    {
        SaddleProblem problem;
        problem.m_FailHessianAt = 1;
        std::vector<double> solution = {0.0, 0.5};
        const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::EvaluationFailure && result.m_HessianProducts == 1, "Hessian failure");
    }
    {
        SaddleProblem problem;
        problem.m_FailHessianAt = 1;
        problem.m_HessianReturnsNaN = true;
        std::vector<double> solution = {0.0, 0.5};
        const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::NonFinite, "Hessian NaN");
    }
    // 常に棄却される問題では、半径が下限を下回って LineSearchFailed になり、解は初期点のままです。
    {
        const MisleadingProblem problem;
        std::vector<double> solution = {1.0, -2.0};
        const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::LineSearchFailed && result.m_Iterations == 0, "radius collapse");
        Check(solution[0] == 1.0 && solution[1] == -2.0, "radius collapse keeps start");
        std::printf("radius collapse: evaluations=%zu\n", result.m_Evaluations);
    }
}

// 同じ workspace を再利用した 2 回目の最小化では割当が発生しないこと、保持容量が 7n 要素であることを確認します。
void TestWorkspace()
{
    const Rosenbrock problem{1000};
    math::TrustRegionWorkspace<double> workspace;
    std::vector<double> solution = RosenbrockStart(1000);
    math::TrustRegionOptions<double> options;
    options.m_Base.m_Tolerance = 1e-8;
    (void)math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace, options);
    Check(workspace.GetStorageBytes() == 7 * 1000 * sizeof(double), "workspace storage 7n");
    solution = RosenbrockStart(1000);
    g_AllocationCount = 0;
    g_IsCounting = true;
    const auto result = math::MinimizeTrustRegionNewtonCG(problem, problem, std::span<double>(solution), workspace, options);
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
    TestQuadraticOneIteration();
    TestBoundaryStep();
    TestNegativeCurvature();
    TestRejection();
    TestRosenbrock();
    TestFloat();
    TestFailures();
    TestWorkspace();
    if (g_FailureCount != 0)
    {
        std::printf("LA01 trust region: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("LA01 trust region: all checks passed\n");
    return 0;
}
