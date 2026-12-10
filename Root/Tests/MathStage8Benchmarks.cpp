// Math Stage 8 の総合精度検証・ベンチマーク（Phase 38）です。合否判定は行わず、計測結果を表示します（正しさは MathStage8Tests で確認します）。
// ビルド: MathStage8Tests と同じ .cpp（CpuFeatures / SimdDispatch / SimdLayout / ArgumentReduction / RobustPredicate）をリンクします。
// 性能の数値は Release 相当の最適化（-O2 / /O2）でビルドした場合だけ意味があります。表示されるコンパイラ・最適化・CPU の条件と合わせて記録してください。
// 計測はシングルスレッドで、他のプロセスの負荷や CPU の周波数変動の影響を受けます。各項目は 5 回計測した最小値を表示します。
#include "Raven/Math/Approximation/FastMath.h"
#include "Raven/Math/SIMD/CpuFeatures.h"
#include "Raven/Math/SIMD/SimdDispatch.h"
#include "Raven/Math/SIMD/SimdMath.h"
#include "Raven/Math/Precision/DoubleWord.h"
#include "Raven/Math/Precision/ErrorMetrics.h"
#include "Raven/Math/Deterministic/FixedPoint.h"
#include "Raven/Math/Deterministic/DeterministicTrigonometry.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string_view>
#include <vector>
using namespace Raven::math;

