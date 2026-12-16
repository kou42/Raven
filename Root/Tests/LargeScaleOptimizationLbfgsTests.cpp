// Large Scale Optimization ロードマップ LO02 の検証です（動的次元 L-BFGS、LO00 Baseline §8）。
// - 判定は assert ではなく Check で行い、失敗数を終了コードで返します（Release / NDEBUG でも同じ検証が有効）。
// - 独立参照は既存の固定次元 LBFGS<History>（GradientOptimizer.h）、既知解、既存 MatrixFree CG です。
// - 事前に固定した閾値: 固定次元版との比較は反復数・評価回数が一致し、解と目的値の差が 1e−12 以下。
//   既知解の誤差は問題ごとに下の Check に記載した値です。
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include "Raven/Math/Numerical/Optimization/DynamicLbfgs.h"
#include "Raven/Math/Numerical/Optimization/GradientOptimizer.h"
#include <algorithm>
#include <array>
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

// ---- 目的関数 ----

// 拡張 Rosenbrock Σ[100(x₂ᵢ − x₂ᵢ₋₁²)² + (1 − x₂ᵢ₋₁)²]（n は偶数、最小点 x = 1）。
template<class T>
T RosenbrockValue(std::span<const T> x, std::span<T> gradient)
{
    T sum = 0;
    for (std::size_t i = 0; i + 1 < x.size(); i += 2)
    {
        const T a = x[i + 1] - x[i] * x[i];
        const T b = T(1) - x[i];
        sum += T(100) * a * a + b * b;
        gradient[i] = T(-400) * x[i] * a - T(2) * b;
        gradient[i + 1] = T(200) * a;
    }
    return sum;
}

// 結合のある固定次元問題: 対称正定値 A（固定 seed）による ½xᵀAx − bᵀx に、各成分の 4 乗項 ¼Σxᵢ⁴ を加えた強凸関数。
// 拡張 Rosenbrock は独立な 2 変数の組の和で次元に依存しないため（LO01 §9）、成分が結合する比較対象として加えます。
template<std::size_t N>
struct CoupledProblem
{
    std::array<std::array<double, N>, N> m_Matrix{};
    std::array<double, N> m_Rhs{};

    CoupledProblem()
    {
        std::mt19937_64 random(2026);
        std::uniform_real_distribution<double> distribution(-1.0, 1.0);
        std::array<std::array<double, N>, N> b{};
        for (auto& row : b)
        {
            for (double& value : row)
            {
                value = distribution(random);
            }
        }
        // A = BᵀB / N + I は対称正定値です。
        for (std::size_t i = 0; i < N; ++i)
        {
            for (std::size_t j = 0; j < N; ++j)
            {
                double sum = 0.0;
                for (std::size_t k = 0; k < N; ++k)
                {
                    sum += b[k][i] * b[k][j];
                }
                m_Matrix[i][j] = sum / static_cast<double>(N) + (i == j ? 1.0 : 0.0);
            }
            m_Rhs[i] = distribution(random);
        }
    }

    double Evaluate(std::span<const double> x, std::span<double> gradient) const
    {
        double value = 0.0;
        for (std::size_t i = 0; i < N; ++i)
        {
            double product = 0.0;
            for (std::size_t j = 0; j < N; ++j)
            {
                product += m_Matrix[i][j] * x[j];
            }
            const double square = x[i] * x[i];
            value += 0.5 * x[i] * product - m_Rhs[i] * x[i] + 0.25 * square * square;
            gradient[i] = product - m_Rhs[i] + square * x[i];
        }
        return value;
    }
};

// 対角の二次関数 ½Σdᵢ(xᵢ − cᵢ)²（最小点 c）。
template<class T>
struct DiagonalQuadratic
{
    std::vector<T> m_Diagonal;
    std::vector<T> m_Center;

