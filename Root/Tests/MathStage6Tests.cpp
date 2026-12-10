#include "Raven/Math/Numerical/Nonlinear/NewtonSystem.h"
#include "Raven/Math/Numerical/Nonlinear/Constraint.h"
#include "Raven/Math/Numerical/Nonlinear/NonlinearLeastSquares.h"
#include "Raven/Math/Numerical/Optimization/LineSearch.h"
#include "Raven/Math/Numerical/Optimization/ScalarMinimization.h"
#include "Raven/Math/Numerical/Optimization/GradientOptimizer.h"
#include "Raven/Math/Numerical/Optimization/LeastSquaresOptimizer.h"
#include "Raven/Math/Numerical/Optimization/NelderMead.h"
#include "Raven/Math/Numerical/ODE/ExplicitODE.h"
#include "Raven/Math/Numerical/ODE/SymplecticIntegrator.h"
#include "Raven/Math/Numerical/ODE/AdaptiveODE.h"
#include "Raven/Math/Numerical/ODE/ImplicitODE.h"
#include <cstdio>
using namespace Raven::math;

namespace
{
int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::fprintf(stderr, "MathStage6 failed: %s\n", name);
        ++g_FailureCount;
    }
}

bool Near(double actual, double expected, double tolerance)
{
    return std::abs(actual - expected) <= tolerance;
}

template<std::size_t N>
bool NearVector(const DenseVector<double, N>& a, const DenseVector<double, N>& b, double tolerance)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        if (Near(a[i], b[i], tolerance) == false)
        {
            return false;
        }
    }
    return true;
}

using Vec1 = DenseVector<double, 1>;
using Vec2 = DenseVector<double, 2>;
using Vec3 = DenseVector<double, 3>;

// Rosenbrock 関数 f = (1-x)² + 100(y-x²)²。最小点 (1,1)、最小値 0。曲がった細い谷を持つ最適化の標準問題です。
double Rosenbrock(const Vec2& x)
{
    const double a = 1 - x[0];
    const double b = x[1] - x[0] * x[0];
    return a * a + 100 * b * b;
}

Vec2 RosenbrockGradient(const Vec2& x)
{
    const double b = x[1] - x[0] * x[0];
    return Vec2{-2 * (1 - x[0]) - 400 * x[0] * b, 200 * b};
}

DenseMatrix<double, 2> RosenbrockHessian(const Vec2& x)
{
    return DenseMatrix<double, 2>{{{2 - 400 * (x[1] - 3 * x[0] * x[0]), -400 * x[0]}, {-400 * x[0], 200}}};
}

// ===== Phase 28: 非線形方程式・拘束条件 =====
void TestNewtonSystem()
{
    // 円 x²+y²=4 と直線 x=y の交点 (√2, √2)。
    auto f = [](const Vec2& x)
    {
        return Vec2{x[0] * x[0] + x[1] * x[1] - 4, x[0] - x[1]};
    };
    auto jacobian = [](const Vec2& x)
    {
        return DenseMatrix<double, 2>{{{2 * x[0], 2 * x[1]}, {1, -1}}};
    };
    const double root = std::sqrt(2.0);
    const NonlinearSolveResult<double, 2> analytic = NewtonSystemSolve(f, jacobian, Vec2{1, 0.5}, 1e-12);
    Check(analytic.m_Status == IterativeStatus::Converged, "Newton system converges");
    Check(NearVector(analytic.m_Value, Vec2{root, root}, 1e-12), "Newton system root");
    Check(analytic.m_ResidualNorm <= 1e-12, "Newton system residual");
    Check(analytic.m_Iterations <= 8, "Newton system quadratic convergence (few iterations)");
    const NonlinearSolveResult<double, 2> numerical = NewtonSystemSolveNumerical(f, Vec2{1, 0.5}, 1e-6, 1e-11);
    Check(numerical.m_Status == IterativeStatus::Converged, "numerical Jacobian Newton converges");
    Check(NearVector(numerical.m_Value, Vec2{root, root}, 1e-10), "numerical Jacobian Newton root");
    Check(numerical.m_Evaluations > analytic.m_Evaluations, "numerical Jacobian counts extra evaluations");

    // 特異 Jacobian: F = (x², y) の x=0 では J = [[0,0],[0,1]]。
    auto singular = [](const Vec2& x)
    {
        return Vec2{x[0] * x[0] + 1, x[1]};
    };
    auto singularJacobian = [](const Vec2& x)
    {
        return DenseMatrix<double, 2>{{{2 * x[0], 0}, {0, 1}}};
    };
    const NonlinearSolveResult<double, 2> failed = NewtonSystemSolve(singular, singularJacobian, Vec2{0, 1}, 1e-12);
    Check(failed.m_Status == IterativeStatus::SingularMatrix, "singular Jacobian is reported");

    // 実根を持たない x²+1=0 は最大反復数で打ち切られます。
    auto noRoot = [](const Vec1& x)
    {
        return Vec1{x[0] * x[0] + 1};
    };
    auto noRootJacobian = [](const Vec1& x)
    {
        return DenseMatrix<double, 1>{{{2 * x[0]}}};
    };
    const NonlinearSolveResult<double, 1> stalled = NewtonSystemSolve(noRoot, noRootJacobian, Vec1{3}, 1e-12, 20);
    Check(stalled.m_Status == IterativeStatus::MaxIterations || stalled.m_Status == IterativeStatus::SingularMatrix, "no real root does not converge");
    Check(stalled.m_ResidualNorm >= 1, "no real root residual stays >= 1");

    Check(NewtonSystemSolve(f, jacobian, Vec2{1, 0.5}, -1.0).m_Status == IterativeStatus::InvalidArgument, "negative tolerance is invalid");
    Check(NewtonSystemSolveNumerical(f, Vec2{1, 0.5}, 0.0, 1e-10).m_Status == IterativeStatus::InvalidArgument, "zero Jacobian step is invalid");
}