namespace
{
// 計算結果を volatile に書き込み、最適化で計測対象の計算が消えるのを防ぎます。
volatile double g_Sink = 0;

constexpr int RepeatCount = 5;
constexpr std::size_t ArrayLength = 4096;
constexpr int ArrayPasses = 200;
constexpr int ChainLength = 200000;

template<class TFunction>
double MeasureMinimumSeconds(TFunction&& function)
{
    double best = 1e30;
    for (int repeat = 0; repeat < RepeatCount; ++repeat)
    {
        const auto start = std::chrono::steady_clock::now();
        function();
        const auto end = std::chrono::steady_clock::now();
        best = std::min(best, std::chrono::duration<double>(end - start).count());
    }
    return best;
}

void PrintEnvironment()
{
    std::printf("== Environment ==\n");
#if defined(__clang__)
    std::printf("Compiler: clang %s\n", __clang_version__);
#elif defined(__GNUC__)
    std::printf("Compiler: gcc %s\n", __VERSION__);
#elif defined(_MSC_VER)
    std::printf("Compiler: MSVC %d\n", _MSC_FULL_VER);
#endif
#if defined(__OPTIMIZE__) || defined(NDEBUG)
    std::printf("Optimization: enabled (__OPTIMIZE__ or NDEBUG)\n");
#else
    std::printf("Optimization: disabled (performance numbers are not meaningful)\n");
#endif
    const simd::CpuFeatures& features = simd::GetCpuFeatures();
    const std::string_view level = simd::GetSimdLevelName(simd::GetSupportedSimdLevel());
    std::printf("CPU: SSE2 %d, SSE4.1 %d, AVX %d, AVX2 %d, FMA %d / supported level %.*s\n", features.m_HasSse2 ? 1 : 0, features.m_HasSse41 ? 1 : 0, features.m_HasAvx ? 1 : 0, features.m_HasAvx2 ? 1 : 0, features.m_HasFma ? 1 : 0, static_cast<int>(level.size()), level.data());
    std::printf("Input distribution: uniform random (fixed seed), array length %zu, %d passes, best of %d runs\n\n", ArrayLength, ArrayPasses, RepeatCount);
}

// 依存のある連鎖（前の結果を次の入力にする）で 1 回あたりの遅延を測ります。
template<class TFunction>
void ReportLatency(const char* name, TFunction&& function, float start)
{
    const double seconds = MeasureMinimumSeconds([&]()
    {
        // 開始値を volatile 経由で読み、コンパイラが連鎖全体をコンパイル時に計算できないようにします。
        volatile float startValue = start;
        float x = startValue;
        for (int i = 0; i < ChainLength; ++i)
        {
            // 結果を [−1, 1] 付近に保ち、入力が範囲外へ発散しないようにします。
            x = function(x) * 0.5f + 0.25f;
        }
        g_Sink = x;
    });
    std::printf("  latency    %-28s %8.2f ns/call\n", name, seconds * 1e9 / ChainLength);
}

// 独立な要素の配列で 1 要素あたりの処理時間（スループット）を測ります。
template<class TFunction>
void ReportThroughput(const char* name, TFunction&& function, const std::vector<float>& input)
{
    std::vector<float> output(input.size());
    const double seconds = MeasureMinimumSeconds([&]()
    {
        for (int pass = 0; pass < ArrayPasses; ++pass)
        {
            function(input, output);
        }
        g_Sink = output[output.size() / 2];
    });
    std::printf("  throughput %-28s %8.3f ns/element\n", name, seconds * 1e9 / (static_cast<double>(input.size()) * ArrayPasses));
}

template<class TScalar>
void ReportScalarThroughput(const char* name, TScalar&& scalar, const std::vector<float>& input)
{
    ReportThroughput(name, [&](const std::vector<float>& in, std::vector<float>& out)
    {
        for (std::size_t i = 0; i < in.size(); ++i)
        {
            out[i] = scalar(in[i]);
        }
    }, input);
}

using ArrayFunction = bool (*)(std::span<const float>, std::span<float>, simd::SimdLevel);

void ReportSimdLevels(const char* name, ArrayFunction function, const std::vector<float>& input)
{
    const simd::SimdLevel levels[] = {simd::SimdLevel::Scalar, simd::SimdLevel::Sse2, simd::SimdLevel::Sse41, simd::SimdLevel::Avx2};
    for (const simd::SimdLevel level : levels)
    {
        if (simd::ResolveSimdLevel(level) != level)
        {
            continue;
        }
        char label[64];
        const std::string_view levelName = simd::GetSimdLevelName(level);
        std::snprintf(label, sizeof(label), "%s [%.*s]", name, static_cast<int>(levelName.size()), levelName.data());
        ReportThroughput(label, [&](const std::vector<float>& in, std::vector<float>& out)
        {
            function(in, out, level);
        }, input);
    }
}

std::vector<float> MakeInput(float lower, float upper, bool isLogarithmic)
{
    std::mt19937_64 random(20261210);
    std::uniform_real_distribution<float> distribution(lower, upper);
    std::vector<float> values(ArrayLength);
    for (float& value : values)
    {
        value = isLogarithmic == true ? std::exp(distribution(random)) : distribution(random);
    }
    return values;
}

// 誤差の比較: float の標準関数・高速版・SIMD 版を、double-double の高精度参照値（真値に十分近い）と比べます。
void ReportAccuracy(const char* name, ArrayFunction simdFunction, float (*fastFunction)(float), float (*standardFunction)(float), DoubleDouble (*reference)(const DoubleDouble&), const std::vector<float>& input)
{
    std::vector<float> simdOutput(input.size());
    simdFunction(input, simdOutput, simd::GetSupportedSimdLevel());
    std::size_t index = 0;
    const auto referenceValue = [&](float x)
    {
        return reference(DoubleDouble::FromValue(static_cast<double>(x))).ToValue();
    };
    const ErrorSummary<float> standard = MeasureError<float>(standardFunction, referenceValue, input);
    const ErrorSummary<float> fastSummary = MeasureError<float>(fastFunction, referenceValue, input);
    const ErrorSummary<float> simdSummary = MeasureError<float>([&](float) { return simdOutput[index++]; }, referenceValue, input);
    // 最大 ULP 誤差と最大相対誤差です（exp の結果は桁が大きく変わるため、絶対誤差ではなく相対誤差で比べます）。
    std::printf("  accuracy   %-10s std: %u ulp (rel %.2e)  fast: %u ulp (rel %.2e)  simd: %u ulp (rel %.2e)\n", name, static_cast<unsigned>(standard.m_MaxUlpError), standard.m_MaxRelativeError, static_cast<unsigned>(fastSummary.m_MaxUlpError), fastSummary.m_MaxRelativeError, static_cast<unsigned>(simdSummary.m_MaxUlpError), simdSummary.m_MaxRelativeError);
}

float StandardSin(float x)
{
    return std::sin(x);
}

float StandardExp(float x)
{
    return std::exp(x);
}

float StandardLog(float x)
{
    return std::log(x);
}

float FastSinFloat(float x)
{
    return fast::FastSin(x);
}

float FastExpFloat(float x)
{
    return fast::FastExp(x);
}

float FastLogFloat(float x)
{
    return fast::FastLog(x);
}

DoubleDouble ReferenceSin(const DoubleDouble& x)
{
    return Sin(x);
}

DoubleDouble ReferenceExp(const DoubleDouble& x)
{
    return Exp(x);
}

DoubleDouble ReferenceLog(const DoubleDouble& x)
{
    return Log(x);
}

void BenchmarkElementaryFunctions()
{
    std::printf("== Elementary functions (float) ==\n");
    const std::vector<float> trigInput = MakeInput(-100.0f, 100.0f, false);
    const std::vector<float> expInput = MakeInput(-80.0f, 80.0f, false);
    const std::vector<float> logInput = MakeInput(-80.0f, 80.0f, true);
    const std::vector<float> positiveInput = MakeInput(-30.0f, 30.0f, true);
    ReportLatency("std::sin", [](float x) { return std::sin(x); }, 0.3f);
    ReportLatency("fast::FastSin", [](float x) { return fast::FastSin(x); }, 0.3f);
    ReportScalarThroughput("std::sin", [](float x) { return std::sin(x); }, trigInput);
    ReportSimdLevels("SinArray", &simd::SinArray, trigInput);
    ReportAccuracy("sin", &simd::SinArray, &FastSinFloat, &StandardSin, &ReferenceSin, trigInput);
    ReportLatency("std::exp", [](float x) { return std::exp(x - 2.0f); }, 0.3f);
    ReportLatency("fast::FastExp", [](float x) { return fast::FastExp(x - 2.0f); }, 0.3f);
    ReportScalarThroughput("std::exp", [](float x) { return std::exp(x); }, expInput);
    ReportSimdLevels("ExpArray", &simd::ExpArray, expInput);
    ReportAccuracy("exp", &simd::ExpArray, &FastExpFloat, &StandardExp, &ReferenceExp, expInput);
    ReportLatency("std::log", [](float x) { return std::log(x + 2.0f); }, 0.3f);
    ReportLatency("fast::FastLog", [](float x) { return fast::FastLog(x + 2.0f); }, 0.3f);
    ReportScalarThroughput("std::log", [](float x) { return std::log(x); }, logInput);
    ReportSimdLevels("LogArray", &simd::LogArray, logInput);
    ReportAccuracy("log", &simd::LogArray, &FastLogFloat, &StandardLog, &ReferenceLog, logInput);
    ReportScalarThroughput("1/std::sqrt", [](float x) { return 1.0f / std::sqrt(x); }, positiveInput);
    ReportScalarThroughput("fast::FastInvSqrt (2 iter)", [](float x) { return fast::FastInvSqrt(x); }, positiveInput);
    ReportScalarThroughput("1/x", [](float x) { return 1.0f / x; }, positiveInput);
    ReportScalarThroughput("fast::FastReciprocal (2 iter)", [](float x) { return fast::FastReciprocal(x); }, positiveInput);
    std::printf("\n");
}

void BenchmarkPrecisionAndDeterminism()
{
    std::printf("== Double-double / fixed point ==\n");
    const std::vector<float> input = MakeInput(-10.0f, 10.0f, false);
    ReportScalarThroughput("double multiply-add", [](float x) { return static_cast<float>(static_cast<double>(x) * 1.0000001 + 0.5); }, input);
    ReportScalarThroughput("DoubleDouble multiply-add", [](float x) { return static_cast<float>((DoubleDouble::FromValue(x) * DoubleDouble{1.0000001, 1e-20} + 0.5).ToValue()); }, input);
    ReportScalarThroughput("DoubleDouble divide", [](float x) { return static_cast<float>((DoubleDouble::FromValue(x) / DoubleDouble{3.0, 1e-17}).ToValue()); }, input);
    ReportScalarThroughput("DoubleDouble exp", [](float x) { return static_cast<float>(Exp(DoubleDouble::FromValue(x)).ToValue()); }, input);
    ReportScalarThroughput("Fixed16_16 multiply", [](float x) { return static_cast<float>((Fixed16_16::FromDouble(x) * Fixed16_16::FromRaw(98304)).ToDouble()); }, input);
    ReportScalarThroughput("Fixed32_32 divide", [](float x) { return static_cast<float>((Fixed32_32::FromDouble(x) / Fixed32_32::FromRaw(12884901888)).ToDouble()); }, input);
    ReportScalarThroughput("DeterministicSin Q16.16", [](float x) { return static_cast<float>(DeterministicSin(Fixed16_16::FromDouble(x)).ToDouble()); }, input);
    ReportScalarThroughput("DeterministicAtan2 Q32.32", [](float x) { return static_cast<float>(DeterministicAtan2(Fixed32_32::FromDouble(x), Fixed32_32::FromInt(3)).ToDouble()); }, input);
    std::printf("\n");
}

void ReportMemory()
{
    // Stage 8 の関数は、Remez・Chebyshev・Padé の係数の配列、SimdLayout の変換結果、RobustPredicate の厳密計算経路を除いて動的確保を行いません。
    std::printf("== Memory ==\n");
    std::printf("  sizeof(Float4) %zu, sizeof(Int4) %zu, sizeof(Mask4) %zu\n", sizeof(simd::Float4), sizeof(simd::Int4), sizeof(simd::Mask4));
#if RAVEN_SIMD_X86
    std::printf("  sizeof(Float8) %zu (alignment %zu)\n", sizeof(simd::Float8), alignof(simd::Float8));
#endif
    std::printf("  sizeof(DoubleDouble) %zu, sizeof(FloatFloat) %zu\n", sizeof(DoubleDouble), sizeof(FloatFloat));
    std::printf("  sizeof(Fixed16_16) %zu, sizeof(Fixed32_32) %zu\n", sizeof(Fixed16_16), sizeof(Fixed32_32));
    std::printf("  sizeof(AoSoAVector3Block<4>) %zu, sizeof(AoSoAVector3Block<8>) %zu\n", sizeof(simd::AoSoAVector3Block<4>), sizeof(simd::AoSoAVector3Block<8>));
}
}

int main()
{
    PrintEnvironment();
    BenchmarkElementaryFunctions();
    BenchmarkPrecisionAndDeterminism();
    ReportMemory();
    return 0;
}
