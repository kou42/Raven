// Large Scale Optimization ロードマップ LO03 の検証です（line search 型 Newton-CG、LO00 Baseline §8）。
// - 判定は assert ではなく Check で行い、失敗数を終了コードで返します（Release / NDEBUG でも同じ検証が有効）。
// - 独立参照は既知解、既存の固定次元 NewtonMinimize（GradientOptimizer.h）、既存 MatrixFree CG、解析 Hessian です。
// - 事前に固定した閾値は各 Check に記載しています。
#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"
#include "Raven/Math/Numerical/Optimization/GradientOptimizer.h"
#include "Raven/Math/Numerical/Optimization/NewtonCG.h"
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

double MaxDifference(std::span<const double> left, std::span<const double> right)
{
    double difference = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        difference = std::max(difference, std::abs(left[i] - right[i]));
    }
    return difference;
}

// ---- 目的関数と Hessian 作用 ----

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

// 拡張 Rosenbrock Σ[100(x₂ᵢ − x₂ᵢ₋₁²)² + (1 − x₂ᵢ₋₁)²]（最小点 x = 1）と解析 Hessian 作用。
// m_FailHessianAt 回目の Apply で失敗（false）または NaN を返す注入を持ちます。
struct Rosenbrock
{
    std::size_t m_Size = 0;
    std::size_t m_FailHessianAt = 0;
    bool m_HessianReturnsNaN = false;
    mutable std::size_t m_HessianCalls = 0;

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
        ++m_HessianCalls;
        if (m_FailHessianAt != 0 && m_HessianCalls == m_FailHessianAt)
        {
            if (m_HessianReturnsNaN == false)
            {
                return false;
            }
            std::fill(product.begin(), product.end(), std::numeric_limits<double>::quiet_NaN());
            return true;
        }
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

// 非凸関数 f = ½x₀² − ½x₁² + ¼x₁⁴。停留点は (0, 0)（鞍点）と (0, ±1)（最小点、f = −¼）。
// Hessian は diag(1, 3x₁² − 1) で、|x₁| < 1/√3 では負曲率を持ちます。
struct SaddleProblem
{
    std::size_t GetSize() const
    {
        return 2;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        const double square = x[1] * x[1];
        value = 0.5 * x[0] * x[0] - 0.5 * square + 0.25 * square * square;
        gradient[0] = x[0];
        gradient[1] = -x[1] + square * x[1];
        return true;
    }

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        product[0] = direction[0];
        product[1] = (3.0 * x[1] * x[1] - 1.0) * direction[1];
        return true;
    }
};

// 結合のある強凸問題 ½xᵀAx − bᵀx + ¼Σxᵢ⁴（A = BᵀB / N + I、固定 seed）。LO02 のテストと同じ構成です。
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

    std::size_t GetSize() const
    {
        return N;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        value = 0.0;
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
        return true;
    }

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        for (std::size_t i = 0; i < N; ++i)
        {
            double sum = 0.0;
            for (std::size_t j = 0; j < N; ++j)
            {
                sum += m_Matrix[i][j] * direction[j];
            }
            product[i] = sum + 3.0 * x[i] * x[i] * direction[i];
        }
        return true;
    }
};

// 3D Poisson（7 点、Dirichlet、CSR）の二次エネルギー ½xᵀAx − bᵀx。Hessian 作用は A·v です。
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