void TestConstraints()
{
    // 単位球面 |x|² = 1 への射影。点 (2,1,0) の最近点は (2,1,0)/√5。
    auto sphere = [](const Vec3& x)
    {
        return DenseVector<double, 1>{x[0] * x[0] + x[1] * x[1] + x[2] * x[2] - 1};
    };
    auto sphereJacobian = [](const Vec3& x)
    {
        return DenseMatrixRect<double, 1, 3>{{{2 * x[0], 2 * x[1], 2 * x[2]}}};
    };
    const ConstraintProjectionResult<double, 3> projected = ProjectOntoConstraints<1>(sphere, sphereJacobian, Vec3{2, 1, 0}, 1e-13);
    Check(projected.m_Status == IterativeStatus::Converged, "sphere projection converges");
    Check(projected.m_ConstraintViolation <= 1e-13, "sphere projection violation");
    const double norm = std::sqrt(5.0);
    Check(NearVector(projected.m_Value, Vec3{2 / norm, 1 / norm, 0}, 1e-12), "sphere projection keeps direction");

    // 2つの平面 x+y+z=1 と 2x+2y+2z=2 は線形従属で、J·Jᵀ が特異になります。
    auto dependent = [](const Vec3& x)
    {
        return DenseVector<double, 2>{x[0] + x[1] + x[2] - 1, 2 * x[0] + 2 * x[1] + 2 * x[2] - 2};
    };
    auto dependentJacobian = [](const Vec3&)
    {
        return DenseMatrixRect<double, 2, 3>{{{1, 1, 1}, {2, 2, 2}}};
    };
    Check(ProjectOntoConstraints<2>(dependent, dependentJacobian, Vec3{0, 0, 0}, 1e-12).m_Status == IterativeStatus::SingularMatrix, "dependent constraints are singular");

    // 線形拘束への射影は1反復で厳密です。平面 x+y+z=1 への原点の射影は (1/3,1/3,1/3)。
    auto plane = [](const Vec3& x)
    {
        return DenseVector<double, 1>{x[0] + x[1] + x[2] - 1};
    };
    auto planeJacobian = [](const Vec3&)
    {
        return DenseMatrixRect<double, 1, 3>{{{1, 1, 1}}};
    };
    const ConstraintProjectionResult<double, 3> planeResult = ProjectOntoConstraints<1>(plane, planeJacobian, Vec3{0, 0, 0}, 1e-14);
    Check(planeResult.m_Iterations == 1 && NearVector(planeResult.m_Value, Vec3{1.0 / 3, 1.0 / 3, 1.0 / 3}, 1e-15), "linear projection in one step");
}

void TestKKT()
{
    // min ½(x²+y²) s.t. x + y = 1 → x = y = 1/2、λ = -1/2（∇f + Aᵀλ = 0 より x + λ = 0）。
    const DenseMatrix<double, 2> hessian = DenseIdentity<double, 2>();
    const Vec2 gradient{0, 0};
    const DenseMatrixRect<double, 1, 2> constraintMatrix{{{1, 1}}};
    const DenseVector<double, 1> constraintValue{1};
    const DenseMatrix<double, 3> kkt = BuildKKTMatrix(hessian, constraintMatrix);
    Check(kkt[0][2] == 1 && kkt[2][0] == 1 && kkt[2][2] == 0, "KKT matrix layout [H Aᵀ; A 0]");
    const std::optional<KKTSolution<double, 2, 1>> solution = SolveKKTSystem(hessian, gradient, constraintMatrix, constraintValue);
    Check(solution.has_value() == true, "KKT solve succeeds");
    if (solution.has_value() == true)
    {
        Check(NearVector(solution->m_Solution, Vec2{0.5, 0.5}, 1e-15), "KKT primal solution");
        Check(Near(solution->m_Multipliers[0], -0.5, 1e-15), "KKT multiplier sign convention");
    }
    // 拘束行列が零行列なら KKT 行列は特異です。
    const DenseMatrixRect<double, 1, 2> zeroConstraint{};
    Check(SolveKKTSystem(hessian, gradient, zeroConstraint, constraintValue).has_value() == false, "singular KKT is nullopt");
}

