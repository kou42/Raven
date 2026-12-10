#include "Raven/Math/Calculus/Gradient.h"
#include "Raven/Math/Calculus/Jacobian.h"
#include "Raven/Math/Calculus/Hessian.h"
#include "Raven/Math/Calculus/VectorCalculus.h"
#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h"
#include "Raven/Math/AutomaticDifferentiation/Reverse/ReverseGradient.h"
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
        std::fprintf(stderr, "MathStage5 failed: %s\n", name);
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

template<std::size_t Rows, std::size_t Cols>
bool NearMatrix(const DenseMatrixRect<double, Rows, Cols>& a, const DenseMatrixRect<double, Rows, Cols>& b, double tolerance)
{
    for (std::size_t i = 0; i < Rows; ++i)
    {
        if (NearVector(a[i], b[i], tolerance) == false)
        {
            return false;
        }
    }
    return true;
}

// f(x,y,z) = x²y + sin(z)·y + e^x を数値微分・前進モード・逆モードで共通に使います。
const auto g_Scalar = [](const auto& p)
{
    return p[0] * p[0] * p[1] + Sin(p[2]) * p[1] + Exp(p[0]);
};

const DenseVector<double, 3> g_Point{0.5, -1.5, 0.25};

DenseVector<double, 3> AnalyticGradient(const DenseVector<double, 3>& p)
{
    return {2 * p[0] * p[1] + std::exp(p[0]), p[0] * p[0] + std::sin(p[2]), std::cos(p[2]) * p[1]};
}

DenseMatrix<double, 3> AnalyticHessian(const DenseVector<double, 3>& p)
{
    return {{{2 * p[1] + std::exp(p[0]), 2 * p[0], 0}, {2 * p[0], 0, std::cos(p[2])}, {0, std::cos(p[2]), -std::sin(p[2]) * p[1]}}};
}

void TestGradient()
{
    const auto expected = AnalyticGradient(g_Point);
    Check(NearVector(GradientND(g_Scalar, g_Point, 1e-5), expected, 1e-9), "gradient nd");
    Check(Near(PartialDerivative(g_Scalar, g_Point, 1, 1e-5), expected[1], 1e-9), "partial derivative");
    Check(std::isnan(PartialDerivative(g_Scalar, g_Point, 3, 1e-5)), "partial derivative index out of range");
    Check(std::isnan(PartialDerivative(g_Scalar, g_Point, 0, 0.0)), "partial derivative zero step");
    const auto hessian = AnalyticHessian(g_Point);
    Check(Near(MixedPartialDerivative(g_Scalar, g_Point, 0, 1, 1e-4), hessian[0][1], 1e-7), "mixed partial derivative");
    Check(Near(MixedPartialDerivative(g_Scalar, g_Point, 2, 2, 1e-4), hessian[2][2], 1e-6), "mixed partial derivative diagonal");
    const auto g2 = Gradient2D([](double x, double y) { return x * x * y + y * y * y; }, 1.0, 2.0, 1e-5);
    Check(NearVector(g2, DenseVector<double, 2>{4, 13}, 1e-8), "gradient 2d");
    const auto g3 = Gradient3D([](double x, double y, double z) { return x * y * z; }, 1.0, 2.0, 3.0, 1e-5);
    Check(NearVector(g3, DenseVector<double, 3>{6, 3, 2}, 1e-8), "gradient 3d");
    const DenseVector<double, 3> direction{1, 2, 2};
    const double directional = DirectionalDerivative(g_Scalar, g_Point, direction, 1e-5);
    Check(Near(directional, DenseDot(expected, direction) / 3, 1e-9), "directional derivative");
    Check(std::isnan(DirectionalDerivative(g_Scalar, g_Point, DenseVector<double, 3>{}, 1e-5)), "directional derivative zero direction");
    // 中心差分の収束次数 O(h²) を勾配の第0成分で確認します。
    const double coarse = std::abs(PartialDerivative(g_Scalar, g_Point, 0, 2e-2) - expected[0]);
    const double fine = std::abs(PartialDerivative(g_Scalar, g_Point, 0, 1e-2) - expected[0]);
    Check(Near(std::log2(coarse / fine), 2.0, 0.1), "partial derivative order 2");
}