struct PoissonProblem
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

    bool Apply(std::span<const double>, std::span<const double> direction, std::span<double> product) const
    {
        return m_pMatrix->Apply(direction, product);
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

double ErrorFromOne(std::span<const double> x)
{
    double error = 0.0;
    for (const double value : x)
    {
        error = std::max(error, std::abs(value - 1.0));
    }
    return error;
}

// ---- 既知解・参照 ----

void TestIntegrationQuadratic()
{
    DiagonalQuadratic<double> problem(2, 2);
    problem.m_Diagonal = {2, 8};
    problem.m_Center = {0, 0};
    std::vector<double> solution{4, -3};
    Raven::math::NewtonCgWorkspace<double> workspace;
    Raven::math::NewtonCgOptions<double> options;
    options.m_Base.m_Tolerance = 1e-10;
    const auto result = Raven::math::MinimizeNewtonCG<double>(
        problem, problem, std::span<double>(solution), workspace, options);
    std::vector<double> gradient(2);
    double value = 0;
    Check(problem.Evaluate(solution, value, gradient) && result.m_Status == Status::Converged &&
        value <= 1e-10 && std::max(std::abs(gradient[0]), std::abs(gradient[1])) <= 1e-6,
        "EI301 quadratic value and gradient");
}
void TestQuadraticOneIteration()
{
    // 強制項の上限を 1e−12 にすると、内側 CG は distinct = 3 個の固有値に対して 3 反復でほぼ厳密に解き、外側は 1 反復で終わります。
    const DiagonalQuadratic<double> problem(1000, 3);
    std::vector<double> solution(1000, 0.0);
    math::NewtonCgWorkspace<double> workspace;
    math::NewtonCgOptions<double> options;
    options.m_Base.m_Tolerance = 1e-10;
    options.m_MaxForcing = 1e-12;
    const auto result = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(solution), workspace, options);
    const double error = MaxDifference(solution, problem.m_Center);
    Check(result.m_Status == Status::Converged && result.m_Iterations == 1 && error <= 1e-10, "quadratic one Newton iteration");
    std::printf("diagonal quadratic n=1000 (3 distinct) max forcing 1e-12: iter=%zu evals=%zu Hv=%zu error=%.3e\n",
        result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, error);
}

void TestRosenbrock()
{
    for (const double maxForcing : {0.5, 1e-6})
    {
        Rosenbrock problem;
        problem.m_Size = 1000;
        std::vector<double> solution = RosenbrockStart(1000);
        math::NewtonCgWorkspace<double> workspace;
        math::NewtonCgOptions<double> options;
        options.m_Base.m_Tolerance = 1e-8;
        options.m_MaxForcing = maxForcing;
        const auto result = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(solution), workspace, options);
        const double error = ErrorFromOne(solution);
        Check(result.m_Status == Status::Converged && error <= 1e-6, "Rosenbrock n=1000 known solution");
        std::printf("Rosenbrock n=1000 max forcing %.0e: iter=%zu evals=%zu Hv=%zu negative curvature=%zu error=%.3e\n", maxForcing,
            result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, result.m_NegativeCurvatureSteps, error);
    }
}

// 固定次元 NewtonMinimize（修正 Cholesky + Armijo）と同じ問題で最終値を比べます。アルゴリズムが異なるため反復列は比べません。
template<std::size_t N>
void CompareFixedNewton()
{
    const CoupledProblem<N> problem;
    auto value = [&](const math::DenseVector<double, N>& x)
    {
        std::array<double, N> gradient{};
        double result = 0.0;
        problem.Evaluate(std::span<const double>(x), result, std::span<double>(gradient));
        return result;
    };
    auto gradient = [&](const math::DenseVector<double, N>& x)
    {
        std::array<double, N> result{};
        double unused = 0.0;
        problem.Evaluate(std::span<const double>(x), unused, std::span<double>(result));
        return result;
    };
    auto hessian = [&](const math::DenseVector<double, N>& x)
    {
        math::DenseMatrix<double, N> matrix{};
        for (std::size_t i = 0; i < N; ++i)
        {
            for (std::size_t j = 0; j < N; ++j)
            {
                matrix[i][j] = problem.m_Matrix[i][j] + (i == j ? 3.0 * x[i] * x[i] : 0.0);
            }
        }
        return matrix;
    };
    math::DenseVector<double, N> start{};
    start.fill(2.0);
    const auto fixed = math::NewtonMinimize(value, gradient, hessian, start, 1e-10);
    std::vector<double> solution(start.begin(), start.end());
    math::NewtonCgWorkspace<double> workspace;
    math::NewtonCgOptions<double> options;
    options.m_Base.m_Tolerance = 1e-10;
    const auto result = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(solution), workspace, options);
    const double difference = MaxDifference(solution, std::span<const double>(fixed.m_Value));
    // 強凸なので最小点は一意です。‖∇f‖ <= 1e−10 と最小固有値 >= 1 から、両者の差は 2e−10 以下です。
    Check(fixed.m_Status == math::IterativeStatus::Converged && result.m_Status == Status::Converged && difference <= 2e-10,
        "Newton-CG matches fixed NewtonMinimize");
    std::printf("coupled N=%zu: fixed NewtonMinimize iter=%zu f=%zu | Newton-CG iter=%zu evals=%zu Hv=%zu | max|dx|=%.3e\n", N,
        fixed.m_Iterations, fixed.m_FunctionEvaluations, result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, difference);
}