void TestLagrangeMultiplier()
{
    // min x + y s.t. x² + y² = 2 → (-1,-1)、λ = 1/2（1 + 2λx = 0）。
    auto gradient = [](const Vec2&)
    {
        return Vec2{1, 1};
    };
    auto lagrangianHessian = [](const Vec2&, const DenseVector<double, 1>& multipliers)
    {
        return DenseMatrix<double, 2>{{{2 * multipliers[0], 0}, {0, 2 * multipliers[0]}}};
    };
    auto constraint = [](const Vec2& x)
    {
        return DenseVector<double, 1>{x[0] * x[0] + x[1] * x[1] - 2};
    };
    auto constraintJacobian = [](const Vec2& x)
    {
        return DenseMatrixRect<double, 1, 2>{{{2 * x[0], 2 * x[1]}}};
    };
    const LagrangeMultiplierResult<double, 2, 1> result = SolveLagrangeMultiplier<1>(gradient, lagrangianHessian, constraint, constraintJacobian, Vec2{-1.2, -0.8}, 1e-12);
    Check(result.m_Status == IterativeStatus::Converged, "Lagrange multiplier converges");
    Check(NearVector(result.m_Value, Vec2{-1, -1}, 1e-12), "Lagrange multiplier solution");
    Check(Near(result.m_Multipliers[0], 0.5, 1e-12), "Lagrange multiplier value");
    Check(result.m_ConstraintViolation <= 1e-12 && result.m_StationarityNorm <= 1e-12, "Lagrange KKT residuals");
}

void TestNonlinearLeastSquares()
{
    // y = a·exp(b·t) の厳密データ（a=2, b=-0.5）から係数を推定します。
    constexpr std::size_t SampleCount = 8;
    std::array<double, SampleCount> times{};
    std::array<double, SampleCount> values{};
    for (std::size_t i = 0; i < SampleCount; ++i)
    {
        times[i] = 0.5 * double(i);
        values[i] = 2 * std::exp(-0.5 * times[i]);
    }
    auto residual = [&](const Vec2& p)
    {
        DenseVector<double, SampleCount> r{};
        for (std::size_t i = 0; i < SampleCount; ++i)
        {
            r[i] = p[0] * std::exp(p[1] * times[i]) - values[i];
        }
        return r;
    };
    const NonlinearLeastSquaresResult<double, 2> fit = SolveNonlinearLeastSquares(residual, Vec2{1, 0}, 1e-7, 1e-12);
    Check(fit.m_Status == IterativeStatus::Converged, "nonlinear least squares converges");
    Check(NearVector(fit.m_Value, Vec2{2, -0.5}, 1e-8), "nonlinear least squares parameters");
    Check(fit.m_ResidualNorm <= 1e-8, "nonlinear least squares zero residual");
}

// ===== Phase 27: 数値最適化 =====
void TestLineSearch()
{
    const Vec2 x{-1.2, 1};
    const double value = Rosenbrock(x);
    const Vec2 gradient = RosenbrockGradient(x);
    const Vec2 direction{-gradient[0], -gradient[1]};
    const LineSearchResult<double, 2> armijo = ArmijoLineSearch(Rosenbrock, x, value, gradient, direction);
    Check(armijo.m_Succeeded == true, "Armijo succeeds on descent direction");
    Check(armijo.m_Value <= value + 1e-4 * armijo.m_Step * DenseDot(gradient, direction), "Armijo sufficient decrease holds");
    const LineSearchResult<double, 2> ascent = ArmijoLineSearch(Rosenbrock, x, value, gradient, gradient);
    Check(ascent.m_Succeeded == false && ascent.m_FunctionEvaluations == 0, "Armijo rejects ascent direction");

    const LineSearchResult<double, 2> wolfe = WolfeLineSearch(Rosenbrock, RosenbrockGradient, x, value, gradient, direction);
    Check(wolfe.m_Succeeded == true, "Wolfe succeeds");
    const double slope = DenseDot(gradient, direction);
    Check(wolfe.m_Value <= value + 1e-4 * wolfe.m_Step * slope, "Wolfe sufficient decrease");
    Check(std::abs(DenseDot(wolfe.m_Gradient, direction)) <= 0.9 * std::abs(slope), "Wolfe curvature condition");
    Check(WolfeLineSearch(Rosenbrock, RosenbrockGradient, x, value, gradient, direction, 1.0, 0.5, 0.4).m_Succeeded == false, "Wolfe rejects c1 >= c2");
}

void TestScalarMinimization()
{
    auto parabola = [](double x)
    {
        return (x - 2) * (x - 2) + 1;
    };
    const ScalarMinimumResult<double> golden = GoldenSectionMinimize(parabola, 0.0, 5.0, 1e-8);
    Check(golden.m_Status == IterativeStatus::Converged, "golden section converges");
    // 二次関数の最小値付近では f が平坦なため、位置の精度は区間幅（許容誤差）程度です。
    Check(Near(golden.m_Position, 2, 1e-8), "golden section position");
    Check(Near(golden.m_Value, 1, 1e-15), "golden section value");

    auto cosine = [](double x)
    {
        return std::cos(x);
    };
    auto identity = [](double x)
    {
        return x;
    };
    const ScalarMinimumResult<double> brent = BrentMinimize(cosine, 2.0, 4.0, 1e-10);
    Check(brent.m_Status == IterativeStatus::Converged, "Brent minimization converges");
    Check(Near(brent.m_Position, 3.14159265358979323846, 1e-8), "Brent minimization finds pi");
    // 放物線補間により、黄金分割より少ない評価で収束します。
    const ScalarMinimumResult<double> goldenCos = GoldenSectionMinimize(cosine, 2.0, 4.0, 1e-10);
    Check(brent.m_Evaluations < goldenCos.m_Evaluations, "Brent uses fewer evaluations than golden section");
    // 区間の入れ替えと単調関数（区間端が最小）。
    const ScalarMinimumResult<double> reversed = BrentMinimize(identity, 1.0, 0.0, 1e-9);
    Check(Near(reversed.m_Position, 0, 1e-8), "Brent swaps interval and finds boundary minimum");
    Check(GoldenSectionMinimize(parabola, 0.0, 5.0, 0.0).m_Status == IterativeStatus::InvalidArgument, "zero tolerance is invalid");
    Check(BrentMinimize(parabola, 0.0, 5.0, 1e-12, 3).m_Status == IterativeStatus::MaxIterations, "Brent iteration limit");
}

