// Math Stage 8（Phase 34–38）のテストです。
// ビルド: Raven/Math/SIMD/CpuFeatures.cpp, Raven/Math/SIMD/SimdDispatch.cpp, Raven/Math/SIMD/SimdLayout.cpp,
//         Raven/Math/Precision/ArgumentReduction.cpp, Raven/Math/Precision/RobustPredicate.cpp を一緒にコンパイルしてリンクします。
// RAVEN_SIMD_FORCE_SCALAR を定義してビルドすると、Float4 の移植版（スカラーのフォールバック）を x86 上で検証できます。
#include "Raven/Math/Approximation/Polynomial.h"
#include "Raven/Math/Approximation/Chebyshev.h"
#include "Raven/Math/Approximation/RationalApproximation.h"
#include "Raven/Math/Approximation/Minimax.h"
#include "Raven/Math/Approximation/FastMath.h"
#include "Raven/Math/SIMD/CpuFeatures.h"
#include "Raven/Math/SIMD/SimdMath.h"
#include "Raven/Math/SIMD/SimdDispatch.h"
#include "Raven/Math/SIMD/SimdLayout.h"
#include "Raven/Math/Precision/DoubleWord.h"
#include "Raven/Math/Precision/Compensated.h"
#include "Raven/Math/Precision/ArgumentReduction.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include "Raven/Math/Precision/ErrorMetrics.h"
#include "Raven/Math/Deterministic/FixedPoint.h"
#include "Raven/Math/Deterministic/DeterministicTrigonometry.h"
#include <algorithm>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>
#include <vector>
using namespace Raven::math;

namespace
{
int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::fprintf(stderr, "MathStage8 failed: %s\n", name);
        ++g_FailureCount;
    }
}

bool Near(double actual, double expected, double tolerance)
{
    return std::abs(actual - expected) <= tolerance;
}

bool SameBits(float a, float b)
{
    return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
}

// double-word と参照値（mpmath で 400 ビット精度で計算し、上位・下位の double に分けた値）の相対誤差です。
double DoubleWordRelativeError(const DoubleDouble& actual, double expectedHigh, double expectedLow)
{
    const DoubleDouble difference = actual - DoubleDouble{expectedHigh, expectedLow};
    return std::abs(difference.m_High) / std::abs(expectedHigh);
}

// 誤差の確認では固定 Seed の乱数入力を使うため、結果は実行ごとに変わりません。
constexpr std::uint64_t RandomSeed = 20261210;

// ===== Phase 34: 多項式・関数近似 =====
void TestPolynomialEvaluation()
{
    // p(x) = 1 + 2x + 3x² + 4x³ は x = 2 で 49、p'(2) = 2 + 12 + 48 = 62（整数なので誤差なし）。
    const std::vector<double> cubic{1, 2, 3, 4};
    Check(EvaluatePolynomial<double>(cubic, 2.0) == 49.0, "Horner cubic");
    Check(EvaluateHorner<double>(cubic, 2.0) == 49.0, "Horner alias");
    Check(EvaluateEstrin<double>(cubic, 2.0) == 49.0, "Estrin cubic");
    const PolynomialValueAndDerivative<double> both = EvaluatePolynomialWithDerivative<double>(cubic, 2.0);
    Check(both.m_Value == 49.0 && both.m_Derivative == 62.0, "Horner value and derivative");
    Check(EvaluatePolynomial<double>(std::vector<double>{}, 3.0) == 0.0, "empty polynomial is zero");
    Check(EvaluateEstrin<double>(std::vector<double>{}, 3.0) == 0.0, "empty Estrin is zero");
    Check(EvaluateEstrin<double>(std::vector<double>{5}, 3.0) == 5.0, "constant Estrin");

    // 次数 0..24 の乱数係数で Estrin と Horner が丸め誤差の範囲で一致すること（係数・x とも [-1, 1]）。
    std::mt19937_64 random(RandomSeed);
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    double maxDifference = 0;
    for (std::size_t degree = 0; degree <= 24; ++degree)
    {
        std::vector<double> coefficients(degree + 1);
        for (double& c : coefficients)
        {
            c = distribution(random);
        }
        for (int i = 0; i < 20; ++i)
        {
            const double x = distribution(random);
            maxDifference = std::max(maxDifference, std::abs(EvaluateEstrin<double>(coefficients, x) - EvaluatePolynomial<double>(coefficients, x)));
        }
    }
    Check(maxDifference <= 1e-14, "Estrin matches Horner");

    // exp の導関数はすべて exp(c) なので、中心 0.5 の 15 次 Taylor 多項式で x = 0.8 を近似します（剰余項 < 0.3^16/16! ≈ 2e-21）。
    const double center = 0.5;
    const std::vector<double> derivatives(16, std::exp(center));
    const std::vector<double> taylor = MakeTaylorCoefficients<double>(derivatives);
    Check(Near(taylor[3], std::exp(center) / 6.0, 1e-16), "Taylor coefficient is f'''/3!");
    Check(Near(EvaluateTaylor<double>(taylor, center, 0.8), std::exp(0.8), 1e-15), "Taylor exp");
}

void TestChebyshev()
{
    // T_2(t) = 2t² - 1 なので、係数 (0, 0, 1) を t = 0.3 で評価すると -0.82 です。
    const std::vector<double> t2{0, 0, 1};
    Check(Near(EvaluateChebyshev<double>(t2, 0.3), -0.82, 1e-15), "Clenshaw T2");
    Check(FitChebyshev<double>([](double x) { return x; }, 1.0, 1.0, 3).has_value() == false, "Chebyshev rejects empty interval");
    Check(FitChebyshev<double>([](double x) { return x; }, 0.0, std::numeric_limits<double>::infinity(), 3).has_value() == false, "Chebyshev rejects infinite interval");

    // exp は解析的なので、[0, 1] の 12 次 Chebyshev 補間は丸め誤差の水準まで収束します。
    const auto series = FitChebyshev<double>([](double x) { return std::exp(x); }, 0.0, 1.0, 12);
    Check(series.has_value() == true, "Chebyshev fit");
    if (series.has_value() == true)
    {
        double maxError = 0;
        double maxMonomialError = 0;
        const std::vector<double> monomial = ChebyshevToMonomial(*series);
        for (int i = 0; i <= 1000; ++i)
        {
            const double x = i / 1000.0;
            maxError = std::max(maxError, std::abs(EvaluateChebyshev(*series, x) - std::exp(x)));
            maxMonomialError = std::max(maxMonomialError, std::abs(EvaluatePolynomial<double>(monomial, x) - std::exp(x)));
        }
        Check(maxError <= 1e-14, "Chebyshev exp accuracy");
        Check(maxMonomialError <= 1e-13, "Chebyshev to monomial");
    }
    // 多項式は次数以上の Chebyshev 補間で厳密に再現されます（x³ - x を 3 次で）。
    const auto cubic = FitChebyshev<double>([](double x) { return x * x * x - x; }, -2.0, 3.0, 3);
    if (cubic.has_value() == true)
    {
        const std::vector<double> monomial = ChebyshevToMonomial(*cubic);
        Check(Near(monomial[0], 0.0, 1e-13) && Near(monomial[1], -1.0, 1e-13) && Near(monomial[2], 0.0, 1e-13) && Near(monomial[3], 1.0, 1e-13), "Chebyshev reproduces cubic");
    }
}

void TestPade()
{
    // exp の [2/2] Padé 近似は (1 + x/2 + x²/12) / (1 - x/2 + x²/12) です（教科書的な既知の形）。
    const std::vector<double> ones(9, 1.0);
    const std::vector<double> taylor = MakeTaylorCoefficients<double>(ones);
    const auto pade22 = PadeApproximant<double>(taylor, 2, 2);
    Check(pade22.has_value() == true, "Pade [2/2] exists");
    if (pade22.has_value() == true)
    {
        Check(Near(pade22->m_Numerator[1], 0.5, 1e-15) && Near(pade22->m_Numerator[2], 1.0 / 12.0, 1e-15), "Pade [2/2] numerator");
        Check(Near(pade22->m_Denominator[1], -0.5, 1e-15) && Near(pade22->m_Denominator[2], 1.0 / 12.0, 1e-15), "Pade [2/2] denominator");
    }
    const auto pade44 = PadeApproximant<double>(taylor, 4, 4);
    Check(pade44.has_value() == true && Near(EvaluateRational(*pade44, 1.0), std::exp(1.0), 2e-7), "Pade [4/4] exp(1)");
    Check(pade44.has_value() == true && Near(EvaluateRational(*pade44, -0.5), std::exp(-0.5), 1e-10), "Pade [4/4] exp(-0.5)");
    Check(PadeApproximant<double>(taylor, 5, 4).has_value() == false, "Pade needs m + n + 1 coefficients");
    // [m/0] は Taylor 多項式そのものです。
    const auto pade30 = PadeApproximant<double>(taylor, 3, 0);
    Check(pade30.has_value() == true && pade30->m_Numerator.size() == 4 && Near(pade30->m_Numerator[3], 1.0 / 6.0, 1e-16), "Pade [3/0] is Taylor");
}