// 前進モード AD（AutoHessianVectorProduct、固定次元）を Hessian 作用に使う例です。解析 Hessian と同じ解に収束することを確認します。
struct RosenbrockAutoHessian
{
    static constexpr std::size_t Size = 8;

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        std::array<double, Size> point{};
        std::array<double, Size> vector{};
        std::copy(x.begin(), x.end(), point.begin());
        std::copy(direction.begin(), direction.end(), vector.begin());
        auto objective = [](const auto& input)
        {
            using TValue = typename std::remove_cvref_t<decltype(input)>::value_type;
            TValue sum = TValue(0.0);
            for (std::size_t i = 0; i + 1 < input.size(); i += 2)
            {
                const TValue a = input[i + 1] - input[i] * input[i];
                const TValue b = 1.0 - input[i];
                sum = sum + 100.0 * a * a + b * b;
            }
            return sum;
        };
        const auto result = math::AutoHessianVectorProduct(objective, point, vector);
        std::copy(result.begin(), result.end(), product.begin());
        return true;
    }
};

void TestAutoDifferentiationHessian()
{
    Rosenbrock problem;
    problem.m_Size = RosenbrockAutoHessian::Size;
    std::vector<double> analytic = RosenbrockStart(problem.m_Size);
    std::vector<double> automatic = analytic;
    math::NewtonCgWorkspace<double> workspace;
    math::NewtonCgOptions<double> options;
    options.m_Base.m_Tolerance = 1e-8;
    const auto analyticResult = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(analytic), workspace, options);
    const RosenbrockAutoHessian hessian;
    const auto automaticResult = math::MinimizeNewtonCG<double>(problem, hessian, std::span<double>(automatic), workspace, options);
    Check(analyticResult.m_Status == Status::Converged && automaticResult.m_Status == Status::Converged &&
        ErrorFromOne(automatic) <= 1e-6, "AutoHessianVectorProduct as Hessian product");
    std::printf("Rosenbrock N=8: analytic Hv iter=%zu Hv=%zu | AutoHessianVectorProduct iter=%zu Hv=%zu | max|dx|=%.3e\n",
        analyticResult.m_Iterations, analyticResult.m_HessianProducts, automaticResult.m_Iterations, automaticResult.m_HessianProducts,
        MaxDifference(analytic, automatic));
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
    const PoissonProblem problem{&matrix, rhs};
    std::vector<double> cgSolution(size, 0.0);
    math::IterativeSolveOptions<double> cgOptions;
    cgOptions.m_Tolerance = 1e-10;
    const auto cg = math::SolveMatrixFreeCG<double>(matrix, rhs, cgSolution, cgOptions);
    std::size_t tightIterations = 0;
    std::size_t defaultIterations = 0;
    for (const double maxForcing : {0.5, 1e-12})
    {
        std::vector<double> solution(size, 0.0);
        math::NewtonCgWorkspace<double> workspace;
        math::NewtonCgOptions<double> options;
        options.m_Base.m_Tolerance = 1e-5;
        options.m_Base.m_MaxIterations = 5000;
        options.m_MaxForcing = maxForcing;
        const auto result = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(solution), workspace, options);
        double squared = 0.0;
        for (std::size_t i = 0; i < size; ++i)
        {
            squared += (solution[i] - exact[i]) * (solution[i] - exact[i]);
        }
        const double error = std::sqrt(squared);
        // λmin = 3·(2 − 2cos(π/17)) ≈ 0.1022 から ‖x − x*‖₂ <= ‖∇f‖₂ / 0.1022 です。
        Check(result.m_Status == Status::Converged && error <= result.m_GradientNorm / 0.1022, "Poisson n=4096 known solution");
        if (maxForcing == 0.5)
        {
            defaultIterations = result.m_Iterations;
        }
        else
        {
            tightIterations = result.m_Iterations;
        }
        std::printf("Poisson n=%zu max forcing %.0e: iter=%zu evals=%zu Hv=%zu |grad|=%.3e ||x-x*||=%.3e | CG iter=%zu (tolerance 1e-10 relative)\n",
            size, maxForcing, result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, result.m_GradientNorm, error, cg.m_Iterations);
    }
    // 二次関数では内側 CG をほぼ厳密に解くと外側 1 反復で終わり、既定の強制項では外側反復が増えます。
    Check(tightIterations == 1 && defaultIterations > tightIterations, "forcing term changes outer iterations");
}

