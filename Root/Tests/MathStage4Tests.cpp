#include "Raven/Math/Calculus/DifferentiationAdaptive.h"
#include "Raven/Math/Calculus/Quadrature.h"
#include "Raven/Math/Numerical/RootFinding.h"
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
        std::fprintf(stderr, "MathStage4 failed: %s\n", name);
        ++g_FailureCount;
    }
}

bool Near(double actual, double expected, double tolerance)
{
    return std::abs(actual - expected) <= tolerance;
}

// 誤差 e(h) と e(h/2) から観測収束次数 log2(e(h)/e(h/2)) を求めます。
double ObservedOrder(double coarseError, double fineError)
{
    return std::log2(std::abs(coarseError) / std::abs(fineError));
}

void TestDifferentiationOrders()
{
    const auto f = [](double x) { return std::sin(x); };
    const double x = 1.0;
    const double first = std::cos(x);
    const double second = -std::sin(x);
    const double forward = ObservedOrder(DifferentiateForward(f, x, 2e-3) - first, DifferentiateForward(f, x, 1e-3) - first);
    const double backward = ObservedOrder(DifferentiateBackward(f, x, 2e-3) - first, DifferentiateBackward(f, x, 1e-3) - first);
    const double central = ObservedOrder(DifferentiateCentral(f, x, 2e-2) - first, DifferentiateCentral(f, x, 1e-2) - first);
    const double fivePoint = ObservedOrder(DifferentiateFivePoint(f, x, 0.2) - first, DifferentiateFivePoint(f, x, 0.1) - first);
    const double secondCentral = ObservedOrder(DifferentiateSecond(f, x, 2e-2) - second, DifferentiateSecond(f, x, 1e-2) - second);
    const double secondFive = ObservedOrder(DifferentiateSecondFivePoint(f, x, 0.2) - second, DifferentiateSecondFivePoint(f, x, 0.1) - second);
    Check(Near(forward, 1.0, 0.1), "forward difference order 1");
    Check(Near(backward, 1.0, 0.1), "backward difference order 1");
    Check(Near(central, 2.0, 0.1), "central difference order 2");
    Check(Near(fivePoint, 4.0, 0.2), "five-point difference order 4");
    Check(Near(secondCentral, 2.0, 0.1), "second difference order 2");
    Check(Near(secondFive, 4.0, 0.2), "second five-point difference order 4");
    Check(Near(DifferentiateNth(f, x, 1e-2, 3), -std::cos(x), 1e-4), "third derivative");
    Check(DifferentiateNth(f, x, 1e-2, 0) == f(x), "zeroth derivative is value");
    Check(std::isnan(DifferentiateNth(f, x, 1e-2, 17)), "order above 16 rejected");
    Check(std::isnan(DifferentiateCentral(f, x, 0.0)), "zero step rejected");
    Check(std::isnan(DifferentiateCentral(f, 1e300, 1e-3)), "step below ulp rejected");
}

void TestAdaptiveDifferentiation()
{
    const auto derivative = DifferentiateAdaptive([](double x) { return x * x; }, 2.0, 1e-8);
    Check(derivative.m_Converged && Near(derivative.m_Value, 4.0, 1e-8), "adaptive derivative");
    const auto exponential = DifferentiateAdaptive([](double x) { return std::exp(x); }, 1.0, 1e-9);
    Check(exponential.m_Converged && Near(exponential.m_Value, std::exp(1.0), 1e-8), "adaptive derivative exp");
    Check(DifferentiateAdaptive([](double x) { return x; }, 0.0, 0.0).m_Converged == false, "adaptive invalid tolerance");
    const double complexStep = DifferentiateComplexStep([](std::complex<double> z) { return std::exp(z); }, 1.0, 1e-20);
    Check(Near(complexStep, std::exp(1.0), 1e-15), "complex step derivative");
    Check(Near(RichardsonExtrapolation(1.0, 2.0, 2), 2.0 + 1.0 / 3, 1e-15), "richardson extrapolation");
}