void TestRemez()
{
    // 既知の最良近似: [0, 1] で x の最良定数近似は 1/2（誤差 1/2）、x² の最良1次近似は x - 1/8（誤差 1/8、Chebyshev の定理）。
    const auto constant = RemezPolynomial<double>([](double x) { return x; }, 0.0, 1.0, 0);
    Check(constant.has_value() == true && constant->m_IsConverged == true, "Remez degree 0 converges");
    if (constant.has_value() == true)
    {
        const std::vector<double> c = ChebyshevToMonomial(constant->m_Series);
        Check(Near(c[0], 0.5, 1e-12) && Near(constant->m_MaxError, 0.5, 1e-12), "Remez best constant");
    }
    const auto linear = RemezPolynomial<double>([](double x) { return x * x; }, 0.0, 1.0, 1);
    Check(linear.has_value() == true && linear->m_IsConverged == true, "Remez degree 1 converges");
    if (linear.has_value() == true)
    {
        const std::vector<double> c = ChebyshevToMonomial(linear->m_Series);
        Check(Near(c[0], -0.125, 1e-10) && Near(c[1], 1.0, 1e-10) && Near(linear->m_MaxError, 0.125, 1e-10), "Remez best linear for x^2");
    }
    // exp の最良近似: 誤差は等振動（m_MaxError ≈ m_LevelledError）で、密な格子で測った誤差も m_MaxError を超えず、
    // 同じ次数の Chebyshev 補間の誤差以下です。
    for (std::size_t degree = 3; degree <= 7; ++degree)
    {
        const auto result = RemezPolynomial<double>([](double x) { return std::exp(x); }, -1.0, 1.0, degree);
        const auto interpolation = FitChebyshev<double>([](double x) { return std::exp(x); }, -1.0, 1.0, degree);
        Check(result.has_value() == true && result->m_IsConverged == true && interpolation.has_value() == true, "Remez exp converges");
        if (result.has_value() == false || interpolation.has_value() == false)
        {
            continue;
        }
        double gridError = 0;
        double interpolationError = 0;
        for (int i = 0; i <= 20000; ++i)
        {
            const double x = -1.0 + i / 10000.0;
            gridError = std::max(gridError, std::abs(EvaluateChebyshev(result->m_Series, x) - std::exp(x)));
            interpolationError = std::max(interpolationError, std::abs(EvaluateChebyshev(*interpolation, x) - std::exp(x)));
        }
        Check(std::abs(result->m_MaxError - result->m_LevelledError) <= 1e-5 * result->m_MaxError, "Remez equioscillation");
        Check(gridError <= result->m_MaxError * (1.0 + 1e-6), "Remez max error measured");
        Check(result->m_MaxError <= interpolationError, "Remez beats interpolation");
    }
    // 相対誤差の最良近似。
    MinimaxOptions<double> options;
    options.m_ErrorKind = MinimaxErrorKind::Relative;
    const auto relative = RemezPolynomial<double>([](double x) { return std::exp(x); }, 0.0, 1.0, 4, options);
    Check(relative.has_value() == true && relative->m_IsConverged == true, "Remez relative converges");
    if (relative.has_value() == true)
    {
        double measured = 0;
        for (int i = 0; i <= 10000; ++i)
        {
            const double x = i / 10000.0;
            measured = std::max(measured, std::abs(EvaluateChebyshev(relative->m_Series, x) / std::exp(x) - 1.0));
        }
        Check(measured <= relative->m_MaxError * (1.0 + 1e-6) && measured >= relative->m_MaxError * (1.0 - 1e-3), "Remez relative error");
    }
    Check(RemezPolynomial<double>([](double x) { return x; }, 1.0, 0.0, 2).has_value() == false, "Remez rejects reversed interval");
    // 相対誤差で f(x) = 0 となる点がある関数は扱えません。
    Check(RemezPolynomial<double>([](double x) { return std::sin(x); }, 0.0, 1.0, 3, options).has_value() == false, "Remez relative rejects zero");
}

// ===== Phase 35: 高速数学関数 =====
template<UlpFloat T>
void TestFastMathErrors(double sinBound, double tanBound, double atanBound, double expBound, double logBound, double invSqrt3Bound, double reciprocal3Bound)
{
    // 参照値は double の標準関数で、T = double の場合も近似誤差（1e-9 程度）より十分小さい精度です。
    std::mt19937_64 random(RandomSeed);
    const double maxTrig = static_cast<double>(fast::FastTrigonometryMaxInput<T>);
    std::uniform_real_distribution<double> trigDistribution(-maxTrig, maxTrig);
    std::uniform_real_distribution<double> tanDistribution(-1.4, 1.4);
    std::uniform_real_distribution<double> atanDistribution(-10.0, 10.0);
    const bool isFloat = std::same_as<T, float>;
    std::uniform_real_distribution<double> expDistribution(isFloat == true ? -87.0 : -708.0, isFloat == true ? 88.7 : 709.7);
    std::uniform_real_distribution<double> logDistribution(isFloat == true ? -103.0 : -744.0, isFloat == true ? 88.0 : 709.0);
    std::uniform_real_distribution<double> scaleDistribution(isFloat == true ? -80.0 : -700.0, isFloat == true ? 80.0 : 700.0);
    double sinError = 0;
    double cosError = 0;
    double tanError = 0;
    double atanError = 0;
    double expError = 0;
    double logError = 0;
    double invSqrtError[4] = {};
    double reciprocalError[4] = {};
    for (int i = 0; i < 200000; ++i)
    {
        const T x = static_cast<T>(trigDistribution(random));
        const fast::FastSinCosResult<T> sinCos = fast::FastSinCos(x);
        sinError = std::max(sinError, std::abs(static_cast<double>(fast::FastSin(x)) - std::sin(static_cast<double>(x))));
        cosError = std::max(cosError, std::abs(static_cast<double>(fast::FastCos(x)) - std::cos(static_cast<double>(x))));
        Check(sinCos.m_Sin == fast::FastSin(x) && sinCos.m_Cos == fast::FastCos(x), "FastSinCos matches FastSin/FastCos");
        const T t = static_cast<T>(tanDistribution(random));
        tanError = std::max(tanError, std::abs(static_cast<double>(fast::FastTan(t)) / std::tan(static_cast<double>(t)) - 1.0));
        const T y = static_cast<T>(atanDistribution(random));
        const T xx = static_cast<T>(atanDistribution(random));
        atanError = std::max(atanError, std::abs(static_cast<double>(fast::FastAtan2(y, xx)) - std::atan2(static_cast<double>(y), static_cast<double>(xx))));
        const T e = static_cast<T>(expDistribution(random));
        expError = std::max(expError, std::abs(static_cast<double>(fast::FastExp(e)) / std::exp(static_cast<double>(e)) - 1.0));
        const T w = static_cast<T>(std::exp(logDistribution(random)));
        if (w > 0)
        {
            const double reference = std::log(static_cast<double>(w));
            logError = std::max(logError, std::abs(static_cast<double>(fast::FastLog(w)) - reference) / std::max(1.0, std::abs(reference)));
        }
        const T v = static_cast<T>(std::exp(scaleDistribution(random)));
        for (int iterations = 1; iterations <= 3; ++iterations)
        {
            invSqrtError[iterations] = std::max(invSqrtError[iterations], std::abs(static_cast<double>(fast::FastInvSqrt(v, iterations)) * std::sqrt(static_cast<double>(v)) - 1.0));
            const T signedValue = (i % 2 == 0) ? v : -v;
            reciprocalError[iterations] = std::max(reciprocalError[iterations], std::abs(static_cast<double>(fast::FastReciprocal(signedValue, iterations)) * static_cast<double>(signedValue) - 1.0));
        }
    }
    Check(sinError <= sinBound && cosError <= sinBound, "FastSin/FastCos error bound");
    Check(tanError <= tanBound, "FastTan error bound");
    Check(atanError <= atanBound, "FastAtan2 error bound");
    Check(expError <= expBound, "FastExp error bound");
    Check(logError <= logBound, "FastLog error bound");
    Check(invSqrtError[1] <= 1.8e-3 && invSqrtError[2] <= 5e-6 && invSqrtError[3] <= invSqrt3Bound, "FastInvSqrt error bound");
    Check(reciprocalError[1] <= 2.6e-3 && reciprocalError[2] <= 7e-6 && reciprocalError[3] <= reciprocal3Bound, "FastReciprocal error bound");
}