void TestNegativeCurvature()
{
    const SaddleProblem problem;
    math::NewtonCgOptions<double> options;
    options.m_Base.m_Tolerance = 1e-10;
    math::NewtonCgWorkspace<double> workspace;
    // (0, 0.5): ∇f = (0, −0.375)、∂²f/∂x₁² = −0.25 なので、内側 CG の 1 反復目で負曲率になり −∇f を使います。
    // (1, 1e−3): 既定の強制項では 1 回目の外側反復は内側 CG 1 反復（正曲率）で打ち切られ、以降は x₁ 方向だけが残って 1 反復目で負曲率になります。
    for (const std::array<double, 2> start : {std::array<double, 2>{0.0, 0.5}, std::array<double, 2>{1.0, 1e-3}})
    {
        std::vector<double> solution(start.begin(), start.end());
        const auto result = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(solution), workspace, options);
        const bool isMinimum = std::abs(solution[0]) <= 1e-10 && std::abs(std::abs(solution[1]) - 1.0) <= 1e-10 &&
            std::abs(result.m_Objective + 0.25) <= 1e-14;
        Check(result.m_Status == Status::Converged && isMinimum && result.m_NegativeCurvatureSteps >= 1, "negative curvature reaches minimum");
        std::printf("saddle start (%g, %g): iter=%zu evals=%zu Hv=%zu negative curvature=%zu x=(%.3e, %.15f) f=%.17g\n", start[0], start[1],
            result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, result.m_NegativeCurvatureSteps, solution[0], solution[1],
            result.m_Objective);
    }
    // 内側 CG の 2 反復目で負曲率になる経路: (1, 1e−3) で強制項を 1e−12 にすると、1 反復目（方向 ≈ −x₀ 方向、曲率 1 − 1e−6 > 0）の後も
    // CG が続き、2 反復目の方向（≈ x₁ 方向）で曲率が負になります。このとき p は 1 反復目の z です。
    {
        std::vector<double> solution{1.0, 1e-3};
        math::NewtonCgOptions<double> tight;
        tight.m_MaxForcing = 1e-12;
        tight.m_Base.m_MaxIterations = 1;
        const auto result = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(solution), workspace, tight);
        // 内側 1 反復目の z は α·(−∇f)、α = ‖∇f‖² / (∇fᵀH∇f) ≈ 1 + 2e−6 です。負曲率で −∇f に戻した場合は x₀ がちょうど 0 になるため、
        // x₀ = 1 − α（≈ −2e−6）であることで z を使ったことを確認します（Armijo は刻み 1 を受理する前提で、x₁ も同じ式で照合します）。
        const double g0 = 1.0;
        const double g1 = -1e-3 + 1e-9;
        const double alpha = (g0 * g0 + g1 * g1) / (g0 * g0 + (3e-6 - 1.0) * g1 * g1);
        Check(result.m_Status == Status::IterationLimit && result.m_HessianProducts == 2 && result.m_NegativeCurvatureSteps == 1 &&
            std::abs(solution[0] - (1.0 - alpha)) <= 1e-15 && std::abs(solution[1] - (1e-3 - alpha * g1)) <= 1e-15,
            "negative curvature at second inner iteration uses z");
        std::printf("saddle start (1, 0.001) max forcing 1e-12, 1 iteration: Hv=%zu negative curvature=%zu x=(%.3e, %.9e)\n",
            result.m_HessianProducts, result.m_NegativeCurvatureSteps, solution[0], solution[1]);
    }
    // 鞍点そのものは勾配 0 の停留点なので、0 反復で Converged になります（1 次の停留条件。契約どおり）。
    std::vector<double> saddle{0.0, 0.0};
    const auto atSaddle = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(saddle), workspace, options);
    Check(atSaddle.m_Status == Status::Converged && atSaddle.m_Iterations == 0 && atSaddle.m_HessianProducts == 0, "saddle is stationary");
}