    explicit DiagonalQuadratic(std::size_t size)
    {
        std::mt19937_64 random(11);
        std::uniform_real_distribution<double> scale(1.0, 100.0);
        std::uniform_real_distribution<double> center(-1.0, 1.0);
        for (std::size_t i = 0; i < size; ++i)
        {
            m_Diagonal.push_back(static_cast<T>(scale(random)));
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
};

// span 版の拡張 Rosenbrock。評価回数と、指定回目の評価で失敗する注入を持ちます。
template<class T>
struct RosenbrockObjective
{
    std::size_t m_Size = 0;
    mutable std::size_t m_Calls = 0;
    std::size_t m_FailAt = 0;  // 0 なら注入しません。
    bool m_ReturnsNaN = false; // m_FailAt 回目で false の代わりに NaN を返します。

    std::size_t GetSize() const
    {
        return m_Size;
    }

    bool Evaluate(std::span<const T> x, T& value, std::span<T> gradient) const
    {
        ++m_Calls;
        if (m_FailAt != 0 && m_Calls == m_FailAt)
        {
            if (m_ReturnsNaN == false)
            {
                return false;
            }
            value = std::numeric_limits<T>::quiet_NaN();
            std::fill(gradient.begin(), gradient.end(), std::numeric_limits<T>::quiet_NaN());
            return true;
        }
        value = RosenbrockValue<T>(x, gradient);
        return true;
    }
};

template<std::size_t N>
struct CoupledObjective
{
    const CoupledProblem<N>* m_pProblem = nullptr;

    std::size_t GetSize() const
    {
        return N;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        value = m_pProblem->Evaluate(x, gradient);
        return true;
    }
};

// 線形関数 Σxᵢ（下に有界でない）。強 Wolfe の曲率条件を満たす刻みが存在せず、直線探索が失敗します。
struct LinearObjective
{
    std::size_t GetSize() const
    {
        return 4;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        value = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            value += x[i];
            gradient[i] = 1.0;
        }
        return true;
    }
};

// 3D Poisson（7 点、Dirichlet、CSR）の二次エネルギー ½xᵀAx − bᵀx。
using Sparse = math::SparseMatrix<double>;

Sparse BuildPoisson(std::size_t side)
{
    const std::size_t size = side * side * side;
    std::vector<Sparse::Entry> entries;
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

struct PoissonObjective
{
    const Sparse* m_pMatrix = nullptr;
    std::span<const double> m_Rhs;

    std::size_t GetSize() const
    {
        return m_pMatrix->GetSize();
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        if (m_pMatrix->Apply(x, gradient) == false)
        {
            return false;
        }
        value = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            value += 0.5 * x[i] * gradient[i] - m_Rhs[i] * x[i];
            gradient[i] -= m_Rhs[i];
        }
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

// ---- 固定次元版との一致 ----

template<std::size_t History, std::size_t N, class TFixedValue, class TFixedGradient, class TObjective>
void CompareWithFixed(const char* name, TFixedValue&& value, TFixedGradient&& gradient, const TObjective& objective,
    const math::DenseVector<double, N>& start, double tolerance)
{
    const auto fixed = math::LBFGS<History>(value, gradient, start, tolerance, 1000);
    std::vector<double> solution(start.begin(), start.end());
    math::LbfgsWorkspace<double> workspace;
    math::LbfgsOptions<double> options;
    options.m_History = History;
    options.m_Base.m_Tolerance = tolerance;
    const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace, options);
    const double difference = MaxDifference(solution, std::span<const double>(fixed.m_Value));
    const bool isMatched = fixed.m_Status == math::IterativeStatus::Converged && result.m_Status == Status::Converged &&
        result.m_Iterations == fixed.m_Iterations && result.m_Evaluations == fixed.m_FunctionEvaluations &&
        difference <= 1e-12 && std::abs(result.m_Objective - fixed.m_Objective) <= 1e-12;
    Check(isMatched, name);
    std::printf("%-28s fixed iter=%zu f=%zu g=%zu | dynamic iter=%zu evals=%zu | max|dx|=%.3e |df|=%.3e\n", name,
        fixed.m_Iterations, fixed.m_FunctionEvaluations, fixed.m_GradientEvaluations, result.m_Iterations, result.m_Evaluations,
        difference, std::abs(result.m_Objective - fixed.m_Objective));
}

// 収束を要求せず、終了状態・反復数・評価回数・解が固定次元版と一致することだけを確認します。
template<std::size_t History, std::size_t N, class TFixedValue, class TFixedGradient, class TObjective>
void CompareStatusWithFixed(const char* name, TFixedValue&& value, TFixedGradient&& gradient, const TObjective& objective,
    const math::DenseVector<double, N>& start, double tolerance)
{
    const auto fixed = math::LBFGS<History>(value, gradient, start, tolerance, 1000);
    std::vector<double> solution(start.begin(), start.end());
    math::LbfgsWorkspace<double> workspace;
    math::LbfgsOptions<double> options;
    options.m_History = History;
    options.m_Base.m_Tolerance = tolerance;
    const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace, options);
    const bool isSameStatus = (fixed.m_Status == math::IterativeStatus::Converged && result.m_Status == Status::Converged) ||
        (fixed.m_Status == math::IterativeStatus::LineSearchFailed && result.m_Status == Status::LineSearchFailed) ||
        (fixed.m_Status == math::IterativeStatus::MaxIterations && result.m_Status == Status::IterationLimit);
    const double difference = MaxDifference(solution, std::span<const double>(fixed.m_Value));
    Check(isSameStatus && result.m_Iterations == fixed.m_Iterations && result.m_Evaluations == fixed.m_FunctionEvaluations &&
        difference <= 1e-12, name);
    std::printf("%-28s fixed status=%d iter=%zu f=%zu | dynamic status=%d iter=%zu evals=%zu |grad|=%.3e | max|dx|=%.3e\n", name,
        static_cast<int>(fixed.m_Status), fixed.m_Iterations, fixed.m_FunctionEvaluations, static_cast<int>(result.m_Status),
        result.m_Iterations, result.m_Evaluations, result.m_GradientNorm, difference);
}

template<std::size_t N>
void CompareRosenbrock()
{
    auto value = [](const math::DenseVector<double, N>& x)
    {
        std::array<double, N> gradient{};
        return RosenbrockValue<double>(std::span<const double>(x), std::span<double>(gradient));
    };
    auto gradient = [](const math::DenseVector<double, N>& x)
    {
        std::array<double, N> result{};
        RosenbrockValue<double>(std::span<const double>(x), std::span<double>(result));
        return result;
    };
    math::DenseVector<double, N> start{};
    for (std::size_t i = 0; i + 1 < N; i += 2)
    {
        start[i] = -1.2;
        start[i + 1] = 1.0;
    }
    RosenbrockObjective<double> objective;
    objective.m_Size = N;
    char name[64];
    std::snprintf(name, sizeof(name), "fixed match Rosenbrock N=%zu m=8", N);
    CompareWithFixed<8, N>(name, value, gradient, objective, start, 1e-8);
    std::snprintf(name, sizeof(name), "fixed match Rosenbrock N=%zu m=3", N);
    CompareWithFixed<3, N>(name, value, gradient, objective, start, 1e-8);
}

template<std::size_t N>
void CompareCoupled()
{
    const CoupledProblem<N> problem;
    auto value = [&](const math::DenseVector<double, N>& x)
    {
        std::array<double, N> gradient{};
        return problem.Evaluate(std::span<const double>(x), std::span<double>(gradient));
    };
    auto gradient = [&](const math::DenseVector<double, N>& x)
    {
        std::array<double, N> result{};
        problem.Evaluate(std::span<const double>(x), std::span<double>(result));
        return result;
    };
    math::DenseVector<double, N> start{};
    start.fill(2.0);
    const CoupledObjective<N> objective{&problem};
    char name[64];
    std::snprintf(name, sizeof(name), "fixed match coupled N=%zu m=8", N);
    CompareWithFixed<8, N>(name, value, gradient, objective, start, 1e-8);
    std::snprintf(name, sizeof(name), "fixed match coupled N=%zu m=1", N);
    CompareWithFixed<1, N>(name, value, gradient, objective, start, 1e-8);
    // 許容値 1e−10 では、N = 32 で固定次元版・動的次元版ともに ‖∇f‖ ≈ 1e−9 で LineSearchFailed になります（LO02 記録）。
    // 失敗時も両者が同じ反復列をたどることを確認します。
    std::snprintf(name, sizeof(name), "fixed match coupled N=%zu tight", N);
    CompareStatusWithFixed<8, N>(name, value, gradient, objective, start, 1e-10);
}

// ---- 既知解 ----

void TestDiagonalQuadratic()
{
    const DiagonalQuadratic<double> objective(1000);
    std::vector<double> solution(1000, 0.0);
    math::LbfgsWorkspace<double> workspace;
    math::LbfgsOptions<double> options;
    options.m_Base.m_Tolerance = 1e-10;
    const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace, options);
    // ‖∇f‖ <= 1e−10、最小固有値 >= 1 なので ‖x − c‖₂ <= 1e−10 です。
    const double error = MaxDifference(solution, objective.m_Center);
    Check(result.m_Status == Status::Converged && error <= 1e-10, "diagonal quadratic n=1000 known solution");
    std::printf("diagonal quadratic n=1000 iter=%zu evals=%zu error=%.3e\n", result.m_Iterations, result.m_Evaluations, error);
}