void TestGradientOptimizers()
{
    const Vec2 start{-1.2, 1};
    const Vec2 minimum{1, 1};
    const OptimizationResult<double, 2> newton = NewtonMinimize(Rosenbrock, RosenbrockGradient, RosenbrockHessian, start, 1e-10);
    Check(newton.m_Status == IterativeStatus::Converged && NearVector(newton.m_Value, minimum, 1e-9), "Newton minimizes Rosenbrock");
    const OptimizationResult<double, 2> bfgs = BFGS(Rosenbrock, RosenbrockGradient, start, 1e-10);
    Check(bfgs.m_Status == IterativeStatus::Converged && NearVector(bfgs.m_Value, minimum, 1e-8), "BFGS minimizes Rosenbrock");
    const OptimizationResult<double, 2> lbfgs = LBFGS<5>(Rosenbrock, RosenbrockGradient, start, 1e-10);
    Check(lbfgs.m_Status == IterativeStatus::Converged && NearVector(lbfgs.m_Value, minimum, 1e-8), "L-BFGS minimizes Rosenbrock");
    Check(lbfgs.m_GradientNorm <= 1e-10 && bfgs.m_GradientNorm <= 1e-10, "quasi-Newton gradient stopping criterion");
    // 最急降下法は遅いため、許容誤差を緩めて収束と反復数の多さを確認します。
    const OptimizationResult<double, 2> descent = GradientDescent(Rosenbrock, RosenbrockGradient, start, 1e-5, 100000);
    Check(descent.m_Status == IterativeStatus::Converged && NearVector(descent.m_Value, minimum, 1e-4), "gradient descent minimizes Rosenbrock");
    Check(descent.m_Iterations > bfgs.m_Iterations, "gradient descent needs more iterations than BFGS");
    Check(BFGS(Rosenbrock, RosenbrockGradient, start, 1e-10, 3).m_Status == IterativeStatus::MaxIterations, "BFGS iteration limit");

    // 不定値 Hessian の鞍点 f = x² - y² + y⁴/4 から開始しても、Newton 法は降下方向へ進み最小点 (0, ±√2) に到達します。
    auto saddle = [](const Vec2& x)
    {
        return x[0] * x[0] - x[1] * x[1] + 0.25 * x[1] * x[1] * x[1] * x[1];
    };
    auto saddleGradient = [](const Vec2& x)
    {
        return Vec2{2 * x[0], -2 * x[1] + x[1] * x[1] * x[1]};
    };
    auto saddleHessian = [](const Vec2& x)
    {
        return DenseMatrix<double, 2>{{{2, 0}, {0, -2 + 3 * x[1] * x[1]}}};
    };
    const OptimizationResult<double, 2> shifted = NewtonMinimize(saddle, saddleGradient, saddleHessian, Vec2{0.5, 0.1}, 1e-10);
    Check(shifted.m_Status == IterativeStatus::Converged && Near(std::abs(shifted.m_Value[1]), std::sqrt(2.0), 1e-9), "modified Newton escapes indefinite Hessian");

    // 非有限の初期値。
    auto nanFunction = [](const Vec2&)
    {
        return std::numeric_limits<double>::quiet_NaN();
    };
    Check(BFGS(nanFunction, RosenbrockGradient, start, 1e-8).m_Status == IterativeStatus::NonFinite, "non-finite objective is reported");
}

void TestProjectedGradient()
{
    // min (x-2)² + (y+1)² s.t. 0 <= x <= 1, 0 <= y <= 1 → (1, 0)。両方の境界が有効になります。
    auto f = [](const Vec2& x)
    {
        return (x[0] - 2) * (x[0] - 2) + (x[1] + 1) * (x[1] + 1);
    };
    auto gradient = [](const Vec2& x)
    {
        return Vec2{2 * (x[0] - 2), 2 * (x[1] + 1)};
    };
    const OptimizationResult<double, 2> result = ProjectedGradient(f, gradient, Vec2{0.5, 0.5}, Vec2{0, 0}, Vec2{1, 1}, 1e-12);
    Check(result.m_Status == IterativeStatus::Converged, "projected gradient converges");
    Check(NearVector(result.m_Value, Vec2{1, 0}, 1e-12), "projected gradient active bounds");
    // 内点解 (0.3, 0.6) は制約がない場合と一致します。
    auto interior = [](const Vec2& x)
    {
        return (x[0] - 0.3) * (x[0] - 0.3) + 2 * (x[1] - 0.6) * (x[1] - 0.6);
    };
    auto interiorGradient = [](const Vec2& x)
    {
        return Vec2{2 * (x[0] - 0.3), 4 * (x[1] - 0.6)};
    };
    const OptimizationResult<double, 2> inside = ProjectedGradient(interior, interiorGradient, Vec2{5, -5}, Vec2{0, 0}, Vec2{1, 1}, 1e-12);
    Check(NearVector(inside.m_Value, Vec2{0.3, 0.6}, 1e-11), "projected gradient interior solution (infeasible start projected)");
    Check(ProjectedGradient(f, gradient, Vec2{0, 0}, Vec2{1, 0}, Vec2{0, 1}, 1e-8).m_Status == IterativeStatus::InvalidArgument, "lower > upper is invalid");
}