void TestFloat()
{
    const DiagonalQuadratic<float> problem(100, 5);
    std::vector<float> solution(100, 0.0f);
    math::NewtonCgWorkspace<float> workspace;
    math::NewtonCgOptions<float> options;
    options.m_Base.m_Tolerance = 1e-4f;
    const auto result = math::MinimizeNewtonCG<float>(problem, problem, std::span<float>(solution), workspace, options);
    float error = 0.0f;
    for (std::size_t i = 0; i < solution.size(); ++i)
    {
        error = std::max(error, std::abs(solution[i] - problem.m_Center[i]));
    }
    Check(result.m_Status == Status::Converged && error <= 1e-4f, "float quadratic");
    std::printf("float diagonal quadratic n=100: iter=%zu Hv=%zu error=%.3e\n", result.m_Iterations, result.m_HessianProducts, error);
}

// ---- 境界・失敗 ----

// 2 回目以降の Evaluate で NaN を返す目的関数です。Armijo の全試行が「減少しなかった」となり LineSearchFailed になります。
struct NaNAfterStart
{
    mutable std::size_t m_Calls = 0;

    std::size_t GetSize() const
    {
        return 2;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        ++m_Calls;
        if (m_Calls > 1)
        {
            value = std::numeric_limits<double>::quiet_NaN();
            std::fill(gradient.begin(), gradient.end(), std::numeric_limits<double>::quiet_NaN());
            return true;
        }
        value = 0.5 * (x[0] * x[0] + x[1] * x[1]);
        gradient[0] = x[0];
        gradient[1] = x[1];
        return true;
    }

    bool Apply(std::span<const double>, std::span<const double> direction, std::span<double> product) const
    {
        std::copy(direction.begin(), direction.end(), product.begin());
        return true;
    }
};

void TestFailures()
{
    math::NewtonCgWorkspace<double> workspace;
    // InvalidInput。
    {
        Rosenbrock problem;
        problem.m_Size = 4;
        std::vector<double> solution = RosenbrockStart(4);
        const std::vector<double> original = solution;
        auto expectInvalid = [&](std::span<double> x, const math::NewtonCgOptions<double>& options, const char* name)
        {
            const auto result = math::MinimizeNewtonCG<double>(problem, problem, x, workspace, options);
            Check(result.m_Status == Status::InvalidInput && result.m_Evaluations == 0 && result.m_HessianProducts == 0, name);
        };
        math::NewtonCgOptions<double> options;
        expectInvalid(std::span<double>(solution.data(), 3), options, "invalid size mismatch");
        math::NewtonCgOptions<double> negative;
        negative.m_Base.m_Tolerance = -1.0;
        expectInvalid(solution, negative, "invalid negative tolerance");
        math::NewtonCgOptions<double> forcingOne;
        forcingOne.m_MaxForcing = 1.0;
        expectInvalid(solution, forcingOne, "invalid forcing 1");
        math::NewtonCgOptions<double> forcingNegative;
        forcingNegative.m_MaxForcing = -0.1;
        expectInvalid(solution, forcingNegative, "invalid forcing negative");
        math::NewtonCgOptions<double> forcingNaN;
        forcingNaN.m_MaxForcing = std::numeric_limits<double>::quiet_NaN();
        expectInvalid(solution, forcingNaN, "invalid forcing NaN");
        std::vector<double> nanStart = solution;
        nanStart[0] = std::numeric_limits<double>::quiet_NaN();
        expectInvalid(nanStart, options, "invalid NaN start");
        Rosenbrock empty;
        std::vector<double> none;
        Check(math::MinimizeNewtonCG<double>(empty, empty, std::span<double>(none), workspace).m_Status == Status::InvalidInput, "invalid empty");
        Check(solution == original, "invalid input leaves solution");
    }
    // Hessian 作用の失敗・NaN の注入（5 回目）。解は最後に受理した点（目的値が初期値以下）です。
    for (const bool returnsNaN : {false, true})
    {
        Rosenbrock problem;
        problem.m_Size = 4;
        problem.m_FailHessianAt = 5;
        problem.m_HessianReturnsNaN = returnsNaN;
        std::vector<double> solution = RosenbrockStart(4);
        const auto result = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(solution), workspace);
        double value = 0.0;
        std::vector<double> gradient(4);
        problem.Evaluate(solution, value, gradient);
        const Status expected = returnsNaN ? Status::NonFinite : Status::EvaluationFailure;
        Check(result.m_Status == expected && result.m_HessianProducts == 5 && value == result.m_Objective && value <= 48.4,
            returnsNaN ? "Hessian NaN injection" : "Hessian failure injection");
    }
    // 直線探索の失敗。
    {
        const NaNAfterStart problem;
        std::vector<double> solution{1.0, 2.0};
        const auto result = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(solution), workspace);
        Check(result.m_Status == Status::LineSearchFailed && result.m_Evaluations == 61 && solution[0] == 1.0 && solution[1] == 2.0,
            "line search failure");
    }
    // 反復上限。
    {
        Rosenbrock problem;
        problem.m_Size = 4;
        std::vector<double> solution = RosenbrockStart(4);
        math::NewtonCgOptions<double> options;
        options.m_Base.m_MaxIterations = 2;
        const auto result = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(solution), workspace, options);
        Check(result.m_Status == Status::IterationLimit && result.m_Iterations == 2, "iteration limit");
    }
}