void TestRosenbrockLarge()
{
    RosenbrockObjective<double> objective;
    objective.m_Size = 1000;
    std::vector<double> solution(1000);
    for (std::size_t i = 0; i < solution.size(); i += 2)
    {
        solution[i] = -1.2;
        solution[i + 1] = 1.0;
    }
    math::LbfgsWorkspace<double> workspace;
    math::LbfgsOptions<double> options;
    options.m_Base.m_Tolerance = 1e-8;
    const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace, options);
    double error = 0.0;
    for (const double value : solution)
    {
        error = std::max(error, std::abs(value - 1.0));
    }
    Check(result.m_Status == Status::Converged && error <= 1e-6, "Rosenbrock n=1000 known solution");
    std::printf("Rosenbrock n=1000 iter=%zu evals=%zu error=%.3e\n", result.m_Iterations, result.m_Evaluations, error);
}

void TestPoisson()
{
    const Sparse matrix = BuildPoisson(16);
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
    const PoissonObjective objective{&matrix, rhs};
    std::vector<double> cgSolution(size, 0.0);
    math::IterativeSolveOptions<double> cgOptions;
    cgOptions.m_Tolerance = 1e-10;
    const auto cg = math::SolveMatrixFreeCG<double>(matrix, rhs, cgSolution, cgOptions);
    double minimum = 0.0;
    std::vector<double> scratch(size);
    objective.Evaluate(exact, minimum, scratch);
    // 7 点 Laplacian（side = 16）の最小固有値は 3·(2 − 2cos(π/17)) ≈ 0.1022 なので、‖x − x*‖₂ <= ‖∇f‖₂ / 0.1022 です。
    for (const double tolerance : {1e-5, 1e-8})
    {
        std::vector<double> solution(size, 0.0);
        math::LbfgsWorkspace<double> workspace;
        math::LbfgsOptions<double> options;
        options.m_Base.m_Tolerance = tolerance;
        options.m_Base.m_MaxIterations = 5000;
        const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace, options);
        double squared = 0.0;
        for (std::size_t i = 0; i < size; ++i)
        {
            squared += (solution[i] - exact[i]) * (solution[i] - exact[i]);
        }
        const double error = std::sqrt(squared);
        const double bound = result.m_GradientNorm / 0.1022;
        if (tolerance == 1e-5)
        {
            Check(result.m_Status == Status::Converged && error <= bound, "Poisson n=4096 tolerance 1e-5 known solution");
        }
        else
        {
            // 許容値 1e−8 は、強 Wolfe の十分減少条件 f(x + αd) <= f(x) + c₁αφ'(0) が f の丸め（|f*|·ε）より小さい減少を
            // 判定できないため、到達前に LineSearchFailed になります（LO02 記録）。最後に受理した点の誤差が勾配の上界以内であることを確認します。
            Check((result.m_Status == Status::Converged || result.m_Status == Status::LineSearchFailed) && error <= bound,
                "Poisson n=4096 tolerance 1e-8 last accepted point");
        }
        std::printf("Poisson n=%zu L-BFGS m=8 tolerance=%.0e status=%d iter=%zu evals=%zu |grad|=%.3e ||x-x*||=%.3e bound=%.3e f*=%.6f |f*|eps=%.3e | CG iter=%zu\n",
            size, tolerance, static_cast<int>(result.m_Status), result.m_Iterations, result.m_Evaluations, result.m_GradientNorm, error,
            bound, minimum, std::abs(minimum) * std::numeric_limits<double>::epsilon(), cg.m_Iterations);
    }
}

