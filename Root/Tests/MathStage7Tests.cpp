#include "Raven/Math/Random/RandomEngine.h"
#include "Raven/Math/Random/RandomDistribution.h"
#include "Raven/Math/Random/WeightedRandom.h"
#include "Raven/Math/Random/Shuffle.h"
#include "Raven/Math/Sampling/GeometricSampling.h"
#include "Raven/Math/Sampling/LowDiscrepancy.h"
#include "Raven/Math/Sampling/PoissonDisk.h"
#include "Raven/Math/Sampling/StratifiedSampling.h"
#include "Raven/Math/Sampling/MonteCarlo.h"
#include "Raven/Math/Noise/GradientNoise.h"
#include "Raven/Math/Noise/CellularNoise.h"
#include "Raven/Math/Noise/FractalNoise.h"
#include "Raven/Math/Noise/TileableNoise.h"
#include "Raven/Math/Noise/NoiseGradient.h"
#include "Raven/Math/Noise/CurlNoise.h"
#include "Raven/Math/Statistics/DescriptiveStatistics.h"
#include "Raven/Math/Statistics/RunningStatistics.h"
#include "Raven/Math/Statistics/Regression.h"
#include "Raven/Math/Signal/Convolution.h"
#include "Raven/Math/Signal/Fourier.h"
#include "Raven/Math/Signal/Filter.h"
#include "Raven/Math/MathGraphics.h"
#include "Raven/Math/Calculus/Quadrature.h"
#include <algorithm>
#include <cstdio>
#include <numeric>
#include <random>
#include <set>
using namespace Raven::math;

namespace
{
int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::fprintf(stderr, "MathStage7 failed: %s\n", name);
        ++g_FailureCount;
    }
}

bool Near(double actual, double expected, double tolerance)
{
    return std::abs(actual - expected) <= tolerance;
}

using Vec2 = DenseVector<double, 2>;
using Vec3 = DenseVector<double, 3>;