void TestIntegrationOrders()
{
    const auto f = [](double x) { return std::exp(x); };
    const double exact = std::exp(1.0) - 1;
    const double rectangle = ObservedOrder(IntegrateRectangle(f, 0.0, 1.0, 16) - exact, IntegrateRectangle(f, 0.0, 1.0, 32) - exact);
    const double midpoint = ObservedOrder(IntegrateMidpoint(f, 0.0, 1.0, 16) - exact, IntegrateMidpoint(f, 0.0, 1.0, 32) - exact);
    const double trapezoidal = ObservedOrder(IntegrateTrapezoidal(f, 0.0, 1.0, 16) - exact, IntegrateTrapezoidal(f, 0.0, 1.0, 32) - exact);
    const double simpson = ObservedOrder(IntegrateSimpson(f, 0.0, 1.0, 8) - exact, IntegrateSimpson(f, 0.0, 1.0, 16) - exact);
    const double simpson38 = ObservedOrder(IntegrateSimpson38(f, 0.0, 1.0, 6) - exact, IntegrateSimpson38(f, 0.0, 1.0, 12) - exact);
    const double boole = ObservedOrder(IntegrateBoole(f, 0.0, 1.0, 4) - exact, IntegrateBoole(f, 0.0, 1.0, 8) - exact);
    Check(Near(rectangle, 1.0, 0.1), "rectangle order 1");
    Check(Near(midpoint, 2.0, 0.1), "midpoint order 2");
    Check(Near(trapezoidal, 2.0, 0.1), "trapezoidal order 2");
    Check(Near(simpson, 4.0, 0.1), "simpson order 4");
    Check(Near(simpson38, 4.0, 0.1), "simpson 3/8 order 4");
    Check(Near(boole, 6.0, 0.2), "boole order 6");
    Check(std::isnan(IntegrateSimpson(f, 0.0, 1.0, 3)), "simpson odd panels rejected");
    Check(std::isnan(IntegrateSimpson38(f, 0.0, 1.0, 4)), "simpson 3/8 panel count rejected");
    Check(std::isnan(IntegrateBoole(f, 0.0, 1.0, 6)), "boole panel count rejected");
    Check(Near(IntegrateSimpson(f, 1.0, 0.0, 8), -IntegrateSimpson(f, 0.0, 1.0, 8), 1e-15), "reversed interval sign");
}