void TestFloat()
{
    const DiagonalQuadratic<float> objective(100);
    std::vector<float> solution(100, 0.0f);
    math::LbfgsWorkspace<float> workspace;
    math::LbfgsOptions<float> options;
    options.m_Base.m_Tolerance = 1e-4f;
    const auto result = math::MinimizeLBFGS<float>(objective, std::span<float>(solution), workspace, options);
    float error = 0.0f;
    for (std::size_t i = 0; i < solution.size(); ++i)
    {
        error = std::max(error, std::abs(solution[i] - objective.m_Center[i]));
    }
    Check(result.m_Status == Status::Converged && error <= 1e-4f, "float diagonal quadratic");
    std::printf("float diagonal quadratic n=100 iter=%zu evals=%zu error=%.3e\n", result.m_Iterations, result.m_Evaluations, error);
}

// ---- 境界・失敗 ----

void TestZeroGradientStart()
{
    const DiagonalQuadratic<double> objective(10);
    std::vector<double> solution = objective.m_Center;
    math::LbfgsWorkspace<double> workspace;
    const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace);
    Check(result.m_Status == Status::Converged && result.m_Iterations == 0 && result.m_Evaluations == 1 &&
        result.m_GradientNorm == 0.0, "zero gradient start");
}

void TestInvalidInput()
{
    RosenbrockObjective<double> objective;
    objective.m_Size = 4;
    math::LbfgsWorkspace<double> workspace;
    std::vector<double> solution{-1.2, 1.0, -1.2, 1.0};
    const std::vector<double> original = solution;
    auto expectInvalid = [&](std::span<double> x, const math::LbfgsOptions<double>& options, const char* name)
    {
        objective.m_Calls = 0;
        const auto result = math::MinimizeLBFGS<double>(objective, x, workspace, options);
        Check(result.m_Status == Status::InvalidInput && result.m_Evaluations == 0 && objective.m_Calls == 0, name);
    };
    math::LbfgsOptions<double> options;
    expectInvalid(std::span<double>(solution.data(), 3), options, "invalid size mismatch");
    RosenbrockObjective<double> empty;
    std::vector<double> none;
    Check(math::MinimizeLBFGS<double>(empty, std::span<double>(none), workspace).m_Status == Status::InvalidInput, "invalid empty");
    math::LbfgsOptions<double> zeroHistory;
    zeroHistory.m_History = 0;
    expectInvalid(solution, zeroHistory, "invalid history 0");
    math::LbfgsOptions<double> huge;
    huge.m_History = std::numeric_limits<std::size_t>::max();
    expectInvalid(solution, huge, "invalid history overflow");
    math::LbfgsOptions<double> negative;
    negative.m_Base.m_Tolerance = -1.0;
    expectInvalid(solution, negative, "invalid negative tolerance");
    math::LbfgsOptions<double> notFinite;
    notFinite.m_Base.m_Tolerance = std::numeric_limits<double>::quiet_NaN();
    expectInvalid(solution, notFinite, "invalid NaN tolerance");
    std::vector<double> nanStart = solution;
    nanStart[2] = std::numeric_limits<double>::quiet_NaN();
    expectInvalid(nanStart, options, "invalid NaN start");
    Check(solution == original, "invalid input leaves solution");
}