void TestJacobianHessian()
{
    // F(x,y) = (x²y, 5x + sin y, xy) は ℝ² → ℝ³ です。
    const auto field = [](const DenseVector<double, 2>& p)
    {
        return DenseVector<double, 3>{p[0] * p[0] * p[1], 5 * p[0] + std::sin(p[1]), p[0] * p[1]};
    };
    const DenseVector<double, 2> x{1.5, 0.5};
    const DenseMatrixRect<double, 3, 2> expected{{{2 * x[0] * x[1], x[0] * x[0]}, {5, std::cos(x[1])}, {x[1], x[0]}}};
    const auto jacobian = Jacobian(field, x, 1e-6);
    Check(NearMatrix(jacobian, expected, 1e-8), "jacobian shape and order");
    const auto hessian = Hessian(g_Scalar, g_Point, 1e-4);
    Check(NearMatrix(hessian, AnalyticHessian(g_Point), 1e-6), "hessian");
    bool isSymmetric = true;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            isSymmetric = isSymmetric && hessian[i][j] == hessian[j][i];
        }
    }
    Check(isSymmetric, "hessian exact symmetry");
}

void TestVectorCalculus()
{
    // F = (xy, yz, zx): div F = y + z + x、curl F = (-y, -z, -x)。
    const auto field = [](const DenseVector<double, 3>& p)
    {
        return DenseVector<double, 3>{p[0] * p[1], p[1] * p[2], p[2] * p[0]};
    };
    const DenseVector<double, 3> p{1, 2, 3};
    Check(Near(Divergence(field, p, 1e-5), 6, 1e-8), "divergence");
    Check(NearVector(Curl(field, p, 1e-5), DenseVector<double, 3>{-2, -3, -1}, 1e-8), "curl");
    // 回転場 (-y, x, 0) の回転は +2·e_z（右手系）。
    const auto rotation = [](const DenseVector<double, 3>& q)
    {
        return DenseVector<double, 3>{-q[1], q[0], 0};
    };
    Check(NearVector(Curl(rotation, p, 1e-5), DenseVector<double, 3>{0, 0, 2}, 1e-8), "curl orientation");
    Check(Near(Laplacian([](const DenseVector<double, 3>& q) { return q[0] * q[0] + q[1] * q[1] + q[2] * q[2]; }, p, 1e-3), 6, 1e-6), "laplacian");
    const auto squares = [](const DenseVector<double, 3>& q)
    {
        return DenseVector<double, 3>{q[0] * q[0], q[1] * q[1] * q[1], 0};
    };
    Check(NearVector(VectorLaplacian(squares, p, 1e-3), DenseVector<double, 3>{2, 12, 0}, 1e-5), "vector laplacian");

    // 単位円を反時計回りに一周する回転場の循環は 2π。
    const double twoPi = 2 * std::acos(-1.0);
    const auto circle = [](double t)
    {
        return CurvePoint<double, 3>{{std::cos(t), std::sin(t), 0}, {-std::sin(t), std::cos(t), 0}};
    };
    const auto circulation = LineIntegral(rotation, circle, 0.0, twoPi, 1e-12);
    Check(circulation.m_Converged && Near(circulation.m_Value, twoPi, 1e-11), "line integral circulation");
    const auto reversed = LineIntegral(rotation, circle, twoPi, 0.0, 1e-12);
    Check(reversed.m_Converged && Near(reversed.m_Value, -twoPi, 1e-11), "line integral orientation");

    // 単位球面の外向き流束: F = (x,y,z) の流束は 4π（発散定理で div F = 3 × 体積 4π/3）。
    const double pi = std::acos(-1.0);
    const auto sphere = [](double theta, double phi)
    {
        const double st = std::sin(theta);
        const double ct = std::cos(theta);
        const double sp = std::sin(phi);
        const double cp = std::cos(phi);
        return SurfacePoint<double>{{st * cp, st * sp, ct}, {ct * cp, ct * sp, -st}, {-st * sp, st * cp, 0}};
    };
    const auto identity = [](const DenseVector<double, 3>& q)
    {
        return q;
    };
    const auto flux = SurfaceIntegral(identity, sphere, 0.0, pi, 0.0, 2 * pi, 1e-10);
    Check(flux.m_Converged && Near(flux.m_Value, 4 * pi, 1e-9), "surface integral outward flux");
    const auto inward = SurfaceIntegral(identity, sphere, 0.0, pi, 2 * pi, 0.0, 1e-10);
    Check(inward.m_Converged && Near(inward.m_Value, -4 * pi, 1e-9), "surface integral orientation");

    const auto volume = VolumeIntegral([](const DenseVector<double, 3>& q) { return q[0] * q[1] * q[2] + 1; }, DenseVector<double, 3>{0, 0, 0}, DenseVector<double, 3>{1, 2, 3}, 1e-10);
    Check(volume.m_Converged && Near(volume.m_Value, 1.0 / 2 * 2 * 4.5 + 6, 1e-9) && volume.m_Evaluations > 0, "volume integral");
}