void TestQuadrature()
{
    // n 点 Gauss-Legendre は 2n-1 次までの多項式を厳密に積分します。
    const unsigned orders[] = {2, 3, 5, 8, 16};
    for (const unsigned n : orders)
    {
        const double degree = double(2 * n - 1);
        const auto monomial = [degree](double x) { return std::pow(x, degree) + 1; };
        Check(Near(IntegrateGaussLegendre(monomial, 0.0, 1.0, n), 1.0 / (degree + 1) + 1, 1e-13), "gauss-legendre exactness");
    }
    Check(std::isnan(IntegrateGaussLegendre([](double x) { return x; }, 0.0, 1.0, 4)), "gauss-legendre unsupported order");

    const auto sqrtFunction = [](double x) { return std::sqrt(x); };
    const auto simpson = IntegrateAdaptiveSimpson(sqrtFunction, 0.0, 1.0, 1e-10);
    Check(simpson.m_Converged && Near(simpson.m_Value, 2.0 / 3, 1e-9), "local adaptive simpson with sqrt");
    const auto reversed = IntegrateAdaptiveSimpson([](double x) { return std::exp(x); }, 1.0, 0.0, 1e-12);
    Check(reversed.m_Converged && Near(reversed.m_Value, 1 - std::exp(1.0), 1e-11), "adaptive simpson reversed");
    const auto limited = IntegrateAdaptiveSimpson(sqrtFunction, 0.0, 1.0, 1e-14, 9);
    Check(limited.m_Converged == false && limited.m_Evaluations <= 9, "adaptive simpson evaluation limit");
    Check(IntegrateAdaptiveSimpson(sqrtFunction, 0.0, 1.0, 0.0).m_Converged == false, "adaptive simpson invalid tolerance");

    const auto romberg = IntegrateRomberg([](double x) { return std::exp(x); }, 0.0, 1.0, 1e-12);
    Check(romberg.m_Converged && Near(romberg.m_Value, std::exp(1.0) - 1, 1e-12), "romberg");
    const auto rombergReversed = IntegrateRomberg([](double x) { return std::exp(x); }, 1.0, 0.0, 1e-12);
    Check(rombergReversed.m_Converged && Near(rombergReversed.m_Value, 1 - std::exp(1.0), 1e-12), "romberg reversed");
    Check(IntegrateRomberg(sqrtFunction, 0.0, 1.0, 1e-15, 3).m_Converged == false, "romberg non convergence");

    const auto kronrod = IntegrateGaussKronrod([](double x) { return std::exp(x); }, 0.0, 1.0, 1e-12);
    Check(kronrod.m_Converged && Near(kronrod.m_Value, std::exp(1.0) - 1, 1e-14) && kronrod.m_Evaluations == 15, "gauss-kronrod");
    const auto singular = IntegrateAdaptiveGaussKronrod([](double x) { return 1 / std::sqrt(x); }, 0.0, 1.0, 1e-8, 256);
    Check(singular.m_Converged && Near(singular.m_Value, 2.0, 1e-7), "adaptive gauss-kronrod endpoint singularity");
    const auto oscillatory = IntegrateAdaptiveGaussKronrod([](double x) { return std::sin(10 * x); }, 1.0, 0.0, 1e-12);
    Check(oscillatory.m_Converged && Near(oscillatory.m_Value, (std::cos(10.0) - 1) / 10, 1e-12), "adaptive gauss-kronrod reversed");
    Check(IntegrateAdaptiveGaussKronrod([](double x) { return 1 / std::sqrt(x); }, 0.0, 1.0, 1e-14, 2).m_Converged == false, "adaptive gauss-kronrod subinterval limit");
    Check(IntegrateAdaptiveGaussKronrod(sqrtFunction, 0.0, 1.0, 1e-8, AdaptiveGaussKronrodMaxSubintervals + 1).m_Converged == false, "adaptive gauss-kronrod capacity rejected");

    const auto improper = IntegrateImproper([](double x) { return std::exp(-x); }, 0.0, 1e-12);
    Check(improper.m_Converged && Near(improper.m_Value, 1.0, 1e-11), "improper exponential");
    const auto cauchy = IntegrateImproper([](double x) { return 1 / (1 + x * x); }, 0.0, 1e-10);
    Check(cauchy.m_Converged && Near(cauchy.m_Value, std::acos(-1.0) / 2, 1e-9), "improper cauchy");
    const auto gaussian = IntegrateImproperInfinite([](double x) { return std::exp(-x * x); }, 1e-12);
    Check(gaussian.m_Converged && Near(gaussian.m_Value, std::sqrt(std::acos(-1.0)), 1e-11), "improper full line gaussian");

    const double area = IntegrateDouble([](double x, double y) { return x * y; }, 0.0, 1.0, 0.0, 2.0, 32);
    Check(Near(area, 1.0, 1e-12), "double integral");
    const double volume = IntegrateTriple([](double x, double y, double z) { return x + y + z; }, 0.0, 1.0, 0.0, 1.0, 0.0, 1.0, 8);
    Check(Near(volume, 1.5, 1e-12), "triple integral");
}

double Cubic(double x, double a, double b, double c, double d)
{
    return ((a * x + b) * x + c) * x + d;
}