void TestFastMathSpecialValues()
{
    using fast::FastAtan2;
    using fast::FastExp;
    using fast::FastLog;
    using fast::FastSin;
    // 範囲外・非有限は標準関数へのフォールバックです。
    Check(FastSin(1.0e30f) == std::sin(1.0e30f), "FastSin falls back outside range");
    Check(std::isnan(FastSin(std::numeric_limits<float>::infinity())) == true, "FastSin(inf) is NaN");
    Check(std::isnan(fast::FastCos(std::numeric_limits<double>::quiet_NaN())) == true, "FastCos(NaN) is NaN");
    Check(FastSin(0.0f) == 0.0f && fast::FastCos(0.0f) == 1.0f, "FastSin/Cos at zero");
    // FastExp の境界。
    Check(std::isinf(FastExp(100.0f)) == true && FastExp(-200.0f) == 0.0f, "FastExp overflow and underflow");
    Check(std::isinf(FastExp(800.0)) == true && FastExp(-800.0) == 0.0, "FastExp double limits");
    Check(std::isnan(FastExp(std::numeric_limits<float>::quiet_NaN())) == true, "FastExp NaN");
    Check(FastExp(0.0f) == 1.0f || std::abs(FastExp(0.0f) - 1.0f) <= 1e-7f, "FastExp(0)");
    // 非正規化数の結果も 0 ではない値を返します（相対誤差は大きくなり得ます）。
    Check(FastExp(-100.0f) > 0.0f && std::abs(FastExp(-100.0f) / std::exp(-100.0f) - 1.0f) <= 1e-3f, "FastExp subnormal result");
    // FastLog の特殊値。
    Check(std::isinf(FastLog(0.0f)) == true && FastLog(0.0f) < 0, "FastLog(0) is -inf");
    Check(std::isnan(FastLog(-1.0)) == true && std::isnan(FastLog(std::numeric_limits<double>::quiet_NaN())) == true, "FastLog negative and NaN");
    Check(std::isinf(FastLog(std::numeric_limits<float>::infinity())) == true, "FastLog(inf)");
    Check(std::abs(FastLog(1.0e-40f) - std::log(1.0e-40)) / std::abs(std::log(1.0e-40)) <= 1.5e-7, "FastLog subnormal input");
    Check(std::abs(FastLog(1.0f)) <= 1e-7f, "FastLog(1)");
    // FastAtan2 の符号付きゼロ・軸上の値は std::atan2 と同じ規約です。
    Check(FastAtan2(0.0, -1.0) == std::atan2(0.0, -1.0) && FastAtan2(-0.0, -1.0) == std::atan2(-0.0, -1.0), "FastAtan2 signed zero");
    Check(FastAtan2(0.0f, 0.0f) == 0.0f && std::signbit(FastAtan2(-0.0f, 0.0f)) == true, "FastAtan2 origin");
    Check(Near(FastAtan2(1.0, 0.0), 1.5707963267948966, 2e-8) && Near(FastAtan2(-1.0, 0.0), -1.5707963267948966, 2e-8), "FastAtan2 axes");
    Check(FastAtan2(1.0, std::numeric_limits<double>::infinity()) == 0.0, "FastAtan2 infinity falls back");
    Check(std::signbit(fast::FastReciprocal(-4.0f)) == true && Near(fast::FastReciprocal(-4.0f, 3), -0.25, 1e-7), "FastReciprocal negative");
}

// ===== Phase 36: SIMD =====
void TestCpuFeatures()
{
    const simd::CpuFeatures& features = simd::GetCpuFeatures();
    Check(&features == &simd::GetCpuFeatures(), "CpuFeatures is cached");
    Check(features.m_HasAvx2 == false || features.m_HasAvx == true, "AVX2 implies AVX");
    Check(features.m_HasFma == false || features.m_HasAvx == true, "FMA implies AVX");
    const simd::SimdLevel supported = simd::GetSupportedSimdLevel();
    Check(simd::ResolveSimdLevel(simd::SimdLevel::Avx2) == supported || supported == simd::SimdLevel::Avx2, "ResolveSimdLevel caps to supported");
    Check(simd::ResolveSimdLevel(simd::SimdLevel::Scalar) == simd::SimdLevel::Scalar, "ResolveSimdLevel keeps lower levels");
#if RAVEN_SIMD_X86
    Check(features.m_HasSse2 == true, "x64 always has SSE2");
#else
    Check(supported == simd::SimdLevel::Sse2, "portable build uses Float4 fallback");
#endif
    std::printf("MathStage8: SIMD level %.*s (SSE4.1 %d, AVX2 %d, FMA %d)\n", static_cast<int>(simd::GetSimdLevelName(supported).size()), simd::GetSimdLevelName(supported).data(), features.m_HasSse41 ? 1 : 0, features.m_HasAvx2 ? 1 : 0, features.m_HasFma ? 1 : 0);
}

void TestFloat4()
{
    using simd::Float4;
    using simd::Int4;
    const Float4 a = Float4::Set(1.0f, -2.0f, 3.5f, 0.25f);
    const Float4 b = Float4::Set(2.0f, 4.0f, -1.0f, 0.5f);
    float lanes[4];
    (a + b).Store(lanes);
    Check(lanes[0] == 3.0f && lanes[1] == 2.0f && lanes[2] == 2.5f && lanes[3] == 0.75f, "Float4 add and lane order");
    Check((a * b).GetLane(2) == -3.5f && (a / b).GetLane(1) == -0.5f && (a - b).GetLane(3) == -0.25f, "Float4 arithmetic");
    Check(simd::MulAdd(a, b, Float4::Splat(1.0f)).GetLane(0) == 3.0f, "Float4 MulAdd");
    Check(simd::ToBits(a < b) == 0b1011 && simd::ToBits(a >= b) == 0b0100 && simd::ToBits(a == a) == 0b1111, "Float4 comparisons");
    Check(std::signbit((-Float4::Zero()).GetLane(0)) == true, "Float4 negation keeps -0");
    Check(simd::Select(a < b, a, b).GetLane(0) == 1.0f && simd::Select(a < b, a, b).GetLane(2) == -1.0f, "Float4 Select");
    Check(simd::HorizontalSum(a) == 2.75f, "Float4 HorizontalSum");
    Check(simd::Abs(a).GetLane(1) == 2.0f && simd::Sqrt(Float4::Splat(9.0f)).GetLane(3) == 3.0f, "Float4 Abs and Sqrt");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    // minps / maxps と同じく、NaN を含む要素では第2引数を返します。
    Check(simd::Min(Float4::Splat(nan), Float4::Splat(1.0f)).GetLane(0) == 1.0f && std::isnan(simd::Min(Float4::Splat(1.0f), Float4::Splat(nan)).GetLane(0)) == true, "Float4 Min NaN rule");
    Check(simd::ToBits(Float4::Splat(nan) != Float4::Splat(nan)) == 0xF && simd::ToBits(Float4::Splat(nan) == Float4::Splat(nan)) == 0, "Float4 NaN comparisons");
    // 最近接偶数丸め、-0 の保持、2^23 以上の値はそのまま。
    const Float4 rounded = simd::RoundNearest(Float4::Set(2.5f, -3.5f, -0.3f, 1.0e9f));
    Check(rounded.GetLane(0) == 2.0f && rounded.GetLane(1) == -4.0f && std::signbit(rounded.GetLane(2)) == true && rounded.GetLane(2) == 0.0f && rounded.GetLane(3) == 1.0e9f, "Float4 RoundNearest");
    Check(std::isnan(simd::RoundNearest(Float4::Splat(nan)).GetLane(0)) == true, "Float4 RoundNearest NaN");
    // Int4。乗算は 2 の補数で折り返します（70000² mod 2^32 = 605032704）。
    const Int4 product = Int4::Set(-3, 70000, 123456, -1) * Int4::Set(7, 70000, -2, -1);
    Check(product.GetLane(0) == -21 && product.GetLane(1) == 605032704 && product.GetLane(2) == -246912 && product.GetLane(3) == 1, "Int4 multiply");
    Check((Int4::Splat(std::numeric_limits<std::int32_t>::max()) + Int4::Splat(1)).GetLane(0) == std::numeric_limits<std::int32_t>::min(), "Int4 add wraps");
    Check(simd::ShiftLeft<4>(Int4::Splat(3)).GetLane(0) == 48 && simd::ShiftRightArithmetic<1>(Int4::Splat(-5)).GetLane(0) == -3 && simd::ShiftRightLogical<28>(Int4::Splat(-1)).GetLane(0) == 15, "Int4 shifts");
    Check((Int4::Splat(12) & Int4::Splat(10)).GetLane(0) == 8 && (Int4::Splat(12) | Int4::Splat(3)).GetLane(0) == 15 && (Int4::Splat(12) ^ Int4::Splat(10)).GetLane(0) == 6, "Int4 bitwise");
    Check(simd::ToBits(Int4::Set(1, 2, 3, 4) > Int4::Splat(2)) == 0b1100 && simd::ToBits(Int4::Set(1, 2, 3, 4) < Int4::Splat(2)) == 0b0001, "Int4 compare");
    // 範囲外・NaN の変換結果は規定しないため、範囲内の値だけを確認します。
    const Int4 truncated = simd::ConvertToIntTruncate(Float4::Set(-1.7f, 2.9f, -0.5f, 16777216.0f));
    Check(truncated.GetLane(0) == -1 && truncated.GetLane(1) == 2 && truncated.GetLane(2) == 0 && truncated.GetLane(3) == 16777216, "Float4 to Int4 truncation");
    Check(simd::ConvertToFloat(Int4::Splat(-7)).GetLane(0) == -7.0f && simd::BitCastToInt(Float4::Splat(1.0f)).GetLane(0) == 0x3F800000 && simd::BitCastToFloat(Int4::Splat(0x40000000)).GetLane(0) == 2.0f, "Int4 conversions");
    const simd::Mask4 mask = Float4::Set(1, 2, 3, 4) > Float4::Splat(2.5f);
    Check(simd::Any(mask) == true && simd::All(mask) == false && simd::All(mask | simd::Not(mask)) == true && simd::Any(mask & simd::Not(mask)) == false && simd::ToBits(mask ^ simd::Not(mask)) == 0xF, "Mask4 logic");
    Check(simd::Select(mask, Int4::Splat(1), Int4::Splat(0)).GetLane(3) == 1, "Int4 Select");
}