double Length(const Vec3& v)
{
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// 確率分布の検査はすべて固定 Seed で行うため決定的です（実行ごとに結果は変わりません）。
// 同じ式でも呼び出し文脈によってコンパイラが FMA へ縮約するかどうかが変わり得るため（clang の既定 -ffp-contract=on 等）、
// 別経路で計算した浮動小数点値の比較は厳密一致ではなく 1e-15 程度の許容誤差で行います。
// 許容誤差は標本平均の標準誤差 σ/√n の 5 倍程度とし、正しい実装が偶然外れる確率を無視できる大きさにしています。
constexpr std::size_t SampleCount = 200000;

// 標本の平均と母分散です。
struct Moments
{
    double m_Mean = 0;
    double m_Variance = 0;
};

template<class F>
Moments MeasureMoments(F&& sample, std::size_t count)
{
    RunningStatistics<double> statistics;
    for (std::size_t i = 0; i < count; ++i)
    {
        statistics.Add(static_cast<double>(sample()));
    }
    return Moments{statistics.GetMean().value(), statistics.GetVariance(VarianceKind::Population).value()};
}

// ===== Phase 29: 乱数エンジン =====
static_assert(std::uniform_random_bit_generator<SplitMix64>);
static_assert(std::uniform_random_bit_generator<Pcg32>);
static_assert(std::uniform_random_bit_generator<Xoshiro256StarStar>);
static_assert(RandomEngine<Pcg32>);

void TestRandomEngines()
{
    // pcg-c の test-high/expected/check-pcg32.out（seed 42、stream 54）の Round 1 の出力です。
    Pcg32 pcg(42, 54);
    const std::array<std::uint32_t, 6> expected = {0xa15c02b7U, 0x7b47f409U, 0xba1d3330U, 0x83d2f293U, 0xbfa4784bU, 0xcbed606eU};
    bool isReference = true;
    for (const std::uint32_t value : expected)
    {
        isReference = isReference && pcg.NextUInt32() == value;
    }
    Check(isReference, "PCG32 matches reference output (seed 42, stream 54)");

    Pcg32 a(7, 1);
    Pcg32 b(7, 1);
    Pcg32 otherStream(7, 2);
    bool isSame = true;
    bool isDifferentStream = false;
    for (int i = 0; i < 100; ++i)
    {
        const std::uint32_t value = a.NextUInt32();
        isSame = isSame && value == b.NextUInt32();
        isDifferentStream = isDifferentStream || value != otherStream.NextUInt32();
    }
    Check(isSame, "PCG32 same seed reproduces sequence");
    Check(isDifferentStream, "PCG32 stream changes sequence");

    Pcg32 stepped(123, 5);
    Pcg32 advanced(123, 5);
    for (int i = 0; i < 1000; ++i)
    {
        stepped.NextUInt32();
    }
    advanced.Advance(1000);
    Check(stepped.GetState() == advanced.GetState() && stepped.NextUInt32() == advanced.NextUInt32(), "PCG32 Advance equals stepping");
    Pcg32 wrapped(9, 3);
    const std::uint64_t initialState = wrapped.GetState();
    wrapped.Advance(std::numeric_limits<std::uint64_t>::max());
    wrapped.Advance(1);
    Check(wrapped.GetState() == initialState, "PCG32 Advance by full period returns to start");

    Pcg32 split(11);
    Pcg32 splitCopy(11);
    const std::uint64_t high = splitCopy.NextUInt32();
    const std::uint64_t low = splitCopy.NextUInt32();
    Check(split.NextUInt64() == ((high << 32) | low), "PCG32 NextUInt64 concatenates outputs");

    SplitMix64 mixA(5);
    SplitMix64 mixB(5);
    Check(mixA.NextUInt64() == mixB.NextUInt64() && mixA.GetState() == 5 + 0x9e3779b97f4a7c15ULL, "SplitMix64 reproducible and state increment");

    // Jump の期待値は、遷移を 256×256 の GF(2) 行列として 2^128 乗した結果を別途計算して得たものです。
    Xoshiro256StarStar xoshiro(1);
    const Xoshiro256StarStar::StateType seeded = xoshiro.GetState();
    // 回帰検出用の値です（本実装の出力を記録したもので、公式の参照出力との照合ではありません）。
    Check(seeded[0] == 0x910a2dec89025cc1ULL && seeded[1] == 0xbeeb8da1658eec67ULL, "Xoshiro seeded with SplitMix64 outputs");
    for (int i = 0; i < 3; ++i)
    {
        xoshiro.NextUInt64();
    }
    xoshiro.Jump();
    const Xoshiro256StarStar::StateType jumped = xoshiro.GetState();
    Check(jumped[0] == 0xf6831334ed3e42f6ULL && jumped[1] == 0xb542103c2693f922ULL && jumped[2] == 0x1c583b3a4150d255ULL && jumped[3] == 0x78458ea5e7cc942dULL, "Xoshiro Jump equals 2^128 steps");

    Xoshiro256StarStar zero(3);
    zero.SetState(Xoshiro256StarStar::StateType{});
    Check(zero.NextUInt64() != 0 || zero.NextUInt64() != 0, "Xoshiro rejects all-zero state");
    Xoshiro256StarStar x1(77);
    Xoshiro256StarStar x2(77);
    Check(x1.NextUInt64() == x2.NextUInt64() && x1.NextUInt32() == x2.NextUInt32(), "Xoshiro reproducible");
}

void TestUniformDistributions()
{
    Pcg32 engine(2024);
    bool isInRange = true;
    for (int i = 0; i < 100000; ++i)
    {
        const double d = Random01<double>(engine);
        const float f = Random01<float>(engine);
        isInRange = isInRange && d >= 0.0 && d < 1.0 && f >= 0.0f && f < 1.0f;
    }
    Check(isInRange, "Random01 in [0, 1)");
    const Moments uniform = MeasureMoments([&]() { return Random01<double>(engine); }, SampleCount);
    Check(Near(uniform.m_Mean, 0.5, 5 * std::sqrt(1.0 / 12.0 / SampleCount)), "Random01 mean");
    Check(Near(uniform.m_Variance, 1.0 / 12.0, 0.002), "Random01 variance");

    bool isRangeValid = true;
    for (int i = 0; i < 10000; ++i)
    {
        const double value = RandomRange(engine, -3.0, 2.0);
        isRangeValid = isRangeValid && value >= -3.0 && value < 2.0;
    }
    Check(isRangeValid, "RandomRange half-open");
    Check(RandomRange(engine, 4.0, 4.0) == 4.0, "RandomRange empty interval");
    const Moments range = MeasureMoments([&]() { return SampleUniform(engine, 2.0, 6.0); }, SampleCount);
    Check(Near(range.m_Mean, 4.0, 5 * std::sqrt(16.0 / 12.0 / SampleCount)) && Near(range.m_Variance, 16.0 / 12.0, 0.03), "SampleUniform moments");

    // 6面ダイスの各目の出現数が期待値 n/6 から 5σ 以内であること。
    std::array<int, 6> counts{};
    bool isIntInRange = true;
    for (std::size_t i = 0; i < SampleCount; ++i)
    {
        const int value = RandomRangeInt(engine, 1, 6);
        isIntInRange = isIntInRange && value >= 1 && value <= 6;
        if (value >= 1 && value <= 6)
        {
            ++counts[static_cast<std::size_t>(value - 1)];
        }
    }
    const double expected = SampleCount / 6.0;
    const double sigma = std::sqrt(SampleCount * (1.0 / 6.0) * (5.0 / 6.0));
    bool isBalanced = true;
    for (const int count : counts)
    {
        isBalanced = isBalanced && Near(count, expected, 5 * sigma);
    }
    Check(isIntInRange && isBalanced, "RandomRangeInt uniform and inclusive");
    Check(RandomRangeInt(engine, 5, 5) == 5, "RandomRangeInt single value");
    const int swapped = RandomRangeInt(engine, 10, -10);
    Check(swapped >= -10 && swapped <= 10, "RandomRangeInt swaps reversed bounds");
    bool isNegativeRange = true;
    for (int i = 0; i < 1000; ++i)
    {
        const std::int8_t value = RandomRangeInt<std::int8_t>(engine, -100, 27);
        isNegativeRange = isNegativeRange && value >= -100 && value <= 27;
    }
    Check(isNegativeRange, "RandomRangeInt negative int8 range");
    std::set<int> int8Values;
    for (int i = 0; i < 20000; ++i)
    {
        int8Values.insert(RandomRangeInt<std::int8_t>(engine, -128, 127));
    }
    Check(int8Values.size() == 256, "RandomRangeInt full int8 range");
    const std::int64_t full = RandomRangeInt(engine, std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max());
    Check(full >= std::numeric_limits<std::int64_t>::min(), "RandomRangeInt full int64 range");
}

void TestContinuousDistributions()
{
    Xoshiro256StarStar engine(99);
    const Moments normal = MeasureMoments([&]() { return SampleNormal(engine, 3.0, 2.0); }, SampleCount);
    Check(Near(normal.m_Mean, 3.0, 5 * 2.0 / std::sqrt(SampleCount)), "Normal mean");
    Check(Near(normal.m_Variance, 4.0, 0.08), "Normal variance");
    // 正規分布の ±1σ に入る確率は約 0.6827 です。
    int insideOneSigma = 0;
    for (std::size_t i = 0; i < SampleCount; ++i)
    {
        if (std::abs(SampleNormal(engine, 0.0, 1.0)) <= 1.0)
        {
            ++insideOneSigma;
        }
    }
    Check(Near(insideOneSigma / static_cast<double>(SampleCount), 0.682689, 0.005), "Normal one-sigma probability");
    Check(std::isnan(SampleNormal(engine, 0.0, -1.0)) == true, "Normal rejects negative stddev");

    const Moments exponential = MeasureMoments([&]() { return SampleExponential(engine, 2.0); }, SampleCount);
    Check(Near(exponential.m_Mean, 0.5, 5 * 0.5 / std::sqrt(SampleCount)) && Near(exponential.m_Variance, 0.25, 0.01), "Exponential moments");
    Check(std::isnan(SampleExponential(engine, 0.0)) == true, "Exponential rejects zero rate");

    int trueCount = 0;
    for (std::size_t i = 0; i < SampleCount; ++i)
    {
        if (SampleBernoulli(engine, 0.3) == true)
        {
            ++trueCount;
        }
    }
    Check(Near(trueCount / static_cast<double>(SampleCount), 0.3, 5 * std::sqrt(0.21 / SampleCount)), "Bernoulli probability");
    Check(SampleBernoulli(engine, 0.0) == false && SampleBernoulli(engine, 1.0) == true, "Bernoulli edge probabilities");
}

void TestDiscreteDistributions()
{
    Pcg32 engine(31337);
    const Moments binomial = MeasureMoments([&]() { return SampleBinomial(engine, 1000, 0.3); }, SampleCount);
    Check(Near(binomial.m_Mean, 300.0, 5 * std::sqrt(210.0 / SampleCount)) && Near(binomial.m_Variance, 210.0, 5.0), "Binomial moments (p < 0.5)");
    const Moments flipped = MeasureMoments([&]() { return SampleBinomial(engine, 50, 0.9); }, SampleCount);
    Check(Near(flipped.m_Mean, 45.0, 5 * std::sqrt(4.5 / SampleCount)) && Near(flipped.m_Variance, 4.5, 0.15), "Binomial moments (p > 0.5)");
    bool isBounded = true;
    for (int i = 0; i < 10000; ++i)
    {
        isBounded = isBounded && SampleBinomial(engine, 10, 0.5) <= 10;
    }
    Check(isBounded, "Binomial bounded by n");
    Check(SampleBinomial(engine, 10, 0.0) == 0 && SampleBinomial(engine, 10, 1.0) == 10 && SampleBinomial(engine, 0, 0.5) == 0 && SampleBinomial(engine, 10, 1.5) == 0, "Binomial edge cases");

    const Moments smallPoisson = MeasureMoments([&]() { return SamplePoisson(engine, 3.0); }, SampleCount);
    Check(Near(smallPoisson.m_Mean, 3.0, 5 * std::sqrt(3.0 / SampleCount)) && Near(smallPoisson.m_Variance, 3.0, 0.08), "Poisson moments (multiplication method)");
    const Moments largePoisson = MeasureMoments([&]() { return SamplePoisson(engine, 50.0); }, SampleCount);
    Check(Near(largePoisson.m_Mean, 50.0, 5 * std::sqrt(50.0 / SampleCount)) && Near(largePoisson.m_Variance, 50.0, 1.2), "Poisson moments (PTRS)");
    // PTRS の各 k の出現頻度を確率質量関数 e^-λ λ^k / k! と比較します（5σ 以内）。
    std::vector<int> histogram(200, 0);
    for (std::size_t i = 0; i < SampleCount; ++i)
    {
        const std::uint64_t k = SamplePoisson(engine, 50.0);
        if (k < histogram.size())
        {
            ++histogram[k];
        }
    }
    bool isPmfMatched = true;
    for (int k = 35; k <= 65; ++k)
    {
        const double pmf = std::exp(-50.0 + k * std::log(50.0) - std::lgamma(k + 1.0));
        const double expectedCount = pmf * SampleCount;
        isPmfMatched = isPmfMatched && Near(histogram[static_cast<std::size_t>(k)], expectedCount, 5 * std::sqrt(expectedCount));
    }
    Check(isPmfMatched, "Poisson PTRS matches probability mass function");
    Check(SamplePoisson(engine, -1.0) == 0 && SamplePoisson(engine, 0.0) == 0, "Poisson invalid lambda");

    // 同じ Seed から同じ分布列が得られること（消費数が固定されていることの確認を兼ねます）。
    Pcg32 first(5);
    Pcg32 second(5);
    bool isReproducible = true;
    for (int i = 0; i < 1000; ++i)
    {
        isReproducible = isReproducible && SampleNormal(first, 0.0, 1.0) == SampleNormal(second, 0.0, 1.0);
        isReproducible = isReproducible && SamplePoisson(first, 20.0) == SamplePoisson(second, 20.0);
        isReproducible = isReproducible && SampleBinomial(first, 30, 0.4) == SampleBinomial(second, 30, 0.4);
    }
    Check(isReproducible, "distributions reproducible from seed");
}

void TestWeightedRandom()
{
    Pcg32 engine(17);
    const std::array<double, 4> weights = {1.0, 0.0, 3.0, 6.0};
    std::array<int, 4> linearCounts{};
    std::array<int, 4> aliasCounts{};
    AliasTable<double> table;
    Check(table.Build(weights) == true && table.GetSize() == 4, "AliasTable builds");
    Check(Near(table.GetProbability(2), 0.3, 1e-15) && table.GetProbability(10) == 0.0, "AliasTable probabilities");
    for (std::size_t i = 0; i < SampleCount; ++i)
    {
        ++linearCounts[WeightedRandomIndex<double>(engine, weights).value()];
        ++aliasCounts[table.Sample(engine).value()];
    }
    bool isLinearMatched = true;
    bool isAliasMatched = true;
    for (std::size_t i = 0; i < 4; ++i)
    {
        const double p = weights[i] / 10.0;
        const double tolerance = 5 * std::sqrt(SampleCount * p * (1 - p)) + 1;
        isLinearMatched = isLinearMatched && Near(linearCounts[i], p * SampleCount, tolerance);
        isAliasMatched = isAliasMatched && Near(aliasCounts[i], p * SampleCount, tolerance);
    }
    Check(isLinearMatched && linearCounts[1] == 0, "WeightedRandomIndex frequencies");
    Check(isAliasMatched && aliasCounts[1] == 0, "AliasTable frequencies");

    const std::array<double, 2> negative = {1.0, -1.0};
    const std::array<double, 2> zeros = {0.0, 0.0};
    Check(WeightedRandomIndex<double>(engine, std::span<const double>()).has_value() == false && WeightedRandomIndex<double>(engine, negative).has_value() == false && WeightedRandomIndex<double>(engine, zeros).has_value() == false, "WeightedRandomIndex rejects invalid weights");
    AliasTable<double> invalid;
    Check(invalid.Build(zeros) == false && invalid.IsEmpty() == true && invalid.Sample(engine).has_value() == false, "AliasTable rejects invalid weights");
    const std::array<double, 1> single = {2.0};
    AliasTable<double> one;
    Check(one.Build(single) == true && one.Sample(engine).value() == 0, "AliasTable single element");
}

void TestShuffle()
{
    Pcg32 engine(4);
    std::vector<int> values(50);
    std::iota(values.begin(), values.end(), 0);
    std::vector<int> shuffled = values;
    Shuffle(engine, std::span<int>(shuffled));
    std::vector<int> sorted = shuffled;
    std::sort(sorted.begin(), sorted.end());
    Check(sorted == values && shuffled != values, "Shuffle is a permutation");

    Pcg32 a(8);
    Pcg32 b(8);
    std::vector<int> first = values;
    std::vector<int> second = values;
    Shuffle(a, std::span<int>(first));
    Shuffle(b, std::span<int>(second));
    Check(first == second, "Shuffle reproducible");

    // 3要素の6通りの順列がほぼ等確率であること。
    std::array<int, 6> permutationCounts{};
    for (int i = 0; i < 60000; ++i)
    {
        std::array<int, 3> triple = {0, 1, 2};
        Shuffle(engine, std::span<int>(triple));
        const int index = triple[0] * 2 + (triple[1] > triple[2] ? 1 : 0);
        ++permutationCounts[static_cast<std::size_t>(index)];
    }
    bool isUniform = true;
    for (const int count : permutationCounts)
    {
        isUniform = isUniform && Near(count, 10000, 5 * std::sqrt(60000 * (1.0 / 6) * (5.0 / 6)));
    }
    Check(isUniform, "Shuffle permutations uniform");
}

// ===== Phase 30: サンプリング =====
void TestGeometricSampling()
{
    Pcg32 engine(55);
    auto next2 = [&]()
    {
        return Vec2{Random01<double>(engine), Random01<double>(engine)};
    };
    RunningStatistics<double> diskRadiusSquared;
    std::array<int, 4> quadrants{};
    bool isInDisk = true;
    for (std::size_t i = 0; i < SampleCount; ++i)
    {
        const Vec2 p = SampleUniformDisk(next2());
        const double r2 = p[0] * p[0] + p[1] * p[1];
        isInDisk = isInDisk && r2 <= 1.0 + 1e-12;
        diskRadiusSquared.Add(r2);
        ++quadrants[static_cast<std::size_t>((p[0] >= 0 ? 0 : 1) + (p[1] >= 0 ? 0 : 2))];
    }
    // 面積一様なら r² は U[0,1] に従い平均 1/2 です。
    Check(isInDisk && Near(diskRadiusSquared.GetMean().value(), 0.5, 5 * std::sqrt(1.0 / 12.0 / SampleCount)), "uniform disk area distribution");
    bool isQuadrantBalanced = true;
    for (const int count : quadrants)
    {
        isQuadrantBalanced = isQuadrantBalanced && Near(count, SampleCount / 4.0, 5 * std::sqrt(SampleCount * 0.25 * 0.75));
    }
    Check(isQuadrantBalanced, "uniform disk quadrants");
    const Vec2 center = SampleUniformDisk(Vec2{0.5, 0.5});
    Check(center[0] == 0.0 && center[1] == 0.0, "uniform disk center maps to origin");
    Check(Near(PdfUniformDisk<double>(), 1.0 / 3.141592653589793, 1e-15), "uniform disk pdf");

    RunningStatistics<double> sphereZ;
    RunningStatistics<double> sphereZ2;
    RunningStatistics<double> hemisphereZ;
    RunningStatistics<double> cosineZ;
    RunningStatistics<double> cosinePdfRatio;
    bool isUnit = true;
    bool isUpper = true;
    for (std::size_t i = 0; i < SampleCount; ++i)
    {
        const Vec3 s = SampleUniformSphere(next2());
        const Vec3 h = SampleUniformHemisphere(next2());
        const Vec3 c = SampleCosineHemisphere(next2());
        isUnit = isUnit && Near(Length(s), 1.0, 1e-12) && Near(Length(h), 1.0, 1e-12) && Near(Length(c), 1.0, 1e-12);
        isUpper = isUpper && h[2] >= 0 && c[2] >= 0;
        sphereZ.Add(s[2]);
        sphereZ2.Add(s[2] * s[2]);
        hemisphereZ.Add(h[2]);
        cosineZ.Add(c[2]);
        // 一様半球の標本で cos 重み付き pdf / 一様 pdf の平均を取ると、cos 重み付き pdf の積分 1 になります。
        cosinePdfRatio.Add(PdfCosineHemisphere(h[2]) / PdfUniformHemisphere<double>());
    }
    const double meanTolerance = 5 / std::sqrt(SampleCount);
    Check(isUnit && isUpper, "sphere / hemisphere samples are unit and upper");
    Check(Near(sphereZ.GetMean().value(), 0.0, meanTolerance) && Near(sphereZ2.GetMean().value(), 1.0 / 3.0, meanTolerance), "uniform sphere moments");
    Check(Near(hemisphereZ.GetMean().value(), 0.5, meanTolerance), "uniform hemisphere mean cos");
    // cos 重み付き半球で E[cosθ] = ∫cos²θ/π dω = 2/3。
    Check(Near(cosineZ.GetMean().value(), 2.0 / 3.0, meanTolerance), "cosine hemisphere mean cos");
    Check(Near(cosinePdfRatio.GetMean().value(), 1.0, meanTolerance), "cosine hemisphere pdf integrates to one");
    Check(Near(PdfUniformSphere<double>() * 4 * 3.141592653589793, 1.0, 1e-15) && PdfCosineHemisphere(-0.5) == 0.0, "sphere pdf normalization");

    const Vec2 a{0, 0};
    const Vec2 b{4, 0};
    const Vec2 c{0, 2};
    RunningStatistics<double> centroidX;
    RunningStatistics<double> centroidY;
    bool isInside = true;
    for (std::size_t i = 0; i < SampleCount; ++i)
    {
        const Vec2 u = next2();
        const Vec3 weights = SampleUniformTriangleBarycentric(u);
        isInside = isInside && weights[0] >= 0 && weights[1] >= 0 && weights[2] >= -1e-15 && Near(weights[0] + weights[1] + weights[2], 1.0, 1e-15);
        const Vec2 p = SampleUniformTriangle(a, b, c, u);
        centroidX.Add(p[0]);
        centroidY.Add(p[1]);
    }
    Check(isInside, "triangle barycentric valid");
    Check(Near(centroidX.GetMean().value(), 4.0 / 3.0, 0.01) && Near(centroidY.GetMean().value(), 2.0 / 3.0, 0.01), "triangle sample centroid");
    Check(Near(PdfUniformTriangle(4.0), 0.25, 1e-15) && PdfUniformTriangle(0.0) == 0.0, "triangle pdf");
}

void TestLowDiscrepancy()
{
    Check(RadicalInverse<double>(1, 2) == 0.5 && RadicalInverse<double>(2, 2) == 0.25 && RadicalInverse<double>(3, 2) == 0.75 && RadicalInverse<double>(6, 2) == 0.375, "radical inverse base 2");
    Check(Near(RadicalInverse<double>(1, 3), 1.0 / 3, 1e-15) && Near(RadicalInverse<double>(3, 3), 1.0 / 9, 1e-15) && Near(RadicalInverse<double>(5, 3), 7.0 / 9, 1e-15), "radical inverse base 3");
    Check(RadicalInverse<double>(5, 1) == 0.0 && Halton<double>(1, HaltonMaxDimension) == 0.0, "radical inverse invalid base / dimension");
    const DenseVector<double, 3> halton = HaltonPoint<double, 3>(7);
    // 7 = 111₂ = 21₃ = 12₅ なので、各基数で桁を折り返すと 0.111₂ = 7/8、0.12₃ = 5/9、0.21₅ = 11/25 です。
    Check(halton[0] == 0.875 && Near(halton[1], 5.0 / 9, 1e-15) && Near(halton[2], 11.0 / 25, 1e-15), "Halton point");
    const DenseVector<double, 2> hammersley = HammersleyPoint<double, 2>(3, 8);
    Check(hammersley[0] == 0.375 && hammersley[1] == 0.75, "Hammersley point");
    Check(HammersleyPoint<double, 2>(8, 8)[0] == 0.0, "Hammersley out of range");
    Check(RadicalInverse<float>(0xffffffffffffffffULL, 2) < 1.0f, "radical inverse float below one");

    // scipy.stats.qmc.Sobol(d=16, scramble=False, bits=32) の点です。
    const std::array<std::array<double, 4>, 8> firstPoints = {{{0, 0, 0, 0}, {0.5, 0.5, 0.5, 0.5}, {0.75, 0.25, 0.25, 0.25}, {0.25, 0.75, 0.75, 0.75}, {0.375, 0.375, 0.625, 0.875}, {0.875, 0.875, 0.125, 0.375}, {0.625, 0.125, 0.875, 0.625}, {0.125, 0.625, 0.375, 0.125}}};
    bool isFirstMatched = true;
    for (std::uint32_t i = 0; i < 8; ++i)
    {
        const DenseVector<double, 4> point = SobolPoint<double, 4>(i);
        for (std::size_t d = 0; d < 4; ++d)
        {
            isFirstMatched = isFirstMatched && point[d] == firstPoints[i][d];
        }
    }
    Check(isFirstMatched, "Sobol first points match scipy");
    const std::array<double, 16> point1000 = {0.21972656, 0.09667969, 0.51855469, 0.67675781, 0.28027344, 0.90722656, 0.04589844, 0.89941406, 0.50097656, 0.06933594, 0.08496094, 0.25488281, 0.16113281, 0.38378906, 0.14355469, 0.37011719};
    const DenseVector<double, 16> sobol1000 = SobolPoint<double, 16>(1000);
    bool is1000Matched = true;
    for (std::size_t d = 0; d < 16; ++d)
    {
        is1000Matched = is1000Matched && Near(sobol1000[d], point1000[d], 1e-8);
    }
    Check(is1000Matched, "Sobol index 1000 matches scipy (16 dimensions)");
    Check(Sobol<double>(3, SobolMaxDimension) == 0.0, "Sobol invalid dimension");
    // (0, m, s)-net の性質: 先頭 2^k 点の各1次元射影は、幅 2^-k の各区間に1点ずつ入ります。
    bool isStratified = true;
    for (std::uint32_t d = 0; d < SobolMaxDimension; ++d)
    {
        std::vector<int> bins(256, 0);
        for (std::uint32_t i = 0; i < 256; ++i)
        {
            ++bins[static_cast<std::size_t>(Sobol<double>(i, d) * 256)];
        }
        isStratified = isStratified && std::all_of(bins.begin(), bins.end(), [](int count) { return count == 1; });
    }
    Check(isStratified, "Sobol one-dimensional projections are stratified");
}

void TestPoissonDisk()
{
    Pcg32 engine(101);
    const double radius = 0.05;
    const std::vector<Vec2> points = PoissonDiskSample2D(engine, 1.0, 2.0, radius);
    double minimumDistance = std::numeric_limits<double>::max();
    bool isInside = true;
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        isInside = isInside && points[i][0] >= 0 && points[i][0] < 1 && points[i][1] >= 0 && points[i][1] < 2;
        for (std::size_t j = i + 1; j < points.size(); ++j)
        {
            const double dx = points[i][0] - points[j][0];
            const double dy = points[i][1] - points[j][1];
            minimumDistance = std::min(minimumDistance, std::sqrt(dx * dx + dy * dy));
        }
    }
    Check(isInside && minimumDistance >= radius, "Poisson disk minimum distance");
    // 半径 r の円板の最密充填でも点数は面積 / (√3/2·r²) 以下で、一様に埋まっていれば充填率は少なくともその3割程度になります。
    const double packingLimit = 2.0 / (std::sqrt(3.0) / 2 * radius * radius);
    Check(points.size() < packingLimit && points.size() > packingLimit * 0.3, "Poisson disk fills domain");
    Pcg32 again(101);
    const std::vector<Vec2> repeated = PoissonDiskSample2D(again, 1.0, 2.0, radius);
    Check(repeated.size() == points.size() && repeated.back()[0] == points.back()[0], "Poisson disk reproducible");
    Check(PoissonDiskSample2D(engine, 1.0, 1.0, 0.0).empty() == true && PoissonDiskSample2D(engine, -1.0, 1.0, 0.1).empty() == true && PoissonDiskSample2D(engine, 1.0, 1.0, 1e-9).empty() == true, "Poisson disk rejects invalid arguments");
}