void TestPolynomialRoots()
{
    Check(SolveLinear(2.0, -4.0).value_or(0) == 2.0, "linear root");
    Check(SolveLinear(0.0, 1.0).has_value() == false, "linear degenerate");
    const auto quadratic = SolveQuadratic(1.0, -3.0, 2.0);
    Check(quadratic.has_value() && Near((*quadratic)[0], 1, 1e-12) && Near((*quadratic)[1], 2, 1e-12), "quadratic roots");
    const auto doubleRoot = SolveQuadratic(1.0, -2.0, 1.0);
    Check(doubleRoot.has_value() && (*doubleRoot)[0] == 1 && (*doubleRoot)[1] == 1, "quadratic double root");
    Check(SolveQuadratic(1.0, 0.0, 1.0).has_value() == false, "quadratic no real root");
    // 桁落ちしやすい係数: x² - 1e8·x + 1 の小さい根 ≈ 1e-8。
    const auto cancellation = SolveQuadratic(1.0, -1e8, 1.0);
    Check(cancellation.has_value() && Near((*cancellation)[0], 1e-8, 1e-20), "quadratic cancellation");

    const auto three = SolveCubic(1.0, -6.0, 11.0, -6.0);
    Check(three.has_value() && three->m_Count == 3 && Near(three->m_Roots[0], 1, 1e-12) && Near(three->m_Roots[1], 2, 1e-12) && Near(three->m_Roots[2], 3, 1e-12), "cubic three roots");
    const auto one = SolveCubic(2.0, 0.0, 2.0, -4.0);
    Check(one.has_value() && one->m_Count == 1 && Near(one->m_Roots[0], 1, 1e-12), "cubic one root");
    const auto doubleCubic = SolveCubic(1.0, -4.0, 5.0, -2.0);
    Check(doubleCubic.has_value() && doubleCubic->m_Count == 3 && Near(doubleCubic->m_Roots[0], 1, 1e-7) && Near(doubleCubic->m_Roots[1], 1, 1e-7) && Near(doubleCubic->m_Roots[2], 2, 1e-12), "cubic double root");
    const auto triple = SolveCubic(1.0, -3.0, 3.0, -1.0);
    Check(triple.has_value() && triple->m_Count == 3 && Near(triple->m_Roots[0], 1, 1e-5) && Near(triple->m_Roots[2], 1, 1e-5), "cubic triple root");
    const auto scaled = SolveCubic(1.0, -1000.0, 0.0, 1.0);
    bool isResidualSmall = scaled.has_value();
    if (scaled.has_value())
    {
        for (std::size_t i = 0; i < scaled->m_Count; ++i)
        {
            const double x = scaled->m_Roots[i];
            isResidualSmall = isResidualSmall && std::abs(Cubic(x, 1, -1000, 0, 1)) <= 1e-6 * std::max(1.0, x * x * x);
        }
    }
    Check(isResidualSmall, "cubic residual");
    Check(SolveCubic(0.0, 1.0, 1.0, 1.0).has_value() == false, "cubic degenerate");

    const auto four = SolveQuartic(1.0, -10.0, 35.0, -50.0, 24.0);
    Check(four.has_value() && four->m_Count == 4 && Near(four->m_Roots[0], 1, 1e-11) && Near(four->m_Roots[3], 4, 1e-11), "quartic four roots");
    const auto doubleQuartic = SolveQuartic(1.0, -7.0, 17.0, -17.0, 6.0);
    Check(doubleQuartic.has_value() && doubleQuartic->m_Count == 4 && Near(doubleQuartic->m_Roots[0], 1, 1e-7) && Near(doubleQuartic->m_Roots[3], 3, 1e-11), "quartic double root");
    const auto biquadratic = SolveQuartic(1.0, 0.0, -5.0, 0.0, 4.0);
    Check(biquadratic.has_value() && biquadratic->m_Count == 4 && Near(biquadratic->m_Roots[0], -2, 1e-12) && Near(biquadratic->m_Roots[3], 2, 1e-12), "quartic biquadratic");
    const auto twoRoots = SolveQuartic(1.0, 0.0, 1.0, 0.0, -2.0);
    Check(twoRoots.has_value() && twoRoots->m_Count == 2 && Near(twoRoots->m_Roots[0], -1, 1e-12) && Near(twoRoots->m_Roots[1], 1, 1e-12), "quartic two roots");
    const auto none = SolveQuartic(1.0, 0.0, 0.0, 0.0, 1.0);
    Check(none.has_value() && none->m_Count == 0, "quartic no real root");
    Check(SolveQuartic(0.0, 1.0, 1.0, 1.0, 1.0).has_value() == false, "quartic degenerate");
}