#if RAVEN_SIMD_X86
// Float8 は AVX2 の命令を使うため、テスト関数にも同じ target 属性を付け、AVX2 対応 CPU でだけ呼び出します。
RAVEN_SIMD_TARGET_AVX2 void TestFloat8Avx2()
{
    using simd::Float8;
    using simd::Int8;
    const Float8 a = Float8::Set(1, 2, 3, 4, 5, 6, 7, 8);
    float lanes[8];
    (a * Float8::Splat(2.0f)).Store(lanes);
    Check(lanes[0] == 2.0f && lanes[7] == 16.0f, "Float8 multiply and lane order");
    Check(simd::HorizontalSum(a) == 36.0f, "Float8 HorizontalSum");
    Check(simd::ToBits(a > Float8::Splat(4.5f)) == 0xF0, "Float8 compare");
    Check(simd::RoundNearest(Float8::Splat(2.5f)).GetLane(5) == 2.0f && simd::RoundNearest(Float8::Splat(-3.5f)).GetLane(0) == -4.0f, "Float8 RoundNearest");
    Check(simd::MulAdd(Float8::Splat(3.0f), Float8::Splat(4.0f), Float8::Splat(5.0f)).GetLane(2) == 17.0f, "Float8 MulAdd");
    const Int8 product = Int8::Splat(70000) * Int8::Splat(70000);
    Check(product.GetLane(4) == 605032704, "Int8 multiply");
    Check(simd::ShiftRightArithmetic<1>(Int8::Splat(-5)).GetLane(7) == -3, "Int8 shift");
    Check(simd::ConvertToIntTruncate(Float8::Splat(-1.7f)).GetLane(1) == -1, "Float8 truncation");
    Check(simd::All(simd::Float8::Splat(1.0f) == Float8::Splat(1.0f)) == true && simd::Any(simd::Not(Float8::Splat(1.0f) == Float8::Splat(1.0f))) == false, "Mask8 logic");
    const simd::SimdSinCosResult<Float8> sinCos = simd::SinCos(Float8::Splat(0.5f));
    Check(std::abs(sinCos.m_Sin.GetLane(3) - std::sin(0.5f)) <= 2e-7f && std::abs(sinCos.m_Cos.GetLane(3) - std::cos(0.5f)) <= 2e-7f, "Float8 SinCos");
}
#endif

// 配列関数を各段階で実行し、Scalar（fast:: の float 版）の結果と比べます。
// Sse2 / Sse41 は同じ演算順序なのでビット単位で一致し、Avx2 は融合積和のため許容誤差 tolerance（相対）で比べます。
void TestSimdUnaryArrays()
{
    std::mt19937_64 random(RandomSeed);
    std::uniform_real_distribution<float> trig(-100.0f, 100.0f);
    std::uniform_real_distribution<float> expRange(-90.0f, 90.0f);
    std::uniform_real_distribution<float> logRange(-100.0f, 80.0f);
    std::vector<float> trigInput(1029);
    std::vector<float> expInput(1029);
    std::vector<float> logInput(1029);
    for (std::size_t i = 0; i < trigInput.size(); ++i)
    {
        trigInput[i] = trig(random);
        expInput[i] = expRange(random);
        logInput[i] = std::exp(logRange(random));
    }
    // 特殊値と範囲外（フォールバック）の要素を混ぜます。
    const float infinity = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    trigInput[3] = 1.0e6f;
    trigInput[4] = nan;
    trigInput[5] = infinity;
    trigInput[6] = -0.0f;
    expInput[3] = 100.0f;
    expInput[4] = -200.0f;
    expInput[5] = nan;
    expInput[6] = -100.0f;
    logInput[3] = 0.0f;
    logInput[4] = -1.0f;
    logInput[5] = infinity;
    logInput[6] = nan;
    logInput[7] = 1.0e-40f;
    using ArrayFunction = bool (*)(std::span<const float>, std::span<float>, simd::SimdLevel);
    struct Case
    {
        ArrayFunction m_Function;
        const std::vector<float>* m_pInput;
        const char* m_Name;
    };
    const Case cases[] = {
        {&simd::SinArray, &trigInput, "SinArray"},
        {&simd::CosArray, &trigInput, "CosArray"},
        {&simd::ExpArray, &expInput, "ExpArray"},
        {&simd::LogArray, &logInput, "LogArray"},
    };
    const simd::SimdLevel levels[] = {simd::SimdLevel::Sse2, simd::SimdLevel::Sse41, simd::SimdLevel::Avx2};
    for (const Case& testCase : cases)
    {
        const std::vector<float>& input = *testCase.m_pInput;
        std::vector<float> reference(input.size());
        Check(testCase.m_Function(input, reference, simd::SimdLevel::Scalar) == true, "scalar array");
        for (const simd::SimdLevel level : levels)
        {
            const simd::SimdLevel resolved = simd::ResolveSimdLevel(level);
            if (resolved != level)
            {
                continue;
            }
            // 端数処理の確認のため、長さ 0..19 の先頭部分と全体を処理します。
            bool isExact = true;
            double maxRelative = 0;
            for (std::size_t length = 0; length <= input.size(); length = (length < 19) ? length + 1 : input.size() + (length == input.size() ? 1 : 0))
            {
                std::vector<float> output(length + 1, 12345.0f);
                Check(testCase.m_Function(std::span<const float>(input.data(), length), std::span<float>(output.data(), length), level) == true, "SIMD array returns true");
                Check(output[length] == 12345.0f, "SIMD array does not write past the end");
                if (testCase.m_Function == &simd::SinArray && length > 6)
                {
                    Check(SameBits(output[6], -0.0f), "SIMD sin preserves negative zero");
                }
                for (std::size_t i = 0; i < length; ++i)
                {
                    if (SameBits(output[i], reference[i]) == false && (std::isnan(output[i]) && std::isnan(reference[i])) == false)
                    {
                        isExact = false;
                        if (std::isfinite(reference[i]) == true && std::isfinite(output[i]) == true)
                        {
                            maxRelative = std::max(maxRelative, std::abs(static_cast<double>(output[i]) - reference[i]) / std::max(1.0, std::abs(static_cast<double>(reference[i]))));
                        }
                        else
                        {
                            maxRelative = std::numeric_limits<double>::infinity();
                        }
                    }
                }
                if (length == input.size())
                {
                    break;
                }
            }
            if (level == simd::SimdLevel::Avx2)
            {
                // 融合積和による差です。sin/cos/log は絶対誤差・exp は相対誤差の尺度で、float の数 ULP 以内です。
                Check(maxRelative <= 3e-7, testCase.m_Name);
            }
            else
            {
                Check(isExact == true, testCase.m_Name);
            }
        }
    }
    std::vector<float> shortOutput(3);
    Check(simd::SinArray(trigInput, shortOutput) == false, "SIMD array rejects size mismatch");
}