void TestFailures()
{
    math::LbfgsWorkspace<double> workspace;
    // 初期点の評価失敗。
    {
        RosenbrockObjective<double> objective;
        objective.m_Size = 4;
        objective.m_FailAt = 1;
        std::vector<double> solution{-1.2, 1.0, -1.2, 1.0};
        const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::EvaluationFailure && result.m_Evaluations == 1 && result.m_Iterations == 0,
            "evaluation failure at start");
    }
    // 初期点の非有限。
    {
        RosenbrockObjective<double> objective;
        objective.m_Size = 4;
        objective.m_FailAt = 1;
        objective.m_ReturnsNaN = true;
        std::vector<double> solution{-1.2, 1.0, -1.2, 1.0};
        const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::NonFinite && result.m_Evaluations == 1, "non-finite at start");
    }
    // 途中の評価失敗: 正常に 29 回評価した後で失敗させ、解が最後に受理した点（有限、目的値が初期値以下）であることを確認します。
    {
        RosenbrockObjective<double> reference;
        reference.m_Size = 4;
        RosenbrockObjective<double> objective = reference;
        objective.m_FailAt = 30;
        std::vector<double> solution{-1.2, 1.0, -1.2, 1.0};
        const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace);
        double value = 0.0;
        std::vector<double> gradient(4);
        reference.Evaluate(solution, value, gradient);
        Check(result.m_Status == Status::EvaluationFailure && result.m_Evaluations == 30 && result.m_Iterations > 0 &&
            value == result.m_Objective && value < 24.2 * 2, "evaluation failure keeps last accepted point");
    }
    // 直線探索中の NaN は「減少しなかった」として扱われ、刻みを縮めて続行します（既存 WolfeLineSearch と同じ）。
    {
        RosenbrockObjective<double> objective;
        objective.m_Size = 4;
        objective.m_FailAt = 3;
        objective.m_ReturnsNaN = true;
        std::vector<double> solution{-1.2, 1.0, -1.2, 1.0};
        math::LbfgsOptions<double> options;
        options.m_Base.m_Tolerance = 1e-8;
        const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace, options);
        Check(result.m_Status == Status::Converged, "NaN trial recovers");
    }
    // 反復上限。
    {
        RosenbrockObjective<double> objective;
        objective.m_Size = 4;
        std::vector<double> solution{-1.2, 1.0, -1.2, 1.0};
        math::LbfgsOptions<double> options;
        options.m_Base.m_MaxIterations = 3;
        const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace, options);
        Check(result.m_Status == Status::IterationLimit && result.m_Iterations == 3, "iteration limit");
    }
    // 直線探索の失敗（下に有界でない線形関数）。
    {
        const LinearObjective objective;
        std::vector<double> solution(4, 0.0);
        const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::LineSearchFailed && result.m_Iterations == 0, "line search failure");
        // 既存の固定次元 LBFGS も同じ入力で LineSearchFailed になることを確認します。
        auto value = [](const math::DenseVector<double, 4>& x)
        {
            return x[0] + x[1] + x[2] + x[3];
        };
        auto gradient = [](const math::DenseVector<double, 4>&)
        {
            return math::DenseVector<double, 4>{1.0, 1.0, 1.0, 1.0};
        };
        const auto fixed = math::LBFGS<8>(value, gradient, math::DenseVector<double, 4>{}, 1e-8);
        Check(fixed.m_Status == math::IterativeStatus::LineSearchFailed && fixed.m_FunctionEvaluations == result.m_Evaluations,
            "line search failure matches fixed");
    }
}

