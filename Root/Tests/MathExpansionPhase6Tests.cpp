#include "Raven/Math/Approximation/Bernstein.h"
#include "Raven/Math/MathCurve.h"
#include "Raven/Math/Signal/OrthonormalTransforms.h"

#include <array>
#include <cfenv>
#include <cstdio>
#include <numeric>

namespace
{
using namespace Raven::math;
int g_Failures = 0;

void Check(bool isValid, const char* pDescription)
{
    if (isValid == false)
    {
        ++g_Failures;
        std::fprintf(stderr, "Math expansion phase 6 failed: %s\n", pDescription);
    }
}

template<std::floating_point T>
void TestIntervals()
{
    const auto a = *Interval<T>::Create(T{-3}, T{4});
    const auto b = *Interval<T>::Create(T{-2}, T{5});
    const auto d = *Interval<T>::Create(T{-4}, T{-2});
    const auto add = IntervalAdd(a, b);
    const auto subtract = IntervalSubtract(a, b);
    const auto multiply = IntervalMultiply(a, b);
    const auto divide = IntervalDivide(a, d);
    Check(add.has_value() && add->Lower() < T{-5} && add->Upper() > T{9} &&
          subtract.has_value() && subtract->Lower() < T{-8} && subtract->Upper() > T{6} &&
          multiply.has_value() && multiply->Lower() < T{-15} && multiply->Upper() > T{20} &&
          divide.has_value() && divide->Lower() < T{-2} && divide->Upper() > T{1.5},
          "outward interval endpoint arithmetic");

    constexpr T max = std::numeric_limits<T>::max();
    const auto large = *Interval<T>::Create(max, max);
    Check(IntervalDivide(a, b).has_value() == false && IntervalAdd(large, large).has_value() == false &&
          Interval<T>::Create(T{2}, T{1}).has_value() == false &&
          Interval<T>::Create(T{}, std::numeric_limits<T>::infinity()).has_value() == false &&
          Interval<T>::Create(std::numeric_limits<T>::quiet_NaN(), T{}).has_value() == false,
          "zero divisor, overflow and invalid interval rejection");

    const int saved = std::fegetround();
    const auto one = *Interval<T>::Create(T{1}, T{1});
    const auto two = *Interval<T>::Create(T{2}, T{2});
    const T subnormal = std::numeric_limits<T>::denorm_min();
    const auto sub = *Interval<T>::Create(subnormal, subnormal);
    const T epsilon = std::numeric_limits<T>::epsilon();
    const auto halfUlp = *Interval<T>::Create(epsilon * T{0.5}, epsilon * T{0.5});
    for (const int mode : {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO})
    {
        const bool hasMode = std::fesetround(mode) == 0;
        const auto addition = IntervalAdd(one, halfUlp);
        const auto underflow = IntervalDivide(sub, two);
        Check(hasMode && addition.has_value() && addition->Contains(T{1}) &&
              addition->Contains(T{1} + epsilon) && underflow.has_value() && underflow->Contains(T{}) &&
              underflow->Contains(subnormal) && std::fegetround() == mode,
              "half-ULP and subnormal containment without changing rounding mode");
    }
    Check(std::fesetround(saved) == 0, "restore original rounding mode");
}

template<std::floating_point T>
void TestBernstein()
{
    constexpr T tolerance = T{64} * std::numeric_limits<T>::epsilon();
    const std::array<T, 4> coefficients{-2, 1, 4, 3};
    const auto parameter = *Interval<T>::Create(T{0.25}, T{0.75});
    const auto bounds = BoundBernstein<T>(coefficients, parameter);
    const auto split = SplitBernstein<T>(coefficients, T{0.25});
    const auto quadratic = std::array<T, 3>{1, 4, -1};
    Check(EvaluateBernstein<T>(coefficients, T{}) == coefficients.front() &&
          EvaluateBernstein<T>(coefficients, T{1}) == coefficients.back() &&
          split.has_value() && split->m_Left.back() == split->m_Right.front(),
          "Bernstein endpoints and split junction");
    Check(bounds.has_value() && bounds->Lower() >= T{-2} && bounds->Upper() <= T{4},
          "restricted range lies inside control hull");
    for (int i = 0; i <= 32; ++i)
    {
        const T t = static_cast<T>(i) / T{32};
        const auto cubic = EvaluateBernstein<T>(coefficients, t);
        const auto quad = EvaluateBernstein<T>(quadratic, t);
        const T reference = CubicBezier(T{-2}, T{1}, T{4}, T{3}, static_cast<float>(t));
        const T quadReference = QuadraticBezier(T{1}, T{4}, T{-1}, static_cast<float>(t));
        Check(cubic.has_value() && quad.has_value() && std::abs(*cubic - reference) <= tolerance &&
              std::abs(*quad - quadReference) <= tolerance, "agrees with existing Bezier evaluation");
        if (bounds.has_value() && cubic.has_value() && parameter.Contains(t))
        {
            Check(bounds->Contains(*cubic), "interval Bernstein contains Bezier sample");
        }
        if (split.has_value() && cubic.has_value())
        {
            const auto value = t <= T{0.25} ? EvaluateBernstein<T>(split->m_Left, T{4} * t) :
                EvaluateBernstein<T>(split->m_Right, (t - T{0.25}) / T{0.75});
            Check(value.has_value() && std::abs(*value - *cubic) <= tolerance, "split reparameterization");
        }
    }
    const auto narrow = BoundBernstein<T>(std::array<T, 2>{0, 1},
        *Interval<T>::Create(T{0.25}, T{0.5}));
    Check(narrow.has_value() && narrow->Contains(T{0.25}) && narrow->Contains(T{0.5}) &&
          narrow->Lower() > T{0.24f} && narrow->Upper() < T{0.51f} &&
          SplitBernstein<T>({}, T{}).has_value() == false &&
          EvaluateBernstein<T>(coefficients, T{-1}).has_value() == false, "linear range and malformed coefficients");
}

template<std::floating_point T>
void TestTransforms()
{
    constexpr T tolerance = T{512} * std::numeric_limits<T>::epsilon();
    const auto near = [&](T a, T b) { return std::abs(a - b) <= tolerance; };
    std::array<T, 4> values{1, 3, 5, 7};
    const auto original = values;
    const std::array<T, 4> expected{8, -4, -Sqrt2V<T>, -Sqrt2V<T>};
    std::array<T, 4> work{};
    Check(HaarTransform<T>(values, work) && std::ranges::equal(values, expected, near) &&
          near(std::inner_product(values.begin(), values.end(), values.begin(), T{}), T{84}),
          "Haar coefficient order and energy");
    auto coarse = values;
    coarse[2] = T{};
    coarse[3] = T{};
    Check(InverseHaarTransform<T>(coarse, work) &&
          std::ranges::equal(coarse, std::array<T, 4>{2, 2, 6, 6}, near),
          "Haar coarse reconstruction without fine coefficients");
    Check(InverseHaarTransform<T>(values, work) && std::ranges::equal(values, original, near) &&
          HaarTransform<T>(values, values) == false &&
          HaarTransform<T>(std::span{values}.first(3), work) == false, "Haar inverse and invalid buffer");

    for (const auto length : {std::size_t{1}, std::size_t{4}, std::size_t{7}, std::size_t{16}})
    {
        const auto plan = DctPlan<T>::Create(length);
        Check(plan.has_value(), "DCT plan");
        if (plan.has_value() == false)
        {
            continue;
        }
        std::vector<T> input(length);
        for (std::size_t i = 0; i < length; ++i)
        {
            input[i] = std::sin(static_cast<T>(i) * T{0.5}) + T{0.25};
        }
        auto transformed = input;
        std::vector<std::complex<T>> scratch(plan->GetScratchSize());
        Check(plan->Execute(transformed, scratch, FftDirection::Forward, FftExecution::Simd), "DCT execution");
        for (std::size_t k = 0; k < length; ++k)
        {
            T expectedBin{};
            for (std::size_t n = 0; n < length; ++n)
            {
                const T phase = PiV<T> * static_cast<T>(k) * (static_cast<T>(n) + T{0.5}) / static_cast<T>(length);
                expectedBin += input[n] * std::cos(phase);
            }
            expectedBin *= std::sqrt((k == 0 ? T{1} : T{2}) / static_cast<T>(length));
            Check(near(transformed[k], expectedBin), "orthonormal DCT-II matches direct sum");
        }
        Check(near(std::inner_product(transformed.begin(), transformed.end(), transformed.begin(), T{}),
                   std::inner_product(input.begin(), input.end(), input.begin(), T{})), "DCT energy");
        auto dcOnly = transformed;
        std::ranges::fill(std::span{dcOnly}.subspan(1), T{});
        const T mean = std::accumulate(input.begin(), input.end(), T{}) / static_cast<T>(length);
        Check(plan->Execute(dcOnly, scratch, FftDirection::Inverse) &&
              std::ranges::all_of(dcOnly, [&](T value) { return near(value, mean); }), "DCT DC-only reconstruction");
        Check(plan->Execute(transformed, scratch, FftDirection::Inverse) &&
              std::ranges::equal(transformed, input, near), "DCT inverse including arbitrary length");
    }
    Check(DctPlan<T>::Create(0).has_value() == false, "empty DCT rejected");
    const auto largePlan = DctPlan<T>::Create(2);
    const T large = std::numeric_limits<T>::max() * T{0.625};
    std::array largeInput{large, large};
    std::vector<std::complex<T>> largeScratch(largePlan->GetScratchSize());
    Check(largePlan->Execute(largeInput, largeScratch) && near(largeInput[0] / large, Sqrt2V<T>) &&
          largePlan->Execute(largeInput, largeScratch, FftDirection::Inverse) &&
          near(largeInput[0] / large, T{1}) && near(largeInput[1] / large, T{1}),
          "DC normalization avoids an overflowing unnormalized sum");
}
}

int main()
{
    TestIntervals<float>();
    TestIntervals<double>();
    TestBernstein<float>();
    TestBernstein<double>();
    TestTransforms<float>();
    TestTransforms<double>();
    if (g_Failures == 0)
    {
        std::puts("Math expansion phase 6 tests passed");
    }
    return g_Failures == 0 ? 0 : 1;
}