void TestSimdVectorArrays()
{
    std::mt19937_64 random(RandomSeed);
    std::uniform_real_distribution<float> distribution(-10.0f, 10.0f);
    const std::size_t count = 37;
    simd::SoAVector3Array a;
    simd::SoAVector3Array b;
    for (std::size_t i = 0; i < count; ++i)
    {
        a.m_X.push_back(distribution(random));
        a.m_Y.push_back(distribution(random));
        a.m_Z.push_back(distribution(random));
        b.m_X.push_back(distribution(random));
        b.m_Y.push_back(distribution(random));
        b.m_Z.push_back(distribution(random));
    }
    // 長さ 0 のベクトルは 0 ベクトルに正規化されます。
    a.m_X[5] = 0.0f;
    a.m_Y[5] = 0.0f;
    a.m_Z[5] = 0.0f;
    // 行優先・列ベクトル規約の行列（x 軸まわり 90° 回転 + 平行移動 (5, 6, 7)）。
    const float matrix[16] = {1, 0, 0, 5, 0, 0, -1, 6, 0, 1, 0, 7, 0, 0, 0, 1};
    const simd::SimdLevel levels[] = {simd::SimdLevel::Scalar, simd::SimdLevel::Sse2, simd::SimdLevel::Sse41, simd::SimdLevel::Avx2};
    std::vector<float> dotReference(count);
    simd::SoAVector3Array normalizeReference = a;
    simd::SoAVector3Array transformReference = a;
    for (const simd::SimdLevel level : levels)
    {
        if (simd::ResolveSimdLevel(level) != level)
        {
            continue;
        }
        std::vector<float> dot(count);
        simd::SoAVector3Array normalized = a;
        simd::SoAVector3Array transformed = a;
        Check(simd::DotArray(a.AsView(), b.AsView(), dot, level) == true, "DotArray");
        Check(simd::NormalizeArray(a.AsView(), normalized.AsSpan(), level) == true, "NormalizeArray");
        Check(simd::TransformPointArray(std::span<const float, 16>(matrix), a.AsView(), transformed.AsSpan(), level) == true, "TransformPointArray");
        if (level == simd::SimdLevel::Scalar)
        {
            dotReference = dot;
            normalizeReference = normalized;
            transformReference = transformed;
            for (std::size_t i = 0; i < count; ++i)
            {
                const double exactDot = static_cast<double>(a.m_X[i]) * b.m_X[i] + static_cast<double>(a.m_Y[i]) * b.m_Y[i] + static_cast<double>(a.m_Z[i]) * b.m_Z[i];
                Check(Near(dot[i], exactDot, 1e-4), "Dot value");
                Check(Near(transformed.m_X[i], a.m_X[i] + 5.0, 1e-5) && Near(transformed.m_Y[i], -a.m_Z[i] + 6.0, 1e-5) && Near(transformed.m_Z[i], a.m_Y[i] + 7.0, 1e-5), "TransformPoint value");
            }
            const double length = std::sqrt(static_cast<double>(normalized.m_X[0]) * normalized.m_X[0] + static_cast<double>(normalized.m_Y[0]) * normalized.m_Y[0] + static_cast<double>(normalized.m_Z[0]) * normalized.m_Z[0]);
            Check(Near(length, 1.0, 1e-6), "Normalize length");
            Check(normalized.m_X[5] == 0.0f && normalized.m_Y[5] == 0.0f && normalized.m_Z[5] == 0.0f, "Normalize zero vector");
            continue;
        }
        double maxDifference = 0;
        for (std::size_t i = 0; i < count; ++i)
        {
            // 内積は打ち消し合いで結果が小さくなり得るため、項の絶対値の和で割った値で比べます。
            const double termSum = std::abs(static_cast<double>(a.m_X[i]) * b.m_X[i]) + std::abs(static_cast<double>(a.m_Y[i]) * b.m_Y[i]) + std::abs(static_cast<double>(a.m_Z[i]) * b.m_Z[i]);
            maxDifference = std::max(maxDifference, static_cast<double>(std::abs(dot[i] - dotReference[i])) / std::max(1.0, termSum));
            maxDifference = std::max(maxDifference, static_cast<double>(std::abs(normalized.m_X[i] - normalizeReference.m_X[i]) + std::abs(normalized.m_Z[i] - normalizeReference.m_Z[i])));
            maxDifference = std::max(maxDifference, static_cast<double>(std::abs(transformed.m_Y[i] - transformReference.m_Y[i])) / std::max(1.0f, std::abs(transformReference.m_Y[i])));
        }
        // 既定のコンパイル設定では Sse2 / Sse41 は Scalar と同じ順序の演算でビット単位で一致します。ただし -ffp-contract=fast や
        // -march で FMA を有効にした場合はコンパイラが Scalar 側の a·b + c を融合積和へ縮約するため、ここでは float の数 ULP の差を許容します
        //（Avx2 は常に融合積和です）。
        Check(maxDifference <= 1e-6, "SIMD vector arrays match scalar");
    }
    std::vector<float> wrongSize(count - 1);
    Check(simd::DotArray(a.AsView(), b.AsView(), wrongSize) == false, "DotArray rejects size mismatch");
    simd::SoAVector3Array inconsistent = a;
    inconsistent.m_Y.pop_back();
    Check(simd::NormalizeArray(inconsistent.AsView(), a.AsSpan()) == false, "NormalizeArray rejects inconsistent SoA");

    // 4×4 行列の積を素朴な3重ループと比べます（入力が小さな整数なので厳密に一致します）。
    float left[16];
    float right[16];
    for (int i = 0; i < 16; ++i)
    {
        left[i] = static_cast<float>(i - 7);
        right[i] = static_cast<float>((i * 5) % 11 - 4);
    }
    float product[16];
    simd::MultiplyMatrix4(left, right, product);
    bool isExact = true;
    for (int row = 0; row < 4; ++row)
    {
        for (int column = 0; column < 4; ++column)
        {
            float sum = 0;
            for (int k = 0; k < 4; ++k)
            {
                sum += left[row * 4 + k] * right[k * 4 + column];
            }
            isExact = isExact && (sum == product[row * 4 + column]);
        }
    }
    Check(isExact == true, "MultiplyMatrix4");
    simd::MultiplyMatrix4(left, right, left);
    Check(std::equal(left, left + 16, product) == true, "MultiplyMatrix4 in place");
}

void TestSimdLayout()
{
    std::vector<DenseVector<float, 3>> aos;
    for (int i = 0; i < 11; ++i)
    {
        aos.push_back(DenseVector<float, 3>{static_cast<float>(i), static_cast<float>(i * 10), static_cast<float>(-i)});
    }
    const simd::SoAVector3Array soa = simd::ToSoA(aos);
    Check(soa.GetCount() == 11 && soa.m_Y[4] == 40.0f && soa.m_Z[10] == -10.0f, "AoS to SoA");
    Check(simd::ToAoS(soa.AsView()) == aos, "SoA to AoS round trip");
    const auto blocks4 = simd::ToAoSoA<4>(aos);
    Check(blocks4.size() == 3 && blocks4[1].m_X[2] == 6.0f && blocks4[2].m_Y[3] == 0.0f, "AoS to AoSoA<4> with zero padding");
    Check(alignof(simd::AoSoAVector3Block<8>) == 32 && sizeof(simd::AoSoAVector3Block<4>) == 48, "AoSoA block alignment");
    Check(simd::FromAoSoA<4>(blocks4, 11) == aos, "AoSoA<4> round trip");
    const auto blocks8 = simd::ToAoSoA<8>(aos);
    Check(simd::FromAoSoA<8>(blocks8, 100).size() == 16, "FromAoSoA clamps to capacity");
}

// ===== Phase 37: 高精度・決定論的数学 =====
void TestDoubleWord()
{
    // 誤差なし変換。
    const ErrorFreeResult<double> sum = TwoSum(1.0, 1e-17);
    Check(sum.m_Value == 1.0 && sum.m_Error == 1e-17, "TwoSum");
    const ErrorFreeResult<double> product = TwoProduct(1.0 + std::ldexp(1.0, -30), 1.0 + std::ldexp(1.0, -30));
    Check(product.m_Value == 1.0 + std::ldexp(1.0, -29) && product.m_Error == std::ldexp(1.0, -60), "TwoProduct");
    Check(FastTwoSum(1.0, 1e-17).m_Error == 1e-17, "FastTwoSum");

    // 四則演算: (1/3)·3 = 1、√2² = 2 を double-word の精度で確認します。
    const DoubleDouble third = DoubleDouble::FromValue(1.0) / DoubleDouble::FromValue(3.0);
    Check(std::abs((third * 3.0 - 1.0).m_High) <= 1e-31, "DoubleDouble division");
    Check(std::abs((third - DoubleDouble{0.3333333333333333, 1.850371707708594e-17}).m_High) <= 1e-32, "DoubleDouble 1/3 value");
    const DoubleDouble root2 = Sqrt(DoubleDouble::FromValue(2.0));
    Check(std::abs((root2 * root2 - 2.0).m_High) <= 1e-31, "DoubleDouble sqrt");
    Check(std::isnan(Sqrt(DoubleDouble::FromValue(-1.0)).m_High) == true && Sqrt(DoubleDouble{}).m_High == 0.0, "DoubleDouble sqrt special");
    Check(DoubleDouble::FromValue(1.0) < DoubleDouble{1.0, 1e-20} && (DoubleDouble{1.0, -1e-20} < DoubleDouble::FromValue(1.0)), "DoubleDouble compare");
    Check(Abs(DoubleDouble{-2.0, 1e-17}).m_High == 2.0 && Abs(DoubleDouble{-2.0, 1e-17}).m_Low == -1e-17, "DoubleDouble abs");
    // 単精度の float-float でも約 2 倍の精度になります（1/3 の誤差が float の ε² 程度）。
    const FloatFloat thirdFloat = FloatFloat::FromValue(1.0f) / FloatFloat::FromValue(3.0f);
    Check(std::abs(static_cast<double>(thirdFloat.m_High) + static_cast<double>(thirdFloat.m_Low) - 1.0 / 3.0) <= 1e-14, "FloatFloat division");

    // 初等関数を mpmath（400 ビット）の参照値と比べます。
    struct Reference
    {
        double m_X;
        double m_High;
        double m_Low;
    };
    const Reference expReferences[] = {
        {1.0, 2.718281828459045, 1.4456468917292502e-16},
        {-3.5, 0.0301973834223185, -1.2760102183793106e-19},
        {20.0, 485165195.4097903, 4.880277289790406e-10},
        {0.001, 1.0010005001667084, -4.290842058948394e-17},
        {100.0, 2.6881171418161356e+43, -1.6101271449201627e+27},
    };
    for (const Reference& reference : expReferences)
    {
        Check(DoubleWordRelativeError(Exp(DoubleDouble::FromValue(reference.m_X)), reference.m_High, reference.m_Low) <= 1e-30, "DoubleDouble exp");
    }
    const Reference logReferences[] = {
        {2.0, 0.6931471805599453, 2.3190468138462996e-17},
        {0.1, -2.3025850929940455, -1.7150243628057985e-16},
        {1e-10, -23.025850929940457, 4.3083158129749673e-16},
        {12345.678, 9.421061321291832, -1.9085650743481053e-16},
    };
    for (const Reference& reference : logReferences)
    {
        Check(DoubleWordRelativeError(Log(DoubleDouble::FromValue(reference.m_X)), reference.m_High, reference.m_Low) <= 1e-30, "DoubleDouble log");
    }
    const Reference sinReferences[] = {
        {1.0, 0.8414709848078965, 1.776845092935536e-18},
        {3.0, 0.1411200080598672, 8.577269787017502e-18},
        {100.0, -0.5063656411097588, -3.050947053792115e-18},
        {12345.678, -0.7040813137533816, -1.9646969196301474e-17},
        {-0.5, -0.479425538604203, 5.103969860556013e-18},
    };
    const Reference cosReferences[] = {
        {1.0, 0.5403023058681398, -4.760954612604417e-17},
        {3.0, -0.9899924966004454, -4.2060261566099734e-17},
        {100.0, 0.8623188722876839, 4.334809858136501e-17},
        {12345.678, 0.7101193587160628, -2.4815747415365305e-17},
        {-0.5, 0.8775825618903728, -4.2623149864279997e-17},
    };
    for (const Reference& reference : sinReferences)
    {
        // |x| が大きいほど double-word の π/2 による還元誤差（約 |k|·2^-107）が増えるため、許容誤差は 1e-28 です（x = 12345.678 で約 1e-29）。
        Check(DoubleWordRelativeError(Sin(DoubleDouble::FromValue(reference.m_X)), reference.m_High, reference.m_Low) <= 1e-28, "DoubleDouble sin");
    }
    for (const Reference& reference : cosReferences)
    {
        Check(DoubleWordRelativeError(Cos(DoubleDouble::FromValue(reference.m_X)), reference.m_High, reference.m_Low) <= 1e-28, "DoubleDouble cos");
    }
    Check(std::isinf(Exp(DoubleDouble::FromValue(1000.0)).m_High) == true && Exp(DoubleDouble::FromValue(-1000.0)).m_High == 0.0, "DoubleDouble exp limits");
    Check(std::isnan(Log(DoubleDouble::FromValue(-1.0)).m_High) == true && std::isinf(Log(DoubleDouble{}).m_High) == true, "DoubleDouble log special");
}