void TestStratifiedAndMonteCarlo()
{
    const std::vector<double> centers = StratifiedSamples1D<double>(4);
    Check(centers.size() == 4 && centers[0] == 0.125 && centers[3] == 0.875, "stratified 1D centers");
    const std::vector<Vec2> grid = StratifiedSamples2D<double>(2, 3);
    Check(grid.size() == 6 && grid[1][0] == 0.75 && Near(grid[5][1], 5.0 / 6, 1e-15), "stratified 2D centers");
    Pcg32 engine(3);
    const std::vector<double> jittered = JitteredSamples1D<double>(engine, 10);
    bool isInStratum = true;
    for (std::size_t i = 0; i < jittered.size(); ++i)
    {
        isInStratum = isInStratum && jittered[i] >= i / 10.0 && jittered[i] < (i + 1) / 10.0;
    }
    const std::vector<Vec2> jittered2 = JitteredSamples2D<double>(engine, 4, 5);
    for (std::size_t j = 0; j < 5; ++j)
    {
        for (std::size_t i = 0; i < 4; ++i)
        {
            const Vec2& p = jittered2[j * 4 + i];
            isInStratum = isInStratum && p[0] >= i / 4.0 && p[0] < (i + 1) / 4.0 && p[1] >= j / 5.0 && p[1] < (j + 1) / 5.0;
        }
    }
    Check(isInStratum && jittered2.size() == 20, "jittered samples stay in strata");
    Check(StratifiedSamples1D<double>(0).empty() == true, "stratified empty");

    auto sine = [](double x)
    {
        return std::sin(x);
    };
    const MonteCarloResult<double> small = MonteCarloIntegrate(engine, sine, 0.0, 3.141592653589793, 1000);
    const MonteCarloResult<double> large = MonteCarloIntegrate(engine, sine, 0.0, 3.141592653589793, 100000);
    Check(Near(large.m_Value, 2.0, 5 * large.m_StandardError) && large.m_SampleCount == 100000, "Monte Carlo integral of sin");
    // 標準誤差は 1/√n で減ります（100倍の標本で約1/10）。
    Check(Near(small.m_StandardError / large.m_StandardError, 10.0, 1.0), "Monte Carlo standard error scales as 1/sqrt(n)");
    Check(MonteCarloIntegrate(engine, sine, 0.0, 1.0, 0).m_SampleCount == 0, "Monte Carlo zero samples");

    // ∫₀¹ 3x² dx = 1 を pdf(x) = 3x²（逆関数法 x = u^(1/3)）で重点サンプリングすると、各標本の寄与が 1 で分散が 0 になります。
    auto square = [](double x)
    {
        return 3 * x * x;
    };
    auto sampler = [](Pcg32& e)
    {
        return std::cbrt(1.0 - Random01<double>(e));
    };
    const MonteCarloResult<double> importance = ImportanceSamplingIntegrate<double>(engine, square, sampler, square, 1000);
    Check(Near(importance.m_Value, 1.0, 1e-12) && importance.m_StandardError < 1e-12, "importance sampling with proportional pdf has zero variance");
    auto uniformSampler = [](Pcg32& e)
    {
        return Random01<double>(e);
    };
    auto uniformPdf = [](double)
    {
        return 1.0;
    };
    const MonteCarloResult<double> plain = ImportanceSamplingIntegrate<double>(engine, square, uniformSampler, uniformPdf, 1000);
    Check(Near(plain.m_Value, 1.0, 5 * plain.m_StandardError) && plain.m_StandardError > 0.01, "importance sampling with uniform pdf");
}