void TestForwardMode()
{
    const auto f = [](const auto& x)
    {
        return Sin(x) * Exp(x) + Pow(x, 3.0) / Sqrt(x) - Log(x) + Cos(x) * Tan(x);
    };
    const double x = 0.7;
    const double expected = std::cos(x) * std::exp(x) + std::sin(x) * std::exp(x) + 2.5 * std::pow(x, 1.5) - 1 / x + std::cos(x);
    const auto derivative = AutoDifferentiate(f, x);
    Check(Near(derivative.m_Value, f(x), 1e-15) && Near(derivative.m_Derivative, expected, 1e-13), "auto differentiate chain rule");
    const auto quotient = AutoDifferentiate([](const auto& t) { return (t + 1) / (t * t + 2) - 3 / t + 2 * t - t / 4; }, 1.5);
    Check(Near(quotient.m_Derivative, (1 * (1.5 * 1.5 + 2) - (2.5) * (3.0)) / std::pow(1.5 * 1.5 + 2, 2) + 3 / (1.5 * 1.5) + 2 - 0.25, 1e-14), "auto differentiate quotient");
    const auto power = AutoDifferentiate([](const auto& t) { return Pow(t, t); }, 2.0);
    Check(Near(power.m_Derivative, 4 * (std::log(2.0) + 1), 1e-14), "auto differentiate variable power");
    Check(AutoDifferentiate([](const auto& t) { return Abs(t); }, 0.0).m_Derivative == 0, "abs derivative at zero contract");
    Check(AutoDifferentiate([](const auto& t) { return Abs(t); }, -2.0).m_Derivative == -1, "abs derivative negative");
    Check(std::isinf(AutoDifferentiate([](const auto& t) { return Sqrt(t); }, 0.0).m_Derivative), "sqrt derivative at zero contract");

    const auto second = AutoSecondDerivative([](const auto& t) { return Sin(t) * t * t; }, 1.2);
    const double s = std::sin(1.2);
    const double c = std::cos(1.2);
    Check(Near(second.m_First, c * 1.44 + 2 * 1.2 * s, 1e-14) && Near(second.m_Second, -s * 1.44 + 4 * 1.2 * c + 2 * s, 1e-13), "nested dual second derivative");
    const auto nestedComparison = AutoSecondDerivative([](const auto& t) { return t < 1.0 ? t * t : 2 * t - 1; }, 0.5);
    Check(nestedComparison.m_Second == 2, "nested dual comparison branch");

    const auto gradient = AutoGradient(g_Scalar, g_Point);
    Check(Near(gradient.m_Value, g_Scalar(g_Point), 1e-15) && NearVector(gradient.m_Gradient, AnalyticGradient(g_Point), 1e-14), "auto gradient");
    const auto field = [](const auto& p)
    {
        using TValue = std::remove_cvref_t<decltype(p[0])>;
        return std::array<TValue, 2>{p[0] * p[1], Sin(p[0]) + p[1] * p[1]};
    };
    const DenseVector<double, 2> x2{0.3, 2.0};
    const auto jacobian = AutoJacobian(field, x2);
    Check(NearMatrix(jacobian, DenseMatrixRect<double, 2, 2>{{{2.0, 0.3}, {std::cos(0.3), 4.0}}}, 1e-15), "auto jacobian");
    const auto hessian = AutoHessian(g_Scalar, g_Point);
    Check(NearMatrix(hessian, AnalyticHessian(g_Point), 1e-14), "hyper-dual hessian");
    const auto hyperQuotient = AutoHessian([](const auto& p) { return Log(p[0]) / p[1] + Sqrt(p[0] * p[1]); }, DenseVector<double, 2>{2.0, 3.0});
    const double numeric = MixedPartialDerivative([](const DenseVector<double, 2>& p) { return std::log(p[0]) / p[1] + std::sqrt(p[0] * p[1]); }, DenseVector<double, 2>{2.0, 3.0}, 0, 1, 1e-4);
    Check(Near(hyperQuotient[0][1], numeric, 1e-7), "hyper-dual mixed partial matches numeric");
}