void TestCompensated()
{
    // 1e16 + 1 - 1e16 は double の素朴な総和では 0 になりますが、補償内積は厳密な 1 を返します。
    const std::vector<double> a{1e16, 1.0, -1e16};
    const std::vector<double> b{1.0, 1.0, 1.0};
    Check(CompensatedDot<double>(a, b) == 1.0, "CompensatedDot cancellation");
    Check(CompensatedDot<double>(std::vector<double>{}, b) == 0.0, "CompensatedDot empty");
    // (x - 1)^7 を展開した多項式を x = 1.0001 の近くで評価します。Horner は桁落ちで相対誤差が 1 を超えますが、
    // 補償 Horner は約 u·|p| + γ²·Σ|c|·|x|^i の精度になります。x - 1 は Sterbenz の補題により厳密なので、参照値 (x - 1)^7 は正確です。
    const std::vector<double> expanded{-1, 7, -21, 35, -35, 21, -7, 1};
    const double x = 1.0001;
    const double exact = std::pow(x - 1.0, 7);
    const double compensated = CompensatedHorner<double>(expanded, x);
    const double naive = EvaluatePolynomial<double>(expanded, x);
    Check(std::abs(compensated - exact) <= 1e-30, "CompensatedHorner accuracy");
    Check(std::abs(naive - exact) > 1e-20, "naive Horner suffers cancellation (test is meaningful)");
}

void TestArgumentReduction()
{
    // 参照値は mpmath（3500 ビット精度）で x - k·π/2 を計算したものです。6381956970095103·2^797 は
    // double の中で π/2 の倍数に最も近い既知の最悪ケースで、余りは約 4.687e-19 です。
    struct Reference
    {
        double m_X;
        int m_Quadrant;
        double m_High;
        double m_Low;
    };
    const Reference references[] = {
        {1.0, 1, -0.5707963267948967, 4.9789962505147994e-17},
        {10.0, 2, 0.5752220392306203, -3.4327132356658994e-17},
        {100000.0, 2, -0.035756416708573505, 2.243344863029369e-19},
        {1000000.0, 0, -0.357564167085735, -2.5512230752599545e-17},
        {1647099.0, 0, -0.3291652855174071, -1.1076107309665409e-17},
        {1e+22, 3, 0.5506189342358097, -7.985621383147488e-18},
        {-1e+22, 1, -0.5506189342358097, 7.985621383147488e-18},
        {3000000000000000.0, 0, 0.045909044030751314, 2.548908319079228e-18},
        {1e+300, 3, -0.613076157357336, 1.2100878101071674e-17},
        {-7.5e+200, 0, 0.4737601496837231, 4.912079744478515e-18},
        {1.7976931348623157e+308, 2, -0.004961975150787273, -3.656438180407946e-19},
        {5.319372648326541e+255, 1, 4.687165924254628e-19, -4.3720557429382733e-36},
        {1.322777375571447e+301, 3, 0.4553503148120003, -3.9359758473870115e-18},
    };
    for (const Reference& reference : references)
    {
        const ReducedArgument payneHanek = ReduceArgumentPayneHanek(reference.m_X);
        Check(payneHanek.m_Quadrant == reference.m_Quadrant, "Payne-Hanek quadrant");
        Check(DoubleWordRelativeError(payneHanek.m_Remainder, reference.m_High, reference.m_Low) <= 1e-28, "Payne-Hanek remainder");
        if (std::abs(reference.m_X) <= CodyWaiteReductionMaxInput)
        {
            const ReducedArgument codyWaite = ReduceArgumentCodyWaite(reference.m_X);
            Check(codyWaite.m_Quadrant == reference.m_Quadrant, "Cody-Waite quadrant");
            Check(DoubleWordRelativeError(codyWaite.m_Remainder, reference.m_High, reference.m_Low) <= 1e-26, "Cody-Waite remainder");
        }
    }
    // Cody–Waite の範囲内で両方式が一致すること（乱数 1 万点）。
    std::mt19937_64 random(RandomSeed);
    std::uniform_real_distribution<double> distribution(-CodyWaiteReductionMaxInput, CodyWaiteReductionMaxInput);
    bool isConsistent = true;
    for (int i = 0; i < 10000; ++i)
    {
        const double x = distribution(random);
        const ReducedArgument a = ReduceArgumentCodyWaite(x);
        const ReducedArgument b = ReduceArgumentPayneHanek(x);
        const double difference = std::abs((a.m_Remainder - b.m_Remainder).m_High);
        isConsistent = isConsistent && a.m_Quadrant == b.m_Quadrant && difference <= 1e-25 * std::max(1e-3, std::abs(b.m_Remainder.m_High));
    }
    Check(isConsistent == true, "Cody-Waite and Payne-Hanek agree");
    Check(ReduceArgumentPayneHanek(0.5).m_Remainder.m_High == 0.5 && ReduceArgumentPayneHanek(-0.0).m_Quadrant == 0, "Payne-Hanek small input");
    Check(std::isnan(ReduceArgument(std::numeric_limits<double>::infinity()).m_Remainder.m_High) == true, "ReduceArgument infinity");
    Check(std::isnan(ReduceArgumentCodyWaite(1e7).m_Remainder.m_High) == true, "Cody-Waite rejects out of range");
    Check(ReduceArgument(1e22).m_Quadrant == 3, "ReduceArgument selects Payne-Hanek");
}

void TestRobustPredicates()
{
    // Kettner ほか "Classroom examples of robustness problems in geometric computations"（2008）の形の入力です。
    // q = (12, 12)、r = (24, 24) は直線 y = x 上にあり、p = (0.5 + i·u, 0.5 + j·u)（u = 2^-53）の向きの厳密な符号は sign(j - i) です。
    // double の素朴な行列式はこの格子の一部で符号を誤ります。
    const double u = std::ldexp(1.0, -53);
    const DenseVector<double, 2> q{12.0, 12.0};
    const DenseVector<double, 2> r{24.0, 24.0};
    int wrongCount = 0;
    int naiveWrongCount = 0;
    for (int i = 0; i < 256; ++i)
    {
        for (int j = 0; j < 256; ++j)
        {
            const DenseVector<double, 2> p{0.5 + i * u, 0.5 + j * u};
            const int expected = (j > i) ? 1 : ((j < i) ? -1 : 0);
            if (Orient2DSign(p, q, r) != expected)
            {
                ++wrongCount;
            }
            const double naive = (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0]);
            const int naiveSign = naive > 0 ? 1 : (naive < 0 ? -1 : 0);
            if (naiveSign != expected)
            {
                ++naiveWrongCount;
            }
        }
    }
    Check(wrongCount == 0, "Orient2DSign exact on classroom grid");
    Check(naiveWrongCount > 0, "naive orientation fails on classroom grid (test is meaningful)");
    Check(Orient2DSign({0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}) == 1 && Orient2DSign({0.0, 0.0}, {0.0, 1.0}, {1.0, 0.0}) == -1, "Orient2DSign simple");

    // 平面 z = x 上の 3 点と、d = (0.5 + i·u, 0.3, 0.5 + j·u) の向き。符号は sign(j - i) に平面の向きの符号を掛けたものです。
    const DenseVector<double, 3> a{12.0, 3.0, 12.0};
    const DenseVector<double, 3> b{24.0, 7.0, 24.0};
    const DenseVector<double, 3> c{18.0, -5.0, 18.0};
    const int above = Orient3DSign(a, b, c, DenseVector<double, 3>{0.0, 0.0, 1.0});
    Check(above != 0, "Orient3DSign reference side");
    int wrong3D = 0;
    for (int i = 0; i < 64; ++i)
    {
        for (int j = 0; j < 64; ++j)
        {
            const DenseVector<double, 3> d{0.5 + i * u, 0.3, 0.5 + j * u};
            const int expected = (j > i) ? above : ((j < i) ? -above : 0);
            if (Orient3DSign(a, b, c, d) != expected)
            {
                ++wrong3D;
            }
        }
    }
    Check(wrong3D == 0, "Orient3DSign exact near plane");
    // 符号規約は MathPredicate.h の Orient3D（列ベクトル b - a, c - a, d - a の行列式）と同じです。
    Check(Orient3DSign({0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}) == 1, "Orient3DSign convention");

    // 中心 (1e6, 1e6)、半径 1 の円上の 3 点（反時計回り）と、円周から 2^-33（1e6 付近の 1 ULP）だけ内側・外側の点。
    const DenseVector<double, 2> c0{1e6 + 1.0, 1e6};
    const DenseVector<double, 2> c1{1e6, 1e6 + 1.0};
    const DenseVector<double, 2> c2{1e6 - 1.0, 1e6};
    const double ulp = std::ldexp(1.0, -33);
    Check(InCircleSign(c0, c1, c2, DenseVector<double, 2>{1e6, 1e6 - 1.0}) == 0, "InCircleSign on circle");
    Check(InCircleSign(c0, c1, c2, DenseVector<double, 2>{1e6, 1e6 - 1.0 + ulp}) == 1, "InCircleSign inside by 1 ulp");
    Check(InCircleSign(c0, c1, c2, DenseVector<double, 2>{1e6, 1e6 - 1.0 - ulp}) == -1, "InCircleSign outside by 1 ulp");
    Check(InCircleSign(c0, c2, c1, DenseVector<double, 2>{1e6, 1e6}) == -1, "InCircleSign clockwise flips sign");
}