// ===== Phase 31: ノイズ =====
void TestPerlinNoise()
{
    bool isZeroOnLattice = true;
    for (int i = -3; i <= 3; ++i)
    {
        for (int j = -3; j <= 3; ++j)
        {
            isZeroOnLattice = isZeroOnLattice && PerlinNoise(double(i), double(j), 7u) == 0.0 && PerlinNoise(double(i), double(j), double(i + j), 7u) == 0.0;
        }
    }
    Check(isZeroOnLattice, "Perlin zero on lattice points");

    Pcg32 engine(12);
    double maxAbs2 = 0;
    double maxAbs3 = 0;
    double maxGradientError = 0;
    double maxContinuityJump = 0;
    bool isSeedSensitive = false;
    for (int i = 0; i < 20000; ++i)
    {
        const double x = RandomRange(engine, -100.0, 100.0);
        const double y = RandomRange(engine, -100.0, 100.0);
        const double z = RandomRange(engine, -100.0, 100.0);
        maxAbs2 = std::max(maxAbs2, std::abs(PerlinNoise(x, y, 3u)));
        maxAbs3 = std::max(maxAbs3, std::abs(PerlinNoise(x, y, z, 3u)));
        isSeedSensitive = isSeedSensitive || PerlinNoise(x, y, 3u) != PerlinNoise(x, y, 4u);
        // 解析勾配と中心差分の比較（中心差分の打ち切り誤差は O(h²)）。
        const NoiseSample<double, 2> sample2 = PerlinNoiseWithGradient(x, y, 3u);
        const Vec2 numeric2 = NoiseGradient([](double px, double py) { return PerlinNoise(px, py, 3u); }, x, y, 1e-5);
        const NoiseSample<double, 3> sample3 = PerlinNoiseWithGradient(x, y, z, 3u);
        const Vec3 numeric3 = NoiseGradient([](double px, double py, double pz) { return PerlinNoise(px, py, pz, 3u); }, x, y, z, 1e-5);
        maxGradientError = std::max({maxGradientError, std::abs(sample2.m_Gradient[0] - numeric2[0]), std::abs(sample2.m_Gradient[1] - numeric2[1]), std::abs(sample3.m_Gradient[0] - numeric3[0]), std::abs(sample3.m_Gradient[1] - numeric3[1]), std::abs(sample3.m_Gradient[2] - numeric3[2])});
        Check(Near(sample2.m_Value, PerlinNoise(x, y, 3u), 1e-15), "Perlin with gradient value matches");
        // 格子境界をまたぐ点も含め、δ = 1e-7 の移動での変化が勾配の上限程度に収まること（連続性）。
        maxContinuityJump = std::max(maxContinuityJump, std::abs(PerlinNoise(x + 1e-7, y, 3u) - PerlinNoise(x, y, 3u)));
    }
    Check(maxAbs2 <= 1.0 && maxAbs2 > 0.5 && maxAbs3 <= 1.0 && maxAbs3 > 0.5, "Perlin range within [-1, 1]");
    Check(maxGradientError < 1e-6, "Perlin analytic gradient matches finite difference");
    Check(maxContinuityJump < 1e-6, "Perlin continuity");
    Check(isSeedSensitive, "Perlin seed changes field");
    // 格子境界（x = 整数）の両側で値と勾配が一致すること（C¹ 連続）。
    const NoiseSample<double, 2> left = PerlinNoiseWithGradient(std::nextafter(5.0, 0.0), 0.37, 1u);
    const NoiseSample<double, 2> right = PerlinNoiseWithGradient(5.0, 0.37, 1u);
    Check(Near(left.m_Value, right.m_Value, 1e-12) && Near(left.m_Gradient[0], right.m_Gradient[0], 1e-9) && Near(left.m_Gradient[1], right.m_Gradient[1], 1e-9), "Perlin C1 across lattice boundary");
}

void TestSimplexValueWorley()
{
    Pcg32 engine(21);
    double maxSimplex2 = 0;
    double maxSimplex3 = 0;
    double maxJump = 0;
    double maxValueNoise = 0;
    bool isSeedSensitive = false;
    for (int i = 0; i < 50000; ++i)
    {
        const double x = RandomRange(engine, -50.0, 50.0);
        const double y = RandomRange(engine, -50.0, 50.0);
        const double z = RandomRange(engine, -50.0, 50.0);
        maxSimplex2 = std::max(maxSimplex2, std::abs(SimplexNoise(x, y, 9u)));
        maxSimplex3 = std::max(maxSimplex3, std::abs(SimplexNoise(x, y, z, 9u)));
        maxValueNoise = std::max({maxValueNoise, std::abs(ValueNoise(x, y, 9u)), std::abs(ValueNoise(x, y, z, 9u))});
        maxJump = std::max({maxJump, std::abs(SimplexNoise(x + 1e-7, y, 9u) - SimplexNoise(x, y, 9u)), std::abs(SimplexNoise(x, y, z + 1e-7, 9u) - SimplexNoise(x, y, z, 9u)), std::abs(ValueNoise(x + 1e-7, y, z, 9u) - ValueNoise(x, y, z, 9u))});
        isSeedSensitive = isSeedSensitive || SimplexNoise(x, y, z, 9u) != SimplexNoise(x, y, z, 10u);
    }
    Check(maxSimplex2 <= 1.0 && maxSimplex2 > 0.6 && maxSimplex3 <= 1.0 && maxSimplex3 > 0.6, "Simplex range within [-1, 1]");
    Check(maxValueNoise <= 1.0, "Value noise range");
    Check(maxJump < 1e-5, "Simplex / Value noise continuity");
    Check(isSeedSensitive, "Simplex seed changes field");
    Check(SimplexNoise(1.25, -3.5, 4u) == SimplexNoise(1.25, -3.5, 4u), "Simplex deterministic");
    // Value ノイズは格子点で格子値そのものを返します（隣接格子点の値とは一般に異なります）。
    Check(ValueNoise(2.0, 3.0, 1u) != ValueNoise(3.0, 3.0, 1u), "Value noise lattice values differ");

    // Worley の F1 / F2 を、より広い 9×9 セルの総当たりと比較して厳密性を確認します。
    bool isWorley2Exact = true;
    bool isWorley3F1Exact = true;
    bool isOrdered = true;
    for (int i = 0; i < 3000; ++i)
    {
        const double x = RandomRange(engine, -20.0, 20.0);
        const double y = RandomRange(engine, -20.0, 20.0);
        const double z = RandomRange(engine, -20.0, 20.0);
        const WorleyResult<double> w2 = WorleyNoise(x, y, 5u);
        std::vector<double> distances;
        for (int cy = -4; cy <= 4; ++cy)
        {
            for (int cx = -4; cx <= 4; ++cx)
            {
                const std::int32_t cellX = static_cast<std::int32_t>(std::floor(x)) + cx;
                const std::int32_t cellY = static_cast<std::int32_t>(std::floor(y)) + cy;
                const std::uint32_t hash = NoiseHash(cellX, cellY, 5u);
                const double fx = cellX + static_cast<double>(hash >> 8) * 0x1.0p-24;
                const double fy = cellY + static_cast<double>(NoiseMix32(hash) >> 8) * 0x1.0p-24;
                distances.push_back(std::hypot(fx - x, fy - y));
            }
        }
        std::sort(distances.begin(), distances.end());
        isWorley2Exact = isWorley2Exact && Near(w2.m_F1, distances[0], 1e-12) && Near(w2.m_F2, distances[1], 1e-12);
        const WorleyResult<double> w3 = WorleyNoise(x, y, z, 5u);
        double best = std::numeric_limits<double>::max();
        for (int cz = -3; cz <= 3; ++cz)
        {
            for (int cy = -3; cy <= 3; ++cy)
            {
                for (int cx = -3; cx <= 3; ++cx)
                {
                    const std::int32_t cellX = static_cast<std::int32_t>(std::floor(x)) + cx;
                    const std::int32_t cellY = static_cast<std::int32_t>(std::floor(y)) + cy;
                    const std::int32_t cellZ = static_cast<std::int32_t>(std::floor(z)) + cz;
                    const std::uint32_t hash = NoiseHash(cellX, cellY, cellZ, 5u);
                    const std::uint32_t hashY = NoiseMix32(hash);
                    const double fx = cellX + static_cast<double>(hash >> 8) * 0x1.0p-24;
                    const double fy = cellY + static_cast<double>(hashY >> 8) * 0x1.0p-24;
                    const double fz = cellZ + static_cast<double>(NoiseMix32(hashY) >> 8) * 0x1.0p-24;
                    best = std::min(best, std::sqrt((fx - x) * (fx - x) + (fy - y) * (fy - y) + (fz - z) * (fz - z)));
                }
            }
        }
        isWorley3F1Exact = isWorley3F1Exact && Near(w3.m_F1, best, 1e-12);
        isOrdered = isOrdered && w2.m_F1 <= w2.m_F2 && w3.m_F1 <= w3.m_F2 && w2.m_F1 <= std::sqrt(2.0) && w3.m_F1 <= std::sqrt(3.0);
    }
    Check(isWorley2Exact, "Worley 2D F1/F2 exact");
    Check(isWorley3F1Exact, "Worley 3D F1 exact");
    Check(isOrdered, "Worley F1 <= F2 and bounded");
}