void TestIterativeRoots()
{
    const auto f = [](double x) { return x * x - 2; };
    const auto df = [](double x) { return 2 * x; };
    const auto ddf = [](double) { return 2.0; };
    const double sqrt2 = std::sqrt(2.0);
    const auto bisection = Bisection(f, 0.0, 2.0, 1e-10);
    Check(bisection.m_Converged && Near(bisection.m_Value, sqrt2, 1e-9), "bisection");
    Check(Bisection(f, 2.0, 3.0, 1e-10).m_Converged == false, "bisection no sign change");
    const auto newton = NewtonRaphson(f, df, 1.0, 1e-14);
    Check(newton.m_Converged && Near(newton.m_Value, sqrt2, 1e-14), "newton");
    Check(NewtonRaphson(f, df, 0.0, 1e-14).m_Converged == false, "newton zero derivative");
    const auto secant = SecantMethod(f, 1.0, 2.0, 1e-14);
    Check(secant.m_Converged && Near(secant.m_Value, sqrt2, 1e-13), "secant");
    const auto falsi = RegulaFalsi(f, 0.0, 2.0, 1e-12);
    Check(falsi.m_Converged && Near(falsi.m_Value, sqrt2, 1e-11), "regula falsi");
    const auto halley = HalleyMethod(f, df, ddf, 1.0, 1e-14);
    Check(halley.m_Converged && Near(halley.m_Value, sqrt2, 1e-14) && halley.m_Iterations < newton.m_Iterations + 1, "halley");
    const auto guarded = SafeguardedNewton(f, df, 0.0, 2.0, 1e-14);
    Check(guarded.m_Converged && Near(guarded.m_Value, sqrt2, 1e-13), "safeguarded newton");
    const auto brent = BrentMethod([](double x) { return std::cos(x) - x; }, 0.0, 1.0, 1e-14);
    Check(brent.m_Converged && Near(brent.m_Value, 0.739085133215160641655, 1e-13) && brent.m_Iterations < 20, "brent");
    const auto brentTriple = BrentMethod([](double x) { return (x - 1) * (x - 1) * (x - 1); }, 0.0, 3.0, 1e-12);
    Check(brentTriple.m_Converged && Near(brentTriple.m_Value, 1.0, 1e-6), "brent triple root");
    Check(BrentMethod(f, 2.0, 3.0, 1e-10).m_Converged == false, "brent no sign change");
    Check(BrentMethod(f, 0.0, 2.0, 1e-14, 2).m_Converged == false, "brent iteration limit");
    Check(BrentMethod(f, sqrt2, 2.0, 0.0).m_Converged == false, "brent invalid tolerance");
}

void TestFloatInstantiation()
{
    const auto f = [](float x) { return x * x; };
    Check(std::abs(DifferentiateCentral(f, 1.0f, 1e-2f) - 2.0f) < 1e-3f, "float derivative");
    Check(std::abs(IntegrateAdaptiveSimpson(f, 0.0f, 1.0f, 1e-6f).m_Value - 1.0f / 3) < 1e-5f, "float adaptive simpson");
    Check(std::abs(IntegrateAdaptiveGaussKronrod(f, 0.0f, 1.0f, 1e-6f).m_Value - 1.0f / 3) < 1e-6f, "float adaptive gauss-kronrod");
    const auto cubic = SolveCubic(1.0f, -6.0f, 11.0f, -6.0f);
    Check(cubic.has_value() && cubic->m_Count == 3 && std::abs(cubic->m_Roots[2] - 3.0f) < 1e-4f, "float cubic");
    Check(BrentMethod([](float x) { return x * x - 2; }, 0.0f, 2.0f, 1e-6f).m_Converged, "float brent");
}
}

int main()
{
    TestDifferentiationOrders();
    TestAdaptiveDifferentiation();
    TestIntegrationOrders();
    TestQuadrature();
    TestPolynomialRoots();
    TestIterativeRoots();
    TestFloatInstantiation();
    if (g_FailureCount != 0)
    {
        std::fprintf(stderr, "MathStage4 tests failed: %d\n", g_FailureCount);
        return 1;
    }
    std::puts("MathStage4 tests passed");
    return 0;
}