void TestLeastSquaresOptimizers()
{
    // Rosenbrock を残差 r = (10(y - x²), 1 - x) として解きます。
    auto residual = [](const Vec2& x)
    {
        return Vec2{10 * (x[1] - x[0] * x[0]), 1 - x[0]};
    };
    auto residualJacobian = [](const Vec2& x)
    {
        return DenseMatrixRect<double, 2, 2>{{{-20 * x[0], 10}, {-1, 0}}};
    };
    const NonlinearLeastSquaresResult<double, 2> gaussNewton = GaussNewton(residual, residualJacobian, Vec2{-1.2, 1}, 1e-12);
    Check(gaussNewton.m_Status == IterativeStatus::Converged && NearVector(gaussNewton.m_Value, Vec2{1, 1}, 1e-10), "Gauss-Newton solves Rosenbrock residual");
    const NonlinearLeastSquaresResult<double, 2> marquardt = LevenbergMarquardt(residual, residualJacobian, Vec2{-1.2, 1}, 1e-12);
    Check(marquardt.m_Status == IterativeStatus::Converged && NearVector(marquardt.m_Value, Vec2{1, 1}, 1e-10), "Levenberg-Marquardt solves Rosenbrock residual");

    // ランク落ち Jacobian: r = (x + y - 2, 2x + 2y - 4) は x + y = 2 上のすべてが解です。
    auto rankDeficient = [](const Vec2& x)
    {
        return Vec2{x[0] + x[1] - 2, 2 * x[0] + 2 * x[1] - 4};
    };
    auto rankDeficientJacobian = [](const Vec2&)
    {
        return DenseMatrixRect<double, 2, 2>{{{1, 1}, {2, 2}}};
    };
    Check(GaussNewton(rankDeficient, rankDeficientJacobian, Vec2{0, 0}, 1e-12).m_Status == IterativeStatus::SingularMatrix, "Gauss-Newton reports rank-deficient Jacobian");
    const NonlinearLeastSquaresResult<double, 2> damped = LevenbergMarquardt(rankDeficient, rankDeficientJacobian, Vec2{0, 0}, 1e-12);
    Check(damped.m_Status == IterativeStatus::Converged && Near(damped.m_Value[0] + damped.m_Value[1], 2, 1e-10), "Levenberg-Marquardt handles rank deficiency");
    Check(LevenbergMarquardt(residual, residualJacobian, Vec2{-1.2, 1}, 1e-12, 500, 0.0).m_Status == IterativeStatus::InvalidArgument, "zero damping is invalid");
}

void TestNelderMead()
{
    const OptimizationResult<double, 2> result = NelderMead(Rosenbrock, Vec2{-1.2, 1}, Vec2{0.5, 0.5}, 1e-12);
    Check(result.m_Status == IterativeStatus::Converged, "Nelder-Mead converges");
    Check(NearVector(result.m_Value, Vec2{1, 1}, 1e-5), "Nelder-Mead minimizes Rosenbrock");
    Check(result.m_GradientEvaluations == 0 && std::isnan(result.m_GradientNorm) == true, "Nelder-Mead does not use gradients");
    // 微分不能な |x| + |y - 1| も最小化できます。
    auto nonSmooth = [](const Vec2& x)
    {
        return std::abs(x[0]) + std::abs(x[1] - 1);
    };
    const OptimizationResult<double, 2> kink = NelderMead(nonSmooth, Vec2{2, 3}, Vec2{1, 1}, 1e-10);
    Check(NearVector(kink.m_Value, Vec2{0, 1}, 1e-8), "Nelder-Mead handles non-smooth objective");
    Check(NelderMead(Rosenbrock, Vec2{-1.2, 1}, Vec2{0, 0.5}, 1e-8).m_Status == IterativeStatus::InvalidArgument, "zero simplex step is invalid");
    Check(NelderMead(Rosenbrock, Vec2{-1.2, 1}, Vec2{0.5, 0.5}, 1e-12, 5).m_Status == IterativeStatus::MaxIterations, "Nelder-Mead iteration limit");
}

// ===== Phase 26: ODE =====
// y' = -y、y(0) = 1 の解析解は e^{-t} です。
Vec1 Decay(double, const Vec1& y)
{
    return Vec1{-y[0]};
}

// 調和振動子 x'' = -x を一階系 (x, v) にしたものです。エネルギー ½(x² + v²) が保存量です。
Vec2 Oscillator(double, const Vec2& y)
{
    return Vec2{y[1], -y[0]};
}

DenseMatrix<double, 2> OscillatorJacobian(double, const Vec2&)
{
    return DenseMatrix<double, 2>{{{0, 1}, {-1, 0}}};
}

Vec1 SpringAcceleration(const Vec1& x)
{
    return Vec1{-x[0]};
}