void TestFractalTileableCurl()
{
    auto perlin2 = [](double x, double y)
    {
        return PerlinNoise(x, y, 2u);
    };
    auto perlin3 = [](double x, double y, double z)
    {
        return PerlinNoise(x, y, z, 2u);
    };
    FractalSettings<double> single;
    single.m_Octaves = 1;
    Check(Near(Fbm(perlin2, 0.3, 0.7, single), perlin2(0.3, 0.7), 1e-15), "fBm with one octave equals noise");
    FractalSettings<double> none;
    none.m_Octaves = 0;
    Check(Fbm(perlin2, 0.3, 0.7, none) == 0.0, "fBm with zero octaves");
    Pcg32 engine(8);
    bool isFbmBounded = true;
    bool isTurbulenceBounded = true;
    bool isRidgedBounded = true;
    for (int i = 0; i < 5000; ++i)
    {
        const double x = RandomRange(engine, -10.0, 10.0);
        const double y = RandomRange(engine, -10.0, 10.0);
        const double z = RandomRange(engine, -10.0, 10.0);
        const double fbm = Fbm(perlin3, x, y, z);
        const double turbulence = Turbulence(perlin2, x, y);
        const double ridged = RidgedNoise(perlin3, x, y, z);
        isFbmBounded = isFbmBounded && std::abs(fbm) <= 1.0 && std::abs(Fbm(perlin2, x, y)) <= 1.0;
        isTurbulenceBounded = isTurbulenceBounded && turbulence >= 0.0 && turbulence <= 1.0 && Turbulence(perlin3, x, y, z) >= 0.0;
        isRidgedBounded = isRidgedBounded && ridged >= 0.0 && ridged <= 1.0 && RidgedNoise(perlin2, x, y) <= 1.0;
    }
    Check(isFbmBounded && isTurbulenceBounded && isRidgedBounded, "fractal noise ranges");
    Check(Near(DomainWarp(perlin2, 1.3, 2.7, 0.0), perlin2(1.3, 2.7), 1e-15) && Near(DomainWarp(perlin3, 1.3, 2.7, 0.4, 0.0), perlin3(1.3, 2.7, 0.4), 1e-15), "domain warp with zero strength");
    Check(DomainWarp(perlin2, 1.3, 2.7, 2.0) != perlin2(1.3, 2.7), "domain warp moves samples");

    bool isPeriodic = true;
    for (int i = 0; i < 2000; ++i)
    {
        const double x = RandomRange(engine, 0.0, 4.0);
        const double y = RandomRange(engine, 0.0, 3.0);
        const double z = RandomRange(engine, 0.0, 5.0);
        isPeriodic = isPeriodic && Near(TileablePerlinNoise(x, y, 4, 3, 6u), TileablePerlinNoise(x + 4, y - 3, 4, 3, 6u), 1e-12);
        isPeriodic = isPeriodic && Near(TileablePerlinNoise(x, y, z, 4, 3, 5, 6u), TileablePerlinNoise(x - 8, y + 6, z + 5, 4, 3, 5, 6u), 1e-12);
        isPeriodic = isPeriodic && Near(TileableFbm(x, y, 4, 3, 4, 0.5, 6u), TileableFbm(x + 4, y + 3, 4, 3, 4, 0.5, 6u), 1e-12);
    }
    Check(isPeriodic, "tileable noise is periodic");
    Check(Near(TileablePerlinNoise(1.7, -2.2, 0, 0, 6u), PerlinNoise(1.7, -2.2, 6u), 1e-15), "tileable noise without period equals Perlin");

    // 回転場の発散を中心差分で求め、0 に近いことを確認します（打ち切り誤差 O(h²)）。
    double maxDivergence2 = 0;
    double maxDivergence3 = 0;
    double maxGenericDifference = 0;
    const double h = 1e-4;
    for (int i = 0; i < 2000; ++i)
    {
        const double x = RandomRange(engine, -10.0, 10.0);
        const double y = RandomRange(engine, -10.0, 10.0);
        const double z = RandomRange(engine, -10.0, 10.0);
        const double divergence2 = (PerlinCurlNoise(x + h, y, 1u)[0] - PerlinCurlNoise(x - h, y, 1u)[0] + PerlinCurlNoise(x, y + h, 1u)[1] - PerlinCurlNoise(x, y - h, 1u)[1]) / (2 * h);
        const double divergence3 = (PerlinCurlNoise(x + h, y, z, 1u)[0] - PerlinCurlNoise(x - h, y, z, 1u)[0] + PerlinCurlNoise(x, y + h, z, 1u)[1] - PerlinCurlNoise(x, y - h, z, 1u)[1] + PerlinCurlNoise(x, y, z + h, 1u)[2] - PerlinCurlNoise(x, y, z - h, 1u)[2]) / (2 * h);
        maxDivergence2 = std::max(maxDivergence2, std::abs(divergence2));
        maxDivergence3 = std::max(maxDivergence3, std::abs(divergence3));
        const Vec2 analytic = PerlinCurlNoise(x, y, 1u);
        const Vec2 generic = CurlNoise([](double px, double py) { return PerlinNoise(px, py, 1u); }, x, y, 1e-5);
        auto potential = [](double px, double py, double pz)
        {
            return Vec3{PerlinNoise(px, py, pz, 1u), PerlinNoise(px, py, pz, 2u), PerlinNoise(px, py, pz, 3u)};
        };
        const Vec3 analytic3 = PerlinCurlNoise(x, y, z, 1u);
        const Vec3 generic3 = CurlNoise(potential, x, y, z, 1e-5);
        maxGenericDifference = std::max({maxGenericDifference, std::abs(analytic[0] - generic[0]), std::abs(analytic[1] - generic[1]), std::abs(analytic3[0] - generic3[0]), std::abs(analytic3[1] - generic3[1]), std::abs(analytic3[2] - generic3[2])});
    }
    Check(maxDivergence2 < 1e-5 && maxDivergence3 < 1e-5, "curl noise is divergence free");
    Check(maxGenericDifference < 1e-6, "generic curl matches analytic curl");
    Check(NoiseGradient(perlin2, 0.5, 0.5, 0.0)[0] == 0.0 && CurlNoise(perlin2, 0.5, 0.5, -1.0)[0] == 0.0, "noise gradient rejects non-positive step");
}

// ===== Phase 32: 統計・信号処理 =====
void TestDescriptiveStatistics()
{
    const std::array<double, 3> cancellation = {1e16, 1.0, -1e16};
    Check(Sum<double>(cancellation) == 1.0, "compensated sum recovers small term");
    std::vector<double> tenths(1000, 0.1);
    Check(Sum<double>(tenths) == 100.0, "compensated sum of 0.1");
    Check(Sum<double>(std::span<const double>()) == 0.0 && Mean<double>(std::span<const double>()).has_value() == false, "empty sum and mean");

    const std::array<double, 8> data = {2, 4, 4, 4, 5, 5, 7, 9};
    Check(Mean<double>(data).value() == 5.0, "mean");
    Check(Variance<double>(data, VarianceKind::Population).value() == 4.0 && Near(Variance<double>(data, VarianceKind::Sample).value(), 32.0 / 7.0, 1e-15), "population vs sample variance");
    Check(StandardDeviation<double>(data, VarianceKind::Population).value() == 2.0, "standard deviation");
    const std::array<double, 1> one = {3.0};
    Check(Variance<double>(one, VarianceKind::Sample).has_value() == false && Variance<double>(one, VarianceKind::Population).value() == 0.0, "variance degrees of freedom");
    // 大きなオフセットを足しても分散が変わらないこと（Σx² - (Σx)²/n では桁落ちで失われる）。
    std::array<double, 8> shifted = data;
    for (double& value : shifted)
    {
        value += 1e9;
    }
    Check(Near(Variance<double>(shifted, VarianceKind::Population).value(), 4.0, 1e-6), "variance stable with large offset");

    const std::array<double, 3> values = {1, 2, 3};
    const std::array<double, 3> weights = {1, 1, 2};
    Check(WeightedMean<double>(values, weights).value() == 2.25, "weighted mean");
    const std::array<double, 3> zeroWeights = {0, 0, 0};
    const std::array<double, 2> shortWeights = {1, 1};
    Check(WeightedMean<double>(values, zeroWeights).has_value() == false && WeightedMean<double>(values, shortWeights).has_value() == false, "weighted mean invalid");

    const std::array<double, 5> odd = {5, 1, 4, 2, 3};
    const std::array<double, 4> even = {4, 1, 3, 2};
    Check(Median<double>(odd).value() == 3.0 && Median<double>(even).value() == 2.5, "median odd and even");
    const std::array<int, 7> modes = {3, 1, 3, 2, 2, 5, 1};
    Check(Mode<int>(modes).value() == 1, "mode tie returns smallest");
    const std::array<int, 4> uniqueMode = {7, 7, 7, 1};
    Check(Mode<int>(uniqueMode).value() == 7 && Mode<int>(std::span<const int>()).has_value() == false, "mode");

    const std::array<double, 2> rms = {3, 4};
    const std::array<double, 2> huge = {3e200, 4e200};
    Check(Near(RootMeanSquare<double>(rms).value(), std::sqrt(12.5), 1e-15) && Near(RootMeanSquare<double>(huge).value() / 1e200, std::sqrt(12.5), 1e-14), "RMS without overflow");

    const std::array<double, 5> x = {1, 2, 3, 4, 5};
    const std::array<double, 5> y = {2, 4, 6, 8, 10};
    const std::array<double, 5> negative = {5, 4, 3, 2, 1};
    const std::array<double, 5> constant = {1, 1, 1, 1, 1};
    Check(Covariance<double>(x, y, VarianceKind::Sample).value() == 5.0 && Covariance<double>(x, y, VarianceKind::Population).value() == 4.0, "covariance");
    Check(Near(Correlation<double>(x, y).value(), 1.0, 1e-15) && Near(Correlation<double>(x, negative).value(), -1.0, 1e-15), "correlation extremes");
    Check(Correlation<double>(x, constant).has_value() == false && Covariance<double>(x, values, VarianceKind::Sample).has_value() == false, "correlation invalid");

    // numpy.quantile([3,1,4,1,5,9,2,6], [0.1, 0.25, 0.5, 0.9]) = [1, 1.75, 3.5, 6.9]
    const std::array<double, 8> sample = {3, 1, 4, 1, 5, 9, 2, 6};
    Check(Quantile<double>(sample, 0.1).value() == 1.0 && Quantile<double>(sample, 0.25).value() == 1.75 && Quantile<double>(sample, 0.5).value() == 3.5 && Near(Quantile<double>(sample, 0.9).value(), 6.9, 1e-12), "quantile matches numpy linear");
    Check(Percentile<double>(sample, 25.0).value() == 1.75 && Quantile<double>(sample, 0.0).value() == 1.0 && Quantile<double>(sample, 1.0).value() == 9.0, "percentile and quantile ends");
    Check(Quantile<double>(sample, 1.5).has_value() == false && Quantile<double>(sample, std::nan("")).has_value() == false && Quantile<double>(std::span<const double>(), 0.5).has_value() == false, "quantile invalid");
}