// ComputeDeterminismHash の記録値です（TestDeterministicTrigonometry のコメントを参照）。
constexpr std::uint64_t ExpectedHash16 = 0xa52a1a26568b554dull;
constexpr std::uint64_t ExpectedHash32 = 0x25fed4aa0ddb4b97ull;

// FNV-1a（64 ビット）で raw 値の列をまとめ、決定論の確認に使います。
std::uint64_t HashRaw(std::uint64_t hash, std::uint64_t value)
{
    for (int i = 0; i < 8; ++i)
    {
        hash ^= (value >> (i * 8)) & 0xFFu;
        hash *= 1099511628211ull;
    }
    return hash;
}

template<class TFixed>
std::uint64_t ComputeDeterminismHash()
{
    // 入力は raw の整数から作り、浮動小数点演算を一切使いません。
    std::uint64_t hash = 14695981039346656037ull;
    std::uint64_t state = 88172645463325252ull;
    for (int i = 0; i < 4096; ++i)
    {
        // xorshift64 で raw 値を作ります（標準ライブラリの乱数分布に依存しないため）。
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        using Storage = typename TFixed::Storage;
        const Storage rawA = static_cast<Storage>(static_cast<std::make_unsigned_t<Storage>>(state));
        const Storage rawB = static_cast<Storage>(static_cast<std::make_unsigned_t<Storage>>(state >> 7));
        const TFixed x = TFixed::FromRaw(static_cast<Storage>(rawA >> 4));
        const TFixed y = TFixed::FromRaw(static_cast<Storage>(rawB >> 4));
        const auto sinCos = DeterministicSinCos(x);
        hash = HashRaw(hash, static_cast<std::uint64_t>(sinCos.m_Sin.m_Raw));
        hash = HashRaw(hash, static_cast<std::uint64_t>(sinCos.m_Cos.m_Raw));
        hash = HashRaw(hash, static_cast<std::uint64_t>(DeterministicAtan2(y, x).m_Raw));
        hash = HashRaw(hash, static_cast<std::uint64_t>((x * y).m_Raw));
        hash = HashRaw(hash, static_cast<std::uint64_t>((x / y).m_Raw));
        hash = HashRaw(hash, static_cast<std::uint64_t>(Sqrt(Abs(x)).m_Raw));
    }
    return hash;
}

void TestFixedPoint()
{
    // 2 の冪の和の値は誤差なく表せるため、積・商は厳密に比較できます。
    Check((Fixed16_16::FromDouble(1.5) * Fixed16_16::FromDouble(2.25)).ToDouble() == 3.375, "Fixed16_16 multiply");
    Check((Fixed16_16::FromDouble(-1.5) * Fixed16_16::FromDouble(2.25)).ToDouble() == -3.375, "Fixed16_16 multiply negative");
    Check((Fixed16_16::FromDouble(3.375) / Fixed16_16::FromDouble(1.5)).ToDouble() == 2.25, "Fixed16_16 divide");
    // 1/3 = 21845.33.../65536 → raw 21845（最近接）。0.5 LSB はちょうど中間なので 0 から遠い方へ丸めます。
    Check((Fixed16_16::FromInt(1) / Fixed16_16::FromInt(3)).m_Raw == 21845, "Fixed16_16 1/3 rounding");
    Check((Fixed16_16::FromRaw(1) * Fixed16_16::FromRaw(32768)).m_Raw == 1 && (Fixed16_16::FromRaw(-1) * Fixed16_16::FromRaw(32768)).m_Raw == -1, "Fixed16_16 multiply rounds half away from zero");
    Check((Fixed16_16::FromInt(2) / Fixed16_16::FromRaw(131072 * 2 + 1)).m_Raw == 32768, "Fixed16_16 divide rounding");
    // 折り返し・0 除算・飽和。
    Check(Fixed16_16::Max() + Fixed16_16::FromRaw(1) == Fixed16_16::Min(), "Fixed16_16 add wraps");
    Check(Fixed16_16::FromInt(1) / Fixed16_16{} == Fixed16_16::Max() && Fixed16_16::FromInt(-1) / Fixed16_16{} == Fixed16_16::Min() && Fixed16_16{} / Fixed16_16{} == Fixed16_16{}, "Fixed16_16 divide by zero");
    Check(Fixed16_16::FromDouble(1e10) == Fixed16_16::Max() && Fixed16_16::FromDouble(-1e10) == Fixed16_16::Min() && Fixed16_16::FromDouble(std::numeric_limits<double>::quiet_NaN()) == Fixed16_16{}, "Fixed16_16 FromDouble saturates");
    Check(Fixed16_16::FromDouble(0.49999999999999994 / 65536.0).m_Raw == 0 && Fixed16_16::FromDouble(-0.5 / 65536.0).m_Raw == -1, "Fixed16_16 FromDouble rounding");
    Check(Fixed16_16::FromDouble(-2.5).FloorToInt() == -3 && Fixed16_16::FromDouble(2.5).FloorToInt() == 2, "Fixed16_16 FloorToInt");
    // √2·2^16 = 92681.9... → raw 92681（切り捨て）。
    Check(Sqrt(Fixed16_16::FromInt(2)).m_Raw == 92681 && Sqrt(Fixed16_16::FromInt(-4)) == Fixed16_16{}, "Fixed16_16 sqrt");
    Check(Abs(Fixed16_16::FromInt(-3)) == Fixed16_16::FromInt(3) && Fixed16_16::FromInt(-3) < Fixed16_16::FromInt(2), "Fixed16_16 abs and compare");
    // Q32.32 は 128 ビットの中間値を使います。
    // Q32.32 の整数部は ±2^31 なので、積・商がその範囲に収まる値で確認します（比較値は入力を量子化した後の値から計算）。
    const Fixed32_32 big = Fixed32_32::FromDouble(12345.678);
    const Fixed32_32 small = Fixed32_32::FromDouble(0.001);
    Check(Near((big * big).ToDouble(), big.ToDouble() * big.ToDouble(), 1e-6), "Fixed32_32 multiply");
    Check(Near((big / small).ToDouble(), big.ToDouble() / small.ToDouble(), 1e-6), "Fixed32_32 divide");
    Check(Near(Sqrt(Fixed32_32::FromInt(2)).ToDouble(), 1.4142135623730951, 3e-10), "Fixed32_32 sqrt");
    // 64 ビット最小値でも Magnitude があふれないこと。
    Check((Fixed32_32::Min() / Fixed32_32::FromInt(-1)).m_Raw == std::numeric_limits<std::int64_t>::min(), "Fixed32_32 min divided by -1 wraps");

    // 乗除算と平方根の誤差（乱数入力、double で計算した値との比較）。
    std::mt19937_64 random(RandomSeed);
    std::uniform_real_distribution<double> distribution(-100.0, 100.0);
    double multiplyError16 = 0;
    double multiplyError32 = 0;
    for (int i = 0; i < 20000; ++i)
    {
        const double a = distribution(random);
        const double b = distribution(random);
        const Fixed16_16 a16 = Fixed16_16::FromDouble(a);
        const Fixed16_16 b16 = Fixed16_16::FromDouble(b);
        multiplyError16 = std::max(multiplyError16, std::abs((a16 * b16).ToDouble() - a16.ToDouble() * b16.ToDouble()));
        const Fixed32_32 a32 = Fixed32_32::FromDouble(a);
        const Fixed32_32 b32 = Fixed32_32::FromDouble(b);
        multiplyError32 = std::max(multiplyError32, std::abs((a32 * b32).ToDouble() - a32.ToDouble() * b32.ToDouble()));
    }
    // 乗算は 0.5 LSB 以内（Q32.32 は double の比較値自体の丸め 2^-40 程度を含みます）。
    Check(multiplyError16 <= std::ldexp(1.0, -17) && multiplyError32 <= std::ldexp(1.0, -33) + 1e-11, "FixedPoint multiply within half LSB");
}