void TestWorkspace()
{
    Rosenbrock problem;
    problem.m_Size = 200;
    const std::vector<double> start = RosenbrockStart(200);
    math::NewtonCgOptions<double> options;
    options.m_Base.m_Tolerance = 1e-8;
    math::NewtonCgWorkspace<double> workspace;
    std::vector<double> first = start;
    g_AllocationCount = 0;
    g_IsCounting = true;
    const auto cold = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(first), workspace, options);
    g_IsCounting = false;
    const std::size_t coldAllocations = g_AllocationCount;
    std::vector<double> second = start;
    g_AllocationCount = 0;
    g_IsCounting = true;
    const auto warm = math::MinimizeNewtonCG<double>(problem, problem, std::span<double>(second), workspace, options);
    g_IsCounting = false;
    Check(g_AllocationCount == 0, "warm allocation 0");
    Check(first == second && cold.m_Iterations == warm.m_Iterations && cold.m_HessianProducts == warm.m_HessianProducts, "deterministic");
    Check(workspace.GetStorageBytes() >= 7 * 200 * sizeof(double), "storage bytes");
    std::printf("workspace n=200: cold alloc=%zu warm alloc=0 storage=%zu B (7n = %zu B)\n", coldAllocations, workspace.GetStorageBytes(),
        7 * 200 * sizeof(double));
    Rosenbrock small;
    small.m_Size = 8;
    std::vector<double> reused = RosenbrockStart(8);
    std::vector<double> fresh = reused;
    math::NewtonCgWorkspace<double> freshWorkspace;
    g_AllocationCount = 0;
    g_IsCounting = true;
    const auto reusedResult = math::MinimizeNewtonCG<double>(small, small, std::span<double>(reused), workspace, options);
    g_IsCounting = false;
    Check(g_AllocationCount == 0, "smaller reuse allocation 0");
    const auto freshResult = math::MinimizeNewtonCG<double>(small, small, std::span<double>(fresh), freshWorkspace, options);
    Check(reused == fresh && reusedResult.m_HessianProducts == freshResult.m_HessianProducts, "smaller reuse matches fresh");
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
    TestIntegrationQuadratic();
    TestQuadraticOneIteration();
    TestRosenbrock();
    CompareFixedNewton<8>();
    CompareFixedNewton<32>();
    TestAutoDifferentiationHessian();
    TestPoisson();
    TestNegativeCurvature();
    TestFloat();
    TestFailures();
    TestWorkspace();
    if (g_FailureCount != 0)
    {
        std::printf("LO03 Newton-CG: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("LO03 Newton-CG: all checks passed\n");
    return 0;
}