void TestRunningStatistics()
{
    Pcg32 engine(66);
    std::vector<double> data;
    RunningStatistics<double> all;
    RunningStatistics<double> left;
    RunningStatistics<double> right;
    for (int i = 0; i < 1000; ++i)
    {
        const double value = 1e8 + SampleNormal(engine, 0.0, 3.0);
        data.push_back(value);
        all.Add(value);
        if (i < 400)
        {
            left.Add(value);
        }
        else
        {
            right.Add(value);
        }
    }
    const double batchVariance = Variance<double>(data, VarianceKind::Sample).value();
    Check(Near(all.GetMean().value(), Mean<double>(data).value(), 1e-6) && Near(all.GetVariance(VarianceKind::Sample).value(), batchVariance, 1e-6 * batchVariance), "Welford matches batch statistics");
    left.Merge(right);
    Check(left.GetCount() == 1000 && Near(left.GetMean().value(), all.GetMean().value(), 1e-6) && Near(left.GetVariance(VarianceKind::Sample).value(), batchVariance, 1e-6 * batchVariance), "Welford merge");
    Check(all.GetMin().value() == *std::min_element(data.begin(), data.end()) && all.GetMax().value() == *std::max_element(data.begin(), data.end()), "running min max");
    RunningStatistics<double> empty;
    Check(empty.GetMean().has_value() == false && empty.GetVariance(VarianceKind::Population).has_value() == false, "running statistics empty");
    all.Reset();
    Check(all.GetCount() == 0, "running statistics reset");

    MovingAverage<double> moving(3);
    Check(moving.Add(3.0) == 3.0 && moving.Add(6.0) == 4.5 && moving.Add(9.0) == 6.0 && moving.Add(12.0) == 9.0, "moving average window");
    for (int i = 0; i < 100; ++i)
    {
        moving.Add(0.1 * i);
    }
    Check(Near(moving.GetValue().value(), 0.1 * 98, 1e-12) && moving.GetCount() == 3, "moving average after many updates");
    MovingAverage<double> zeroWindow(0);
    Check(zeroWindow.GetWindowSize() == 1 && zeroWindow.GetValue().has_value() == false, "moving average zero window");

    ExponentialMovingAverage<double> ema(0.5);
    Check(ema.Add(10.0) == 10.0 && ema.Add(20.0) == 15.0 && ema.Add(20.0) == 17.5, "EMA update");
    // 半減期 4 サンプル: 0 から 1 へのステップ入力で、4サンプル後に残る差が 1/2 になります。
    ExponentialMovingAverage<double> halfLife = ExponentialMovingAverage<double>::FromHalfLife(4.0);
    halfLife.Add(0.0);
    double response = 0;
    for (int i = 0; i < 4; ++i)
    {
        response = halfLife.Add(1.0);
    }
    Check(Near(response, 0.5, 1e-12), "EMA half life");
    Check(ExponentialMovingAverage<double>(2.0).GetAlpha() == 1.0, "EMA invalid alpha");
}

void TestRegression()
{
    const std::array<double, 5> x = {1000001, 1000002, 1000003, 1000004, 1000005};
    const std::array<double, 5> y = {3, 5, 7, 9, 11};
    const std::optional<LinearRegressionResult<double>> line = LinearRegression<double>(x, y);
    Check(line.has_value() == true && Near(line->m_Slope, 2.0, 1e-9) && Near(line->m_Intercept, -1999999.0, 1e-3) && Near(line->m_RSquared, 1.0, 1e-12), "linear regression with offset");
    const std::array<double, 4> noisyX = {0, 1, 2, 3};
    const std::array<double, 4> noisyY = {1, 2, 2, 4};
    const std::optional<LinearRegressionResult<double>> noisy = LinearRegression<double>(noisyX, noisyY);
    // 最小二乗の傾き Sxy/Sxx = 4.5/5 = 0.9、切片 2.25 - 0.9·1.5 = 0.9、R² = 4.5²/(5·4.75)。
    Check(noisy.has_value() == true && Near(noisy->m_Slope, 0.9, 1e-14) && Near(noisy->m_Intercept, 0.9, 1e-14) && Near(noisy->m_RSquared, 20.25 / 23.75, 1e-14), "linear regression least squares");
    const std::array<double, 3> sameX = {2, 2, 2};
    const std::array<double, 3> anyY = {1, 2, 3};
    Check(LinearRegression<double>(sameX, anyY).has_value() == false, "linear regression degenerate x");

    std::vector<double> px;
    std::vector<double> py;
    for (int i = -10; i <= 10; ++i)
    {
        const double value = i * 0.1;
        px.push_back(value);
        py.push_back(1.5 - 2.0 * value + 0.5 * value * value - 0.25 * value * value * value);
    }
    const std::optional<DenseVector<double, 4>> cubic = PolynomialRegression<3, double>(px, py);
    Check(cubic.has_value() == true && Near((*cubic)[0], 1.5, 1e-12) && Near((*cubic)[1], -2.0, 1e-12) && Near((*cubic)[2], 0.5, 1e-12) && Near((*cubic)[3], -0.25, 1e-12), "polynomial regression recovers cubic");
    const std::array<double, 4> repeatedX = {1, 1, 2, 2};
    const std::array<double, 4> repeatedY = {1, 2, 3, 4};
    Check(PolynomialRegression<2, double>(repeatedX, repeatedY).has_value() == false, "polynomial regression rank deficient");
    Check(PolynomialRegression<3, double>(std::span<const double>(px.data(), 3), std::span<const double>(py.data(), 3)).has_value() == false, "polynomial regression too few points");
}

void TestSignal()
{
    const std::array<double, 3> a = {1, 2, 3};
    const std::array<double, 3> b = {0, 1, 0.5};
    // numpy.convolve / numpy.correlate(a, b, 'full') と同じ値です。
    const std::vector<double> convolution = Convolve<double>(a, b);
    const std::vector<double> commuted = Convolve<double>(b, a);
    const std::vector<double> correlation = CrossCorrelate<double>(a, b);
    Check(convolution == std::vector<double>{0, 1, 2.5, 4, 1.5} && commuted == convolution, "convolution matches numpy and commutes");
    Check(correlation == std::vector<double>{0.5, 2, 3.5, 3, 0}, "cross correlation matches numpy");
    Check(Convolve<double>(a, std::span<const double>()).empty() == true, "convolution empty");

    using Complex = std::complex<double>;
    std::vector<Complex> delta(8, Complex(0, 0));
    delta[0] = Complex(1, 0);
    const std::vector<Complex> flat = Dft<double>(delta);
    Check(std::all_of(flat.begin(), flat.end(), [](const Complex& value) { return std::abs(value - Complex(1, 0)) < 1e-15; }), "DFT of delta is flat");
    Pcg32 engine(5);
    std::vector<Complex> signal(64);
    for (Complex& value : signal)
    {
        value = Complex(SampleNormal(engine, 0.0, 1.0), SampleNormal(engine, 0.0, 1.0));
    }
    const std::vector<Complex> reference = Dft<double>(signal);
    std::vector<Complex> fast = signal;
    Check(Fft<double>(fast) == true, "FFT accepts power of two");
    double fftError = 0;
    double signalEnergy = 0;
    double spectrumEnergy = 0;
    for (std::size_t i = 0; i < signal.size(); ++i)
    {
        fftError = std::max(fftError, std::abs(fast[i] - reference[i]));
        signalEnergy += std::norm(signal[i]);
        spectrumEnergy += std::norm(fast[i]);
    }
    Check(fftError < 1e-12, "FFT matches DFT");
    // Parseval: Σ|x|² = (1/N)Σ|X|²
    Check(Near(signalEnergy, spectrumEnergy / signal.size(), 1e-10 * signalEnergy), "FFT Parseval");
    Check(InverseFft<double>(fast) == true, "inverse FFT");
    const std::vector<Complex> inverse = InverseDft<double>(reference);
    double roundTrip = 0;
    for (std::size_t i = 0; i < signal.size(); ++i)
    {
        roundTrip = std::max({roundTrip, std::abs(fast[i] - signal[i]), std::abs(inverse[i] - signal[i])});
    }
    Check(roundTrip < 1e-13, "FFT and DFT round trip");
    // 周波数 5 の余弦波は X[5] と X[N-5] にだけ N/2 の成分を持ちます。
    std::vector<Complex> cosine(32);
    for (std::size_t n = 0; n < cosine.size(); ++n)
    {
        cosine[n] = Complex(std::cos(2 * 3.141592653589793 * 5 * n / 32.0), 0);
    }
    Fft<double>(cosine);
    Check(Near(cosine[5].real(), 16, 1e-12) && Near(cosine[27].real(), 16, 1e-12) && std::abs(cosine[4]) < 1e-12, "FFT sinusoid bins");
    std::vector<Complex> notPowerOfTwo(12);
    std::vector<Complex> single(1, Complex(3, 1));
    Check(Fft<double>(notPowerOfTwo) == false && Fft<double>(std::span<Complex>()) == false && Fft<double>(single) == true && single[0] == Complex(3, 1), "FFT size contract");

    // 定常入力に対し、ローパスは入力値へ収束し、ハイパスは 0 へ減衰します。
    LowPassFilter<double> lowPass = LowPassFilter<double>::FromCutoff(10.0, 1000.0);
    HighPassFilter<double> highPass = HighPassFilter<double>::FromCutoff(10.0, 1000.0);
    double low = 0;
    double high = 0;
    for (int i = 0; i < 2000; ++i)
    {
        low = lowPass.Process(1.0);
        high = highPass.Process(1.0);
    }
    Check(Near(low, 1.0, 1e-9) && Near(high, 0.0, 1e-9), "low / high pass DC response");
    // 遮断周波数より十分高い周波数ではローパスが減衰し、ハイパスが通過します。
    lowPass.Reset();
    highPass.Reset();
    double lowPeak = 0;
    double highPeak = 0;
    for (int i = 0; i < 4000; ++i)
    {
        const double input = std::sin(2 * 3.141592653589793 * 200 * i / 1000.0);
        const double lowOut = lowPass.Process(input);
        const double highOut = highPass.Process(input);
        if (i > 2000)
        {
            lowPeak = std::max(lowPeak, std::abs(lowOut));
            highPeak = std::max(highPeak, std::abs(highOut));
        }
    }
    Check(lowPeak < 0.2 && highPeak > 0.9, "low / high pass frequency response");
    Check(LowPassFilter<double>(-1.0).GetAlpha() == 1.0 && HighPassFilter<double>(1.0).GetAlpha() == 0.0, "filter invalid alpha");

    const std::vector<double> kernel = GaussianKernel(2.0);
    Check(kernel.size() == 13 && Near(std::accumulate(kernel.begin(), kernel.end(), 0.0), 1.0, 1e-15) && kernel[0] == kernel[12] && kernel[6] > kernel[5], "Gaussian kernel normalized and symmetric");
    Check(GaussianKernel(0.0).empty() == true && GaussianKernel(1.0, 2).size() == 5, "Gaussian kernel radius");
    const std::vector<double> flatSignal(20, 3.0);
    const std::vector<double> filtered = GaussianFilter<double>(flatSignal, 1.5);
    Check(std::all_of(filtered.begin(), filtered.end(), [](double value) { return Near(value, 3.0, 1e-14); }), "Gaussian filter preserves constant");
    std::vector<double> impulse(21, 0.0);
    impulse[10] = 1.0;
    const std::vector<double> blurred = GaussianFilter<double>(impulse, 1.0);
    Check(Near(blurred[10], GaussianKernel(1.0)[3], 1e-15) && Near(std::accumulate(blurred.begin(), blurred.end(), 0.0), 1.0, 1e-14), "Gaussian filter impulse response");
}