void TestReverseMode()
{
    const auto gradient = ReverseGradient(g_Scalar, g_Point);
    Check(gradient.m_IsValid && Near(gradient.m_Value, g_Scalar(g_Point), 1e-15), "reverse gradient value");
    Check(NearVector(gradient.m_Gradient, AnalyticGradient(g_Point), 1e-14), "reverse gradient matches analytic");
    const auto forward = AutoGradient(g_Scalar, g_Point);
    Check(NearVector(gradient.m_Gradient, forward.m_Gradient, 1e-15), "reverse gradient matches forward");

    // 同じ変数を複数経路で使う場合も、勾配は全経路の和になります。
    const auto shared = ReverseGradient([](const auto& p) {const auto y=p[0]*p[0];return y*y+y*p[0]+Pow(p[0],p[1])-Abs(p[1]); }, DenseVector<double, 2>{1.5, 2.0});
    Check(shared.m_IsValid && Near(shared.m_Gradient[0], 4 * std::pow(1.5, 3) + 3 * 1.5 * 1.5 + 2 * 1.5, 1e-13) && Near(shared.m_Gradient[1], 2.25 * std::log(1.5) - 1, 1e-14), "reverse shared subexpression");

    Tape<double> tape;
    tape.Reserve(64);
    const auto first = ReverseGradient(tape, g_Scalar, g_Point);
    const std::size_t capacity = tape.GetCapacity();
    const std::size_t memory = tape.GetMemoryBytes();
    const auto again = ReverseGradient(tape, g_Scalar, g_Point);
    Check(first.m_IsValid && again.m_IsValid && NearVector(first.m_Gradient, again.m_Gradient, 0) && tape.GetCapacity() == capacity && tape.GetMemoryBytes() == memory, "tape reuse keeps capacity");
    Check(first.m_NodeCount > 3 && first.m_NodeCount == tape.GetNodeCount(), "tape node count");

    // 勾配の蓄積: 2つの出力から逆伝播すると和になり、ClearGradients で戻ります。
    tape.Clear();
    const Variable<double> a = tape.CreateVariable(2.0);
    const Variable<double> b = tape.CreateVariable(3.0);
    const Variable<double> product = a * b;
    const Variable<double> sum = a + b;
    Check(tape.Backward(product) && tape.Backward(sum), "backward twice");
    Check(tape.GetGradient(a) == 4 && tape.GetGradient(b) == 3, "gradient accumulation");
    tape.ClearGradients();
    Check(tape.GetGradient(a) == 0, "clear gradients");
    Check(tape.Backward(product) && tape.GetGradient(a) == 3 && tape.GetGradient(product) == 1, "backward after clear");
    Check(product == 6.0 && product > sum && 1.0 < a, "variable comparison");

    // Clear 後の古いハンドル・別 Tape との演算は無効になります。
    Tape<double> other;
    const Variable<double> foreign = other.CreateVariable(1.0);
    const Variable<double> mixed = a + foreign;
    Check(mixed.IsValid() == false && std::isnan(mixed.GetValue()), "mixed tapes rejected");
    Check(tape.Backward(mixed) == false, "backward invalid output rejected");
    tape.Clear();
    Check(a.IsValid() == false && std::isnan(tape.GetGradient(a)), "stale handle after clear");
    Check(Variable<double>().IsValid() == false, "default handle invalid");
    const auto invalid = ReverseGradient([](const auto&) { return Variable<double>(); }, DenseVector<double, 1>{1.0});
    Check(invalid.m_IsValid == false && std::isnan(invalid.m_Value), "reverse gradient invalid output");
}

void TestFloatInstantiation()
{
    const DenseVector<float, 2> x{1.0f, 2.0f};
    const auto f = [](const auto& p)
    {
        return p[0] * p[1] + Sin(p[0]);
    };
    Check(std::abs(AutoGradient(f, x).m_Gradient[0] - (2.0f + std::cos(1.0f))) < 1e-6f, "float auto gradient");
    Check(std::abs(ReverseGradient(f, x).m_Gradient[1] - 1.0f) < 1e-6f, "float reverse gradient");
    Check(std::abs(AutoHessian(f, x)[0][1] - 1.0f) < 1e-6f, "float hessian");
    Check(std::abs(GradientND(f, x, 1e-2f)[1] - 1.0f) < 1e-3f, "float numeric gradient");
}
}

int main()
{
    TestGradient();
    TestJacobianHessian();
    TestVectorCalculus();
    TestForwardMode();
    TestReverseMode();
    TestFloatInstantiation();
    if (g_FailureCount != 0)
    {
        std::fprintf(stderr, "MathStage5 tests failed: %d\n", g_FailureCount);
        return 1;
    }
    std::puts("MathStage5 tests passed");
    return 0;
}