double ObservedOrder(double coarseError, double fineError)
{
    return std::log2(coarseError / fineError);
}

void TestExplicitODE()
{
    const double exact = std::exp(-1.0);
    struct Expected
    {
        ExplicitODEMethod m_Method;
        double m_Order;
    };
    const std::array<Expected, 4> methods{{
        {ExplicitODEMethod::Euler, 1},
        {ExplicitODEMethod::Midpoint, 2},
        {ExplicitODEMethod::Heun, 2},
        {ExplicitODEMethod::RK4, 4},
    }};
    for (const Expected& expected : methods)
    {
        // 刻みを半分にしたときの誤差比から収束次数を測ります。
        const double coarse = std::abs(IntegrateExplicit(expected.m_Method, Decay, 0.0, Vec1{1}, 1.0, 20)[0] - exact);
        const double fine = std::abs(IntegrateExplicit(expected.m_Method, Decay, 0.0, Vec1{1}, 1.0, 40)[0] - exact);
        Check(Near(ObservedOrder(coarse, fine), expected.m_Order, 0.1), "explicit method convergence order");
    }
    Check(Near(IntegrateExplicit(ExplicitODEMethod::RK4, Oscillator, 0.0, Vec2{1, 0}, 1.0, 100)[0], std::cos(1.0), 1e-9), "RK4 matches analytic oscillator");
    Check(IntegrateExplicit(ExplicitODEMethod::RK4, Decay, 0.0, Vec1{3}, 1.0, 0)[0] == 3, "zero steps returns initial state");
    // 時間依存の右辺 y' = t → y = t²/2。中点法は1次多項式の右辺で厳密です。
    auto ramp = [](double t, const Vec1&)
    {
        return Vec1{t};
    };
    Check(Near(IntegrateExplicit(ExplicitODEMethod::Midpoint, ramp, 0.0, Vec1{0}, 2.0, 7)[0], 2, 1e-14), "midpoint integrates time-dependent RHS");
}

void TestStiffStability()
{
    // y' = -1000y を h = 0.01（|hλ| = 10）で積分します。陽的 Euler の安定条件 |1 + hλ| <= 1 を満たさないため発散し、
    // 陰的 Euler（増幅率 1/(1 - hλ)）と陰的中点法（|(1 + hλ/2)/(1 - hλ/2)| < 1）は減衰します。
    auto stiff = [](double, const Vec1& y)
    {
        return Vec1{-1000 * y[0]};
    };
    auto stiffJacobian = [](double, const Vec1&)
    {
        return DenseMatrix<double, 1>{{{-1000}}};
    };
    Vec1 explicitState{1};
    Vec1 implicitState{1};
    Vec1 midpointState{1};
    bool isConverged = true;
    for (int i = 0; i < 50; ++i)
    {
        explicitState = ExplicitEulerStep(stiff, 0.0, explicitState, 0.01);
        const ImplicitStepResult<double, 1> step = ImplicitEulerStep(stiff, stiffJacobian, 0.0, implicitState, 0.01, 1e-14);
        const ImplicitStepResult<double, 1> midpoint = ImplicitMidpointStepNumerical(stiff, 0.0, midpointState, 0.01, 1e-6, 1e-14);
        isConverged = isConverged && step.m_Status == IterativeStatus::Converged && midpoint.m_Status == IterativeStatus::Converged;
        implicitState = step.m_Value;
        midpointState = midpoint.m_Value;
    }
    Check(std::abs(explicitState[0]) > 1e40, "explicit Euler is unstable on stiff problem");
    Check(isConverged == true, "implicit Newton iterations converge");
    // Newton 法の収束判定は絶対値 ‖G‖ <= 1e-14 のため、状態が 1e-15 程度になると初期推定値のまま受理されます。
    Check(std::abs(implicitState[0]) < 1e-13, "implicit Euler is stable on stiff problem");
    Check(std::abs(midpointState[0]) < 1, "implicit midpoint is stable on stiff problem");
}

void TestImplicitODE()
{
    // 陰的 Euler は1次、陰的中点法は2次で収束します。
    auto integrate = [](bool isMidpoint, int steps)
    {
        Vec1 y{1};
        const double h = 1.0 / steps;
        for (int i = 0; i < steps; ++i)
        {
            const double t = i * h;
            y = (isMidpoint == true)
                ? ImplicitMidpointStepNumerical(Decay, t, y, h, 1e-6, 1e-15).m_Value
                : ImplicitEulerStepNumerical(Decay, t, y, h, 1e-6, 1e-15).m_Value;
        }
        return std::abs(y[0] - std::exp(-1.0));
    };
    Check(Near(ObservedOrder(integrate(false, 20), integrate(false, 40)), 1, 0.1), "implicit Euler first order");
    Check(Near(ObservedOrder(integrate(true, 20), integrate(true, 40)), 2, 0.1), "implicit midpoint second order");

    // 陰的中点法は二次の保存量を保存します。1000 ステップ後もエネルギーは Newton 許容誤差の範囲で一定です。
    Vec2 state{1, 0};
    for (int i = 0; i < 1000; ++i)
    {
        state = ImplicitMidpointStep(Oscillator, OscillatorJacobian, 0.0, state, 0.1, 1e-15).m_Value;
    }
    Check(Near(state[0] * state[0] + state[1] * state[1], 1, 1e-12), "implicit midpoint conserves quadratic energy");
    // 陰的 Euler は数値減衰によりエネルギーが単調に減ります。
    Vec2 damped{1, 0};
    for (int i = 0; i < 100; ++i)
    {
        damped = ImplicitEulerStep(Oscillator, OscillatorJacobian, 0.0, damped, 0.1, 1e-15).m_Value;
    }
    Check(damped[0] * damped[0] + damped[1] * damped[1] < 0.5, "implicit Euler dissipates energy");
}