// ===== Phase 33: グラフィックス向け数学 =====
void TestColorAndToneMapping()
{
    Check(LinearToSRGB(0.0) == 0.0 && Near(LinearToSRGB(1.0), 1.0, 1e-15) && Near(SRGBToLinear(1.0), 1.0, 1e-15), "sRGB endpoints");
    // 1.055·0.5^(1/2.4) - 0.055 = 0.7353569830...
    Check(Near(LinearToSRGB(0.5), 0.735356983, 1e-9) && Near(SRGBToLinear(0.5), 0.214041140, 1e-9), "sRGB reference values");
    double maxRoundTrip = 0;
    for (int i = 0; i <= 1000; ++i)
    {
        const double value = i / 1000.0;
        maxRoundTrip = std::max(maxRoundTrip, std::abs(SRGBToLinear(LinearToSRGB(value)) - value));
    }
    Check(maxRoundTrip < 1e-12, "sRGB round trip");
    // 区分境界の前後で値がほぼ連続（IEC 61966-2-1 の定数では境界の差は 1e-7 程度）であること。
    Check(Near(LinearToSRGB(0.0031308), LinearToSRGB(std::nextafter(0.0031308, 1.0)), 1e-6) && Near(SRGBToLinear(0.04045), SRGBToLinear(std::nextafter(0.04045, 1.0)), 1e-6), "sRGB piecewise continuity");
    Check(ApplyExposure(0.25, 2.0) == 1.0 && ApplyExposure(1.0, -1.0) == 0.5, "exposure");

    Check(ToneMapReinhard(1.0) == 0.5 && ToneMapReinhard(-1.0) == 0.0, "Reinhard");
    Check(Near(ToneMapReinhardExtended(4.0, 4.0), 1.0, 1e-15) && ToneMapReinhardExtended(8.0, 4.0) == 1.0 && ToneMapReinhardExtended(1.0, 0.0) == 0.5, "Reinhard extended white point");
    Check(ToneMapAcesApproximation(0.0) == 0.0 && ToneMapAcesApproximation(100.0) == 1.0, "ACES approximation range");
    bool isMonotonic = true;
    double previousAces = 0;
    double previousReinhard = 0;
    for (int i = 1; i <= 200; ++i)
    {
        const double x = i * 0.05;
        isMonotonic = isMonotonic && ToneMapAcesApproximation(x) >= previousAces && ToneMapReinhard(x) > previousReinhard;
        previousAces = ToneMapAcesApproximation(x);
        previousReinhard = ToneMapReinhard(x);
    }
    Check(isMonotonic, "tone mapping monotonic");
}

void TestBrdfTerms()
{
    Check(Near(FresnelDielectric(1.0, 1.5), 0.04, 1e-15) && Near(FresnelF0FromIor(1.5), 0.04, 1e-15), "Fresnel normal incidence");
    Check(Near(FresnelDielectric(0.0, 1.5), 1.0, 1e-15) && Near(FresnelDielectric(0.7, 1.0), 0.0, 1e-15), "Fresnel grazing and matched index");
    // ガラス内部から空気へ（eta = 1/1.5）は臨界角 asin(1/1.5) ≈ 41.8° を超えると全反射です。
    Check(FresnelDielectric(std::cos(50.0 * 3.141592653589793 / 180), 1.0 / 1.5) == 1.0 && FresnelDielectric(std::cos(30.0 * 3.141592653589793 / 180), 1.0 / 1.5) < 1.0, "Fresnel total internal reflection");
    Check(std::isnan(FresnelDielectric(0.5, -1.0)) == true, "Fresnel invalid eta");
    Check(FresnelSchlick(1.0, 0.04) == 0.04 && FresnelSchlick(0.0, 0.04) == 1.0, "Schlick endpoints");
    double maxSchlickError = 0;
    for (int i = 0; i <= 100; ++i)
    {
        const double cosTheta = i / 100.0;
        maxSchlickError = std::max(maxSchlickError, std::abs(FresnelSchlick(cosTheta, FresnelF0FromIor(1.5)) - FresnelDielectric(cosTheta, 1.5)));
    }
    // 屈折率 1.5 の誘電体では Schlick 近似と厳密式の差は全角度で数%以内です。
    Check(maxSchlickError < 0.05, "Schlick approximates exact Fresnel");

    // 法線分布の正規化 ∫ D(h)(n·h) dω = 2π ∫₀¹ D(μ) μ dμ = 1（μ = cosθ）。
    const std::array<double, 4> alphas = {0.05, 0.2, 0.5, 1.0};
    bool isNormalized = true;
    for (const double alpha : alphas)
    {
        const QuadratureResult<double> ggx = IntegrateAdaptiveGaussKronrod([&](double mu) { return 2 * 3.141592653589793 * DistributionGGX(mu, alpha) * mu; }, 0.0, 1.0, 1e-10, 256);
        const QuadratureResult<double> beckmann = IntegrateAdaptiveGaussKronrod([&](double mu) { return 2 * 3.141592653589793 * DistributionBeckmann(mu, alpha) * mu; }, 0.0, 1.0, 1e-10, 256);
        isNormalized = isNormalized && Near(ggx.m_Value, 1.0, 1e-7) && Near(beckmann.m_Value, 1.0, 1e-7);
    }
    Check(isNormalized, "GGX and Beckmann normalization");
    Check(DistributionGGX(-0.5, 0.3) == 0.0 && DistributionGGX(0.5, 0.0) == 0.0 && DistributionBeckmann(0.5, -1.0) == 0.0, "distribution invalid inputs");
    // α = 1 の GGX は一様な 1/π です。
    Check(Near(DistributionGGX(0.3, 1.0), 1.0 / 3.141592653589793, 1e-15), "GGX alpha one is uniform");
}

void TestDepthAndPacking()
{
    const double nearPlane = 0.1;
    const double farPlane = 1000.0;
    const std::array<DepthConvention, 3> conventions = {DepthConvention::ZeroToOne, DepthConvention::ReversedZeroToOne, DepthConvention::NegativeOneToOne};
    bool isRoundTrip = true;
    for (const DepthConvention convention : conventions)
    {
        for (int i = 0; i <= 100; ++i)
        {
            const double z = nearPlane * std::pow(farPlane / nearPlane, i / 100.0);
            const double depth = ViewDepthToDeviceDepth(z, nearPlane, farPlane, convention);
            isRoundTrip = isRoundTrip && Near(LinearizeDepth(depth, nearPlane, farPlane, convention), z, 1e-9 * z);
        }
    }
    Check(isRoundTrip, "depth linearization round trip");
    Check(Near(ViewDepthToDeviceDepth(nearPlane, nearPlane, farPlane, DepthConvention::ZeroToOne), 0.0, 1e-15) && Near(ViewDepthToDeviceDepth(farPlane, nearPlane, farPlane, DepthConvention::ZeroToOne), 1.0, 1e-15), "depth [0,1] endpoints");
    Check(Near(ViewDepthToDeviceDepth(nearPlane, nearPlane, farPlane, DepthConvention::ReversedZeroToOne), 1.0, 1e-15) && Near(ViewDepthToDeviceDepth(farPlane, nearPlane, farPlane, DepthConvention::ReversedZeroToOne), 0.0, 1e-15), "depth reversed endpoints");
    Check(Near(ViewDepthToDeviceDepth(nearPlane, nearPlane, farPlane, DepthConvention::NegativeOneToOne), -1.0, 1e-12) && Near(ViewDepthToDeviceDepth(farPlane, nearPlane, farPlane, DepthConvention::NegativeOneToOne), 1.0, 1e-12), "depth [-1,1] endpoints");
    Check(std::isnan(LinearizeDepth(0.5, 0.0, 10.0, DepthConvention::ZeroToOne)) == true && std::isnan(LinearizeDepth(0.5, 5.0, 1.0, DepthConvention::ZeroToOne)) == true, "depth invalid planes");

    Check(PackUNorm<8>(1.0) == 255 && PackUNorm<8>(0.5) == 128 && PackUNorm<8>(0.0) == 0 && PackUNorm<8>(2.0) == 255 && PackUNorm<8>(-1.0) == 0 && PackUNorm<8>(std::nan("")) == 0, "PackUNorm");
    Check(UnpackUNorm<8, double>(255) == 1.0 && UnpackUNorm<8, double>(0) == 0.0 && Near(UnpackUNorm<16, double>(32768), 32768.0 / 65535.0, 1e-15), "UnpackUNorm");
    Check(PackSNorm<8>(1.0) == 127 && PackSNorm<8>(-1.0) == -127 && PackSNorm<8>(0.0) == 0 && PackSNorm<8>(-3.0) == -127, "PackSNorm");
    Check(UnpackSNorm<8, double>(-128) == -1.0 && UnpackSNorm<8, double>(127) == 1.0 && UnpackSNorm<8, double>(-127) == -1.0, "UnpackSNorm");
    bool isUNormRoundTrip = true;
    for (std::uint32_t i = 0; i < 1024; ++i)
    {
        isUNormRoundTrip = isUNormRoundTrip && PackUNorm<10>(UnpackUNorm<10, float>(i)) == i;
    }
    Check(isUNormRoundTrip, "UNorm round trip");

    // 全ての半精度ビット列（NaN を除く）が float 経由で同じビット列に戻ること。
    bool isHalfRoundTrip = true;
    bool isNaNPreserved = true;
    for (std::uint32_t bits = 0; bits <= 0xffffU; ++bits)
    {
        const std::uint16_t half = static_cast<std::uint16_t>(bits);
        const float value = HalfToFloat(half);
        const bool isNaNBits = (bits & 0x7c00U) == 0x7c00U && (bits & 0x03ffU) != 0;
        if (isNaNBits == true)
        {
            isNaNPreserved = isNaNPreserved && std::isnan(value) == true && std::isnan(HalfToFloat(FloatToHalf(value))) == true;
        }
        else
        {
            isHalfRoundTrip = isHalfRoundTrip && FloatToHalf(value) == half;
        }
    }
    Check(isHalfRoundTrip, "half round trip for all values");
    Check(isNaNPreserved, "half NaN preserved");
    Check(FloatToHalf(1.0f) == 0x3c00 && FloatToHalf(-2.0f) == 0xc000 && FloatToHalf(65504.0f) == 0x7bff && FloatToHalf(-0.0f) == 0x8000, "half known encodings");
    // 65520 は 65504 と ∞ の中間で、最近接偶数丸めにより ∞（0x7c00）になります。numpy.float16(65519.99) は 0x7bff です。
    Check(FloatToHalf(65520.0f) == 0x7c00 && FloatToHalf(65519.99f) == 0x7bff && FloatToHalf(1e10f) == 0x7c00 && FloatToHalf(std::numeric_limits<float>::infinity()) == 0x7c00, "half overflow rounding");
    // 最小非正規化数 2^-24、その半分 2^-25 は偶数丸めで 0、1.5·2^-25 は 2^-24 に丸めます。
    Check(FloatToHalf(std::ldexp(1.0f, -24)) == 0x0001 && FloatToHalf(std::ldexp(1.0f, -25)) == 0x0000 && FloatToHalf(std::ldexp(1.5f, -25)) == 0x0001 && FloatToHalf(std::ldexp(1.0f, -30)) == 0x0000, "half subnormal rounding");
    // 1 + 2^-11 は 1 と次の半精度値 1 + 2^-10 の中間で、偶数側の 1 に丸めます。1 + 3·2^-11 は偶数側の 1 + 2^-9 に丸めます。
    Check(FloatToHalf(1.0f + std::ldexp(1.0f, -11)) == 0x3c00 && FloatToHalf(1.0f + 3 * std::ldexp(1.0f, -11)) == 0x3c02, "half ties to even");
    Check(HalfToFloat(0x7bff) == 65504.0f && HalfToFloat(0x0001) == std::ldexp(1.0f, -24) && HalfToFloat(0x8000) == 0.0f && std::signbit(HalfToFloat(0x8000)) == true, "half decode");
#if defined(__FLT16_MAX__)
    // コンパイラが _Float16 を持つ場合は、その変換（IEEE 754 の既定丸め）と一致することを確認します。
    Pcg32 engine(16);
    bool isCompilerMatched = true;
    for (int i = 0; i < 200000; ++i)
    {
        const float value = std::bit_cast<float>(engine.NextUInt32());
        if (std::isnan(value) == true)
        {
            continue;
        }
        const _Float16 compiler = static_cast<_Float16>(value);
        isCompilerMatched = isCompilerMatched && std::bit_cast<std::uint16_t>(compiler) == FloatToHalf(value);
    }
    Check(isCompilerMatched, "FloatToHalf matches compiler _Float16 conversion");
#endif
}