// ---- workspace ----

void TestWorkspace()
{
    RosenbrockObjective<double> objective;
    objective.m_Size = 200;
    std::vector<double> start(200);
    for (std::size_t i = 0; i < start.size(); i += 2)
    {
        start[i] = -1.2;
        start[i + 1] = 1.0;
    }
    math::LbfgsOptions<double> options;
    options.m_Base.m_Tolerance = 1e-8;
    math::LbfgsWorkspace<double> workspace;
    std::vector<double> first = start;
    g_AllocationCount = 0;
    g_IsCounting = true;
    const auto cold = math::MinimizeLBFGS<double>(objective, std::span<double>(first), workspace, options);
    g_IsCounting = false;
    const std::size_t coldAllocations = g_AllocationCount;
    std::vector<double> second = start;
    g_AllocationCount = 0;
    g_IsCounting = true;
    const auto warm = math::MinimizeLBFGS<double>(objective, std::span<double>(second), workspace, options);
    g_IsCounting = false;
    const std::size_t warmAllocations = g_AllocationCount;
    Check(warmAllocations == 0, "warm allocation 0");
    Check(first == second && cold.m_Iterations == warm.m_Iterations && cold.m_Evaluations == warm.m_Evaluations, "deterministic");
    const std::size_t expected = (2 * 8 * 200 + 2 * 8 + 4 * 200) * sizeof(double);
    Check(workspace.GetStorageBytes() >= expected, "storage bytes");
    std::printf("workspace n=200 m=8 cold alloc=%zu warm alloc=%zu storage=%zu B (2mn + 2m + 4n = %zu B)\n", coldAllocations,
        warmAllocations, workspace.GetStorageBytes(), expected);

    // 大きな n で使った workspace を小さな n に再利用しても、新しい workspace と同じ結果になること。
    RosenbrockObjective<double> small;
    small.m_Size = 8;
    std::vector<double> reused(start.begin(), start.begin() + 8);
    std::vector<double> fresh = reused;
    math::LbfgsWorkspace<double> freshWorkspace;
    g_AllocationCount = 0;
    g_IsCounting = true;
    const auto reusedResult = math::MinimizeLBFGS<double>(small, std::span<double>(reused), workspace, options);
    g_IsCounting = false;
    Check(g_AllocationCount == 0, "smaller reuse allocation 0");
    const auto freshResult = math::MinimizeLBFGS<double>(small, std::span<double>(fresh), freshWorkspace, options);
    Check(reused == fresh && reusedResult.m_Evaluations == freshResult.m_Evaluations, "smaller reuse matches fresh");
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
    CompareRosenbrock<2>();
    CompareRosenbrock<8>();
    CompareRosenbrock<32>();
    CompareCoupled<8>();
    CompareCoupled<32>();
    TestDiagonalQuadratic();
    TestRosenbrockLarge();
    TestPoisson();
    TestFloat();
    TestZeroGradientStart();
    TestInvalidInput();
    TestFailures();
    TestWorkspace();
    if (g_FailureCount != 0)
    {
        std::printf("LO02 L-BFGS: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("LO02 L-BFGS: all checks passed\n");
    return 0;
}