void TestSymplecticEnergy()
{
    // 調和振動子を h = 0.1 で 10000 ステップ（約 160 周期）積分し、エネルギー誤差の最大値を比べます。
    constexpr double Step = 0.1;
    constexpr int StepCount = 10000;
    auto energy = [](double x, double v)
    {
        return 0.5 * (x * x + v * v);
    };
    const SecondOrderState<double, 1> initial{Vec1{1}, Vec1{0}};
    SecondOrderState<double, 1> semiImplicit = initial;
    SecondOrderState<double, 1> velocityVerlet = initial;
    LeapfrogState<double, 1> leapfrog = LeapfrogInitialize(SpringAcceleration, initial, Step);
    VerletState<double, 1> verlet = VerletInitialize(SpringAcceleration, initial, Step);
    Vec2 explicitEuler{1, 0};
    double semiImplicitError = 0;
    double velocityVerletError = 0;
    double leapfrogError = 0;
    double verletError = 0;
    for (int i = 0; i < StepCount; ++i)
    {
        semiImplicit = SemiImplicitEulerStep(SpringAcceleration, semiImplicit, Step);
        velocityVerlet = VelocityVerletStep(SpringAcceleration, velocityVerlet, Step);
        leapfrog = LeapfrogStep(SpringAcceleration, leapfrog, Step);
        verlet = VerletStep(SpringAcceleration, verlet, Step);
        explicitEuler = ExplicitEulerStep(Oscillator, 0.0, explicitEuler, Step);
        const SecondOrderState<double, 1> synchronized = LeapfrogSynchronize(SpringAcceleration, leapfrog, Step);
        semiImplicitError = std::max(semiImplicitError, std::abs(energy(semiImplicit.m_Position[0], semiImplicit.m_Velocity[0]) - 0.5));
        velocityVerletError = std::max(velocityVerletError, std::abs(energy(velocityVerlet.m_Position[0], velocityVerlet.m_Velocity[0]) - 0.5));
        leapfrogError = std::max(leapfrogError, std::abs(energy(synchronized.m_Position[0], synchronized.m_Velocity[0]) - 0.5));
        verletError = std::max(verletError, std::abs(energy(verlet.m_Position[0], VerletVelocity(SpringAcceleration, verlet, Step)[0]) - 0.5));
    }
    // シンプレクティック解法のエネルギー誤差は有界（1次: O(h)、2次: O(h²)）で、陽的 Euler は指数的に増大します。
    Check(semiImplicitError < 0.06, "semi-implicit Euler energy bounded");
    Check(velocityVerletError < 0.002, "velocity Verlet energy bounded");
    Check(leapfrogError < 0.002, "leapfrog energy bounded");
    Check(verletError < 0.002, "Verlet energy bounded");
    Check(energy(explicitEuler[0], explicitEuler[1]) > 1e10, "explicit Euler energy drifts");
    // Leapfrog と速度 Verlet は同じ軌道を与えます（同値な解法）。
    const SecondOrderState<double, 1> synchronized = LeapfrogSynchronize(SpringAcceleration, leapfrog, Step);
    Check(Near(synchronized.m_Position[0], velocityVerlet.m_Position[0], 1e-9), "leapfrog equals velocity Verlet positions");
    Check(Near(verlet.m_Position[0], velocityVerlet.m_Position[0], 1e-9), "Störmer-Verlet equals velocity Verlet positions");
}