void TestDeterministicTrigonometry()
{
    std::mt19937_64 random(RandomSeed);
    std::uniform_real_distribution<double> angles(-1000.0, 1000.0);
    std::uniform_real_distribution<double> coordinates(-100.0, 100.0);
    double sin16 = 0;
    double atan16 = 0;
    double sin32 = 0;
    double atan32 = 0;
    for (int i = 0; i < 100000; ++i)
    {
        const Fixed16_16 angle16 = Fixed16_16::FromDouble(angles(random));
        const auto sinCos16 = DeterministicSinCos(angle16);
        sin16 = std::max({sin16, std::abs(sinCos16.m_Sin.ToDouble() - std::sin(angle16.ToDouble())), std::abs(sinCos16.m_Cos.ToDouble() - std::cos(angle16.ToDouble()))});
        const Fixed32_32 angle32 = Fixed32_32::FromDouble(angles(random));
        const auto sinCos32 = DeterministicSinCos(angle32);
        sin32 = std::max({sin32, std::abs(sinCos32.m_Sin.ToDouble() - std::sin(angle32.ToDouble())), std::abs(sinCos32.m_Cos.ToDouble() - std::cos(angle32.ToDouble()))});
        const Fixed16_16 y16 = Fixed16_16::FromDouble(coordinates(random));
        const Fixed16_16 x16 = Fixed16_16::FromDouble(coordinates(random));
        atan16 = std::max(atan16, std::abs(DeterministicAtan2(y16, x16).ToDouble() - std::atan2(y16.ToDouble(), x16.ToDouble())));
        const Fixed32_32 y32 = Fixed32_32::FromDouble(coordinates(random));
        const Fixed32_32 x32 = Fixed32_32::FromDouble(coordinates(random));
        atan32 = std::max(atan32, std::abs(DeterministicAtan2(y32, x32).ToDouble() - std::atan2(y32.ToDouble(), x32.ToDouble())));
    }
    Check(sin16 <= 8e-6 && atan16 <= 8e-6, "DeterministicSinCos/Atan2 Q16.16 accuracy");
    Check(sin32 <= 3e-9 && atan32 <= 2e-10, "DeterministicSinCos/Atan2 Q32.32 accuracy");
    Check(DeterministicAtan2(Fixed16_16{}, Fixed16_16{}) == Fixed16_16{}, "DeterministicAtan2 origin");
    Check(DeterministicAtan2(Fixed32_32{}, Fixed32_32::FromInt(-1)).m_Raw > 0 && Near(DeterministicAtan2(Fixed32_32{}, Fixed32_32::FromInt(-1)).ToDouble(), 3.141592653589793, 1e-9), "DeterministicAtan2 negative x axis is +pi");
    Check(Near(DeterministicAtan2(Fixed32_32::FromInt(-1), Fixed32_32{}).ToDouble(), -1.5707963267948966, 1e-9), "DeterministicAtan2 negative y axis");
    Check(DeterministicSin(Fixed16_16{}) == Fixed16_16{} && DeterministicCos(Fixed16_16{}) == Fixed16_16::FromInt(1), "DeterministicSin/Cos at zero");

    // 決定論: 浮動小数点を使わない入力で計算した結果のハッシュが、どの丸めモードでも同じで、記録済みの値と一致すること。
    // 記録値は g++ 13 / clang++ 18（-O0 / -O2、-ffp-contract=off / fast、-mfma の有無）で同じになることを確認した値です。
    const std::uint64_t hash16 = ComputeDeterminismHash<Fixed16_16>();
    const std::uint64_t hash32 = ComputeDeterminismHash<Fixed32_32>();
    const int roundingModes[] = {FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO, FE_TONEAREST};
    for (const int mode : roundingModes)
    {
        std::fesetround(mode);
        Check(ComputeDeterminismHash<Fixed16_16>() == hash16 && ComputeDeterminismHash<Fixed32_32>() == hash32, "FixedPoint results do not depend on rounding mode");
    }
    std::fesetround(FE_TONEAREST);
    std::printf("MathStage8: determinism hash Q16.16 %016llx, Q32.32 %016llx\n", static_cast<unsigned long long>(hash16), static_cast<unsigned long long>(hash32));
    Check(hash16 == ExpectedHash16 && hash32 == ExpectedHash32, "FixedPoint determinism hash");
}

// ===== Phase 38: 誤差指標 =====
void TestErrorMetrics()
{
    Check(AbsoluteError(1.5, 1.25) == 0.25 && RelativeError(1.5, 1.25) == 0.2 && std::isinf(RelativeError(0.5, 0.0)) == true, "absolute and relative error (MathNumeric)");
    Check(UlpError(1.0f, std::nextafter(std::nextafter(1.0f, 2.0f), 2.0f)) == std::optional<std::uint64_t>(2) && UlpError(-0.0, 0.0) == std::optional<std::uint64_t>(0), "ULP error");
    Check(UlpError(1.0, std::numeric_limits<double>::infinity()).has_value() == false, "ULP error non-finite");
    const std::vector<double> approximations{1.0, 2.0, 3.0};
    const std::vector<double> references{1.0, 2.0, 5.0};
    Check(RmsError<double>(approximations, references) == std::optional<double>(std::sqrt(4.0 / 3.0)), "RMS error");
    Check(RmsError<double>(approximations, std::vector<double>{1.0}).has_value() == false, "RMS error size mismatch");

    // 同じ関数どうしは誤差 0、NaN どうし・同じ無限大は一致として数えます。
    const std::vector<double> inputs{-1.0, 0.0, 2.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()};
    const ErrorSummary<double> identity = MeasureError<double>([](double x) { return std::exp(x); }, [](double x) { return std::exp(x); }, inputs);
    Check(identity.m_SampleCount == 5 && identity.m_MaxAbsoluteError == 0 && identity.m_MaxUlpError == 0 && identity.m_NonFiniteMismatchCount == 0, "MeasureError identity");
    // fast::FastSin（float）を double の sin と比べます。
    const ErrorSummary<float> summary = MeasureErrorOnGrid<float>([](float x) { return fast::FastSin(x); }, [](float x) { return std::sin(static_cast<double>(x)); }, -10.0f, 10.0f, 10001);
    Check(summary.m_SampleCount == 10001 && summary.m_MaxAbsoluteError > 0 && summary.m_MaxAbsoluteError <= 1.5e-7f, "MeasureErrorOnGrid FastSin");
    Check(summary.m_MaxUlpError >= 1 && summary.m_RmsError <= summary.m_MaxAbsoluteError, "MeasureError ULP and RMS");
    const ErrorSummary<double> mismatch = MeasureError<double>([](double) { return std::numeric_limits<double>::infinity(); }, [](double) { return 1.0; }, inputs);
    Check(mismatch.m_NonFiniteMismatchCount == 5 && mismatch.m_SampleCount == 0, "MeasureError non-finite mismatch");

    // 合成台形則の誤差は O(h²)、Simpson 則は O(h⁴) です（∫_0^1 exp = e - 1）。
    const auto trapezoid = [](int n)
    {
        const double h = 1.0 / n;
        double sum = 0.5 * (std::exp(0.0) + std::exp(1.0));
        for (int i = 1; i < n; ++i)
        {
            sum += std::exp(i * h);
        }
        return std::abs(sum * h - (std::exp(1.0) - 1.0));
    };
    const auto order = ConvergenceOrder(trapezoid(16), trapezoid(32), 2.0);
    Check(order.has_value() == true && Near(*order, 2.0, 0.01), "ConvergenceOrder trapezoid");
    const std::vector<double> steps{0.1, 0.05, 0.025, 0.0125};
    std::vector<double> errors;
    for (const double h : steps)
    {
        errors.push_back(3.0 * h * h * h * h);
    }
    const auto estimated = EstimateConvergenceOrder<double>(steps, errors);
    Check(estimated.has_value() == true && Near(*estimated, 4.0, 1e-12), "EstimateConvergenceOrder");
    Check(ConvergenceOrder(0.0, 1.0, 2.0).has_value() == false && EstimateConvergenceOrder<double>(std::vector<double>{1.0}, std::vector<double>{1.0}).has_value() == false, "convergence order invalid input");
}
}

int main()
{
    TestPolynomialEvaluation();
    TestChebyshev();
    TestPade();
    TestRemez();
    TestFastMathErrors<float>(1.5e-7, 3e-7, 3.5e-7, 1.5e-7, 1.5e-7, 2e-7, 2e-7);
    TestFastMathErrors<double>(3e-9, 5e-9, 1.5e-8, 2.5e-9, 2e-9, 5e-11, 5e-11);
    TestFastMathSpecialValues();
    TestCpuFeatures();
    TestFloat4();
#if RAVEN_SIMD_X86
    if (simd::ResolveSimdLevel(simd::SimdLevel::Avx2) == simd::SimdLevel::Avx2)
    {
        TestFloat8Avx2();
    }
#endif
    TestSimdUnaryArrays();
    TestSimdVectorArrays();
    TestSimdLayout();
    TestDoubleWord();
    TestCompensated();
    TestArgumentReduction();
    TestRobustPredicates();
    TestFixedPoint();
    TestDeterministicTrigonometry();
    TestErrorMetrics();
    if (g_FailureCount != 0)
    {
        std::fprintf(stderr, "MathStage8Tests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("MathStage8Tests passed\n");
    return 0;
}