void TestSphericalFunctions()
{
    const SphericalCoordinates<double> axisX = CartesianToSpherical(Vec3{2, 0, 0});
    const SphericalCoordinates<double> axisZ = CartesianToSpherical(Vec3{0, 0, -3});
    Check(axisX.m_Radius == 2.0 && Near(axisX.m_Polar, 3.141592653589793 / 2, 1e-15) && axisX.m_Azimuth == 0.0, "spherical +X axis");
    Check(axisZ.m_Radius == 3.0 && Near(axisZ.m_Polar, 3.141592653589793, 1e-15) && axisZ.m_Azimuth == 0.0, "spherical -Z axis");
    const SphericalCoordinates<double> origin = CartesianToSpherical(Vec3{0, 0, 0});
    Check(origin.m_Radius == 0.0 && origin.m_Polar == 0.0, "spherical origin");
    Pcg32 engine(77);
    bool isRoundTrip = true;
    for (int i = 0; i < 1000; ++i)
    {
        const Vec3 p{RandomRange(engine, -5.0, 5.0), RandomRange(engine, -5.0, 5.0), RandomRange(engine, -5.0, 5.0)};
        const Vec3 q = SphericalToCartesian(CartesianToSpherical(p));
        isRoundTrip = isRoundTrip && Near(p[0], q[0], 1e-12) && Near(p[1], q[1], 1e-12) && Near(p[2], q[2], 1e-12);
    }
    Check(isRoundTrip, "spherical round trip");

    Check(LegendrePolynomial(0, 0.3) == 1.0 && LegendrePolynomial(1, 0.3) == 0.3 && Near(LegendrePolynomial(2, 0.3), (3 * 0.09 - 1) / 2, 1e-15) && Near(LegendrePolynomial(3, 0.3), (5 * 0.027 - 3 * 0.3) / 2, 1e-15), "Legendre polynomials");
    Check(Near(LegendrePolynomial(10, 1.0), 1.0, 1e-14) && Near(LegendrePolynomial(9, -1.0), -1.0, 1e-14), "Legendre endpoints");
    // 直交性 ∫₋₁¹ P_m P_n dx = 2/(2n+1)·δ_mn（Gauss-Legendre 16点は次数31まで厳密）。
    bool isOrthogonal = true;
    for (unsigned m = 0; m <= 6; ++m)
    {
        for (unsigned n = 0; n <= 6; ++n)
        {
            const double integral = IntegrateGaussLegendre([&](double x) { return LegendrePolynomial(m, x) * LegendrePolynomial(n, x); }, -1.0, 1.0, 16u);
            const double expected = m == n ? 2.0 / (2 * n + 1) : 0.0;
            isOrthogonal = isOrthogonal && Near(integral, expected, 1e-13);
        }
    }
    Check(isOrthogonal, "Legendre orthogonality");
    const double x = 0.6;
    const double s = std::sqrt(1 - x * x);
    Check(Near(AssociatedLegendre(1, 1, x), s, 1e-15) && Near(AssociatedLegendre(2, 1, x), 3 * x * s, 1e-15) && Near(AssociatedLegendre(2, 2, x), 3 * s * s, 1e-15) && Near(AssociatedLegendre(3, 3, x), 15 * s * s * s, 1e-14) && Near(AssociatedLegendre(3, 1, x), 1.5 * (5 * x * x - 1) * s, 1e-14), "associated Legendre without Condon-Shortley phase");
    Check(AssociatedLegendre(2, 3, x) == 0.0 && Near(AssociatedLegendre(4, 0, x), LegendrePolynomial(4, x), 1e-15), "associated Legendre m = 0 and m > l");

    // 一般式と L2 の閉じた式の一致。
    bool isClosedFormMatched = true;
    for (int i = 0; i < 1000; ++i)
    {
        const Vec3 direction = SampleUniformSphere(Vec2{Random01<double>(engine), Random01<double>(engine)});
        const SphericalHarmonicsL2<double> basis = EvaluateSphericalHarmonicsL2(direction);
        for (int l = 0; l <= 2; ++l)
        {
            for (int m = -l; m <= l; ++m)
            {
                isClosedFormMatched = isClosedFormMatched && Near(SphericalHarmonic(l, m, direction), basis[static_cast<std::size_t>(l * (l + 1) + m)], 1e-13);
            }
        }
    }
    Check(isClosedFormMatched, "spherical harmonic closed form matches general formula");
    Check(Near(EvaluateSphericalHarmonicsL2(Vec3{0, 1, 0})[1], std::sqrt(3 / (4 * 3.141592653589793)), 1e-15), "spherical harmonic l = 1 sign convention");
    // 正規直交性: dω = dz dφ として、z は Gauss-Legendre 16点、φ は等間隔64点の中点則で積分します。
    // Y_l^m Y_l'^m' の積は、φ 積分が 0 にならない組（m = m'）では z の6次以下の多項式で、φ については次数 6 以下の三角多項式のため、
    // どちらの求積も丸め誤差を除いて厳密です。
    bool isOrthonormal = true;
    for (int l1 = 0; l1 <= 3; ++l1)
    {
        for (int m1 = -l1; m1 <= l1; ++m1)
        {
            for (int l2 = 0; l2 <= 3; ++l2)
            {
                for (int m2 = -l2; m2 <= l2; ++m2)
                {
                    auto ring = [&](double z)
                    {
                        const int phiCount = 64;
                        const double r = std::sqrt(std::max(0.0, 1 - z * z));
                        double sum = 0;
                        for (int j = 0; j < phiCount; ++j)
                        {
                            const double phi = (j + 0.5) * 2 * 3.141592653589793 / phiCount;
                            const Vec3 point{r * std::cos(phi), r * std::sin(phi), z};
                            sum += SphericalHarmonic(l1, m1, point) * SphericalHarmonic(l2, m2, point);
                        }
                        return sum * 2 * 3.141592653589793 / phiCount;
                    };
                    const double inner = IntegrateGaussLegendre(ring, -1.0, 1.0, 16u);
                    isOrthonormal = isOrthonormal && Near(inner, (l1 == l2 && m1 == m2) ? 1.0 : 0.0, 1e-12);
                }
            }
        }
    }
    Check(isOrthonormal, "spherical harmonics orthonormal (l <= 3)");
    SphericalHarmonicsL2<double> coefficients{};
    coefficients[0] = 2.0;
    coefficients[7] = -0.5;
    const Vec3 direction{0.48, 0.6, 0.64};
    Check(Near(ReconstructSphericalHarmonicsL2(coefficients, direction), 2.0 * SphericalHarmonic(0, 0, direction) - 0.5 * SphericalHarmonic(2, 1, direction), 1e-15), "spherical harmonics reconstruction");
    Check(SphericalHarmonic(1, 2, direction) == 0.0 && SphericalHarmonic(-1, 0, direction) == 0.0, "spherical harmonic invalid indices");
}

// float でのインスタンス化を確認します（定数式・型変換が float でも成り立つこと）。
void TestFloatInstantiation()
{
    Pcg32 engine(1);
    const float normal = SampleNormal(engine, 0.0f, 1.0f);
    const DenseVector<float, 3> direction = SampleCosineHemisphere(DenseVector<float, 2>{0.3f, 0.7f});
    const float perlin = PerlinNoise(0.3f, 0.6f, 0.9f, 1u);
    const float simplex = SimplexNoise(0.3f, 0.6f, 1u) + SimplexNoise(0.3f, 0.6f, 0.9f, 1u);
    const WorleyResult<float> worley = WorleyNoise(0.3f, 0.6f, 1u);
    const float tile = TileablePerlinNoise(0.3f, 0.6f, 4, 4, 1u) + ValueNoise(0.3f, 0.6f, 0.9f, 1u);
    const std::array<float, 4> values = {1.0f, 2.0f, 3.0f, 4.0f};
    const float variance = Variance<float>(values, VarianceKind::Sample).value();
    const float quantile = Quantile<float>(values, 0.5f).value();
    std::vector<std::complex<float>> spectrum(8, std::complex<float>(1.0f, 0.0f));
    const bool isFft = Fft<float>(spectrum);
    const float graphics = LinearToSRGB(0.5f) + DistributionGGX(0.8f, 0.3f) + FresnelDielectric(0.5f, 1.5f) + LinearizeDepth(0.5f, 0.1f, 100.0f, DepthConvention::ReversedZeroToOne) + SphericalHarmonic(2, -1, direction);
    const float sobol = Sobol<float>(0xffffffffU, 0);
    Check(std::isfinite(normal + direction[2] + perlin + simplex + worley.m_F1 + tile + variance + quantile + graphics) == true && isFft == true && spectrum[0].real() == 8.0f && sobol < 1.0f, "float instantiation");
}
}

int main()
{
    TestRandomEngines();
    TestUniformDistributions();
    TestContinuousDistributions();
    TestDiscreteDistributions();
    TestWeightedRandom();
    TestShuffle();
    TestGeometricSampling();
    TestLowDiscrepancy();
    TestPoissonDisk();
    TestStratifiedAndMonteCarlo();
    TestPerlinNoise();
    TestSimplexValueWorley();
    TestFractalTileableCurl();
    TestDescriptiveStatistics();
    TestRunningStatistics();
    TestRegression();
    TestSignal();
    TestColorAndToneMapping();
    TestBrdfTerms();
    TestDepthAndPacking();
    TestSphericalFunctions();
    TestFloatInstantiation();
    if (g_FailureCount != 0)
    {
        std::fprintf(stderr, "MathStage7Tests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("MathStage7Tests passed\n");
    return 0;
}