void TestAdaptiveODE()
{
    // 埋め込み誤差推定は局所誤差 O(h⁵) と同じ次数で振る舞います（h を半分にすると約 1/32）。
    // 調和振動子の位置成分 cos は偶関数で h⁵ 項が消えるため、速度成分 -sin で次数を測ります。
    const EmbeddedStepResult<double, 2> dpCoarse = DormandPrinceStep(Oscillator, 0.0, Vec2{1, 0}, 0.1);
    const EmbeddedStepResult<double, 2> dpFine = DormandPrinceStep(Oscillator, 0.0, Vec2{1, 0}, 0.05);
    Check(Near(ObservedOrder(std::abs(dpCoarse.m_ErrorEstimate[1]), std::abs(dpFine.m_ErrorEstimate[1])), 5, 0.2), "Dormand-Prince error estimate order");
    Check(std::abs(dpCoarse.m_Value[1] + std::sin(0.1)) < std::abs(dpCoarse.m_ErrorEstimate[1]), "Dormand-Prince 5th order solution is better than estimate");
    const EmbeddedStepResult<double, 2> rkfCoarse = RK45Step(Oscillator, 0.0, Vec2{1, 0}, 0.1);
    const EmbeddedStepResult<double, 2> rkfFine = RK45Step(Oscillator, 0.0, Vec2{1, 0}, 0.05);
    const double rkfCoarseError = rkfCoarse.m_Value[1] + std::sin(0.1);
    const double rkfFineError = rkfFine.m_Value[1] + std::sin(0.05);
    Check(Near(ObservedOrder(std::abs(rkfCoarseError), std::abs(rkfFineError)), 5, 0.2), "RK45 local error order");
    // RK45 は4次解で進むため、推定誤差（5次解 - 4次解）は実際の局所誤差とほぼ一致します（符号は逆）。
    Check(Near(-rkfCoarse.m_ErrorEstimate[1], rkfCoarseError, 0.05 * std::abs(rkfCoarseError)), "RK45 error estimate matches local error");

    AdaptiveODESettings<double> settings;
    settings.m_AbsoluteTolerance = 1e-10;
    settings.m_RelativeTolerance = 1e-10;
    const AdaptiveODEResult<double, 2> dormandPrince = IntegrateDormandPrince(Oscillator, 0.0, Vec2{1, 0}, 10.0, settings);
    Check(dormandPrince.m_Status == IterativeStatus::Converged && dormandPrince.m_Time == 10.0, "Dormand-Prince reaches end time exactly");
    Check(NearVector(dormandPrince.m_Value, Vec2{std::cos(10.0), -std::sin(10.0)}, 1e-8), "Dormand-Prince global accuracy");
    // FSAL: 受理ステップのみなら評価回数は 1 + 6·(受理 + 棄却) です。
    Check(dormandPrince.m_Evaluations == 1 + 6 * (dormandPrince.m_AcceptedSteps + dormandPrince.m_RejectedSteps), "Dormand-Prince FSAL evaluation count");
    const AdaptiveODEResult<double, 2> fehlberg = IntegrateRK45(Oscillator, 0.0, Vec2{1, 0}, 10.0, settings);
    Check(fehlberg.m_Status == IterativeStatus::Converged && NearVector(fehlberg.m_Value, Vec2{std::cos(10.0), -std::sin(10.0)}, 1e-6), "RK45 global accuracy");

    // 許容誤差を厳しくすると刻み数が増え、誤差が減ります。
    AdaptiveODESettings<double> loose;
    loose.m_AbsoluteTolerance = 1e-4;
    loose.m_RelativeTolerance = 1e-4;
    const AdaptiveODEResult<double, 2> looseResult = IntegrateDormandPrince(Oscillator, 0.0, Vec2{1, 0}, 10.0, loose);
    Check(looseResult.m_AcceptedSteps < dormandPrince.m_AcceptedSteps, "tighter tolerance uses more steps");
    Check(std::abs(looseResult.m_Value[0] - std::cos(10.0)) > std::abs(dormandPrince.m_Value[0] - std::cos(10.0)), "tighter tolerance is more accurate");

    // 時間を逆向きに積分すると初期値に戻ります。
    const AdaptiveODEResult<double, 2> backward = IntegrateDormandPrince(Oscillator, 10.0, dormandPrince.m_Value, 0.0, settings);
    Check(backward.m_Status == IterativeStatus::Converged && NearVector(backward.m_Value, Vec2{1, 0}, 1e-8), "backward integration returns to initial state");

    // 急変する解 y' = -50(y - cos t) では刻みが自動的に調整され、棄却も発生します。
    auto relaxation = [](double t, const Vec1& y)
    {
        return Vec1{-50 * (y[0] - std::cos(t))};
    };
    AdaptiveODESettings<double> relaxSettings;
    relaxSettings.m_InitialStep = 1.0;
    const AdaptiveODEResult<double, 1> relaxed = IntegrateDormandPrince(relaxation, 0.0, Vec1{0}, 1.0, relaxSettings);
    Check(relaxed.m_Status == IterativeStatus::Converged && relaxed.m_RejectedSteps > 0, "adaptive step rejects too large initial step");

    AdaptiveODESettings<double> limited = settings;
    limited.m_MaxSteps = 5;
    Check(IntegrateDormandPrince(Oscillator, 0.0, Vec2{1, 0}, 10.0, limited).m_Status == IterativeStatus::MaxIterations, "adaptive step limit");
    AdaptiveODESettings<double> underflow = settings;
    underflow.m_MinStep = 0.5;
    underflow.m_InitialStep = 0.6;
    Check(IntegrateDormandPrince(Oscillator, 0.0, Vec2{1, 0}, 10.0, underflow).m_Status == IterativeStatus::StepSizeUnderflow, "adaptive step underflow");
    Check(IntegrateDormandPrince(Oscillator, 1.0, Vec2{1, 0}, 1.0, settings).m_Status == IterativeStatus::Converged, "zero interval converges immediately");
}
}

int main()
{
    TestNewtonSystem();
    TestConstraints();
    TestKKT();
    TestLagrangeMultiplier();
    TestNonlinearLeastSquares();
    TestLineSearch();
    TestScalarMinimization();
    TestGradientOptimizers();
    TestProjectedGradient();
    TestLeastSquaresOptimizers();
    TestNelderMead();
    TestExplicitODE();
    TestStiffStability();
    TestImplicitODE();
    TestSymplecticEnergy();
    TestAdaptiveODE();
    if (g_FailureCount != 0)
    {
        std::fprintf(stderr, "MathStage6Tests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("MathStage6Tests passed\n");
    return 0;
}
