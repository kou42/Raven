#include "Raven/Math/Math.h"
#include <array>
#include <cstdio>
#include <limits>

using namespace Raven::math;

static_assert(NextPowerOfTwo(0u) == 1u);
static_assert(NextPowerOfTwo(9u) == 16u);
static_assert(NextPowerOfTwo(std::numeric_limits<unsigned>::max()) == std::nullopt);
static_assert(PrevPowerOfTwo(9u) == 8u);
static_assert(IsPowerOfTwo(8u) && IsPowerOfTwo(0u) == false);
static_assert(AlignUp(9u, 8u) == 16u && AlignDown(9u, 8u) == 8u);
static_assert(AlignUp(9u, 3u) == std::nullopt);
static_assert(AlignUp(std::numeric_limits<unsigned>::max(), 8u) == std::nullopt);
static_assert(IsAligned(16u, 8u) && IsAligned(0u, 0u) == false);
static_assert(CeilDiv(-7, 3) == -2 && FloorDiv(-7, 3) == -3);
static_assert(CeilDiv(7, -3) == -2 && FloorDiv(7, -3) == -3);
static_assert(CeilDiv(7u, 3u) == 3u && FloorDiv(7u, 3u) == 2u);
static_assert(FloorDiv(1, 0) == std::nullopt);
static_assert(CeilDiv(std::numeric_limits<int>::min(), -1) == std::nullopt);
static_assert(GCD(-12, 18) == 6u && LCM(-12, 18) == 36u);
static_assert(GCD(std::numeric_limits<int>::min(), 0) == Abs(std::numeric_limits<int>::min()));
static_assert(LCM(std::numeric_limits<unsigned>::max(), 2u) == std::nullopt);
static_assert(PopCount(7u) == 3 && CountLeadingZeros(0u) == std::numeric_limits<unsigned>::digits);
static_assert(CountTrailingZeros(8u) == 3 && ReverseBits(std::uint8_t{1}) == 128);
static_assert(MortonDecode2D(MortonEncode2D(0xffffffffu, 123u)).m_X == 0xffffffffu);
static_assert(MortonDecode2D(MortonEncode2D(0xffffffffu, 123u)).m_Y == 123u);
static_assert(MortonDecode3D(*MortonEncode3D(1, 2, 3))->m_Z == 3);
static_assert(MortonEncode3D(1u << 21, 0, 0) == std::nullopt);
static_assert(MortonDecode3D(std::uint64_t{1} << 63) == std::nullopt);

template <std::floating_point T>
bool CheckRounding()
{
    return Floor(T{-1.25}) == T{-2} && Ceil(T{-1.25}) == T{-1}
        && Round(T{-1.5}) == T{-2} && Trunc(T{-1.5}) == T{-1}
        && Frac(T{-1.25}) == T{0.75} && Fmod(T{-5}, T{3}) == T{-2}
        && PositiveMod(T{-5}, T{3}) == T{1}
        && PositiveMod(T{-6}, T{3}) == T{0}
        && Wrap(T{5}, T{2}, T{5}) == T{2}
        && Wrap(T{1}, T{2}, T{5}) == T{4}
        && Repeat(T{-1}, T{4}) == T{3}
        && PingPong(T{5}, T{4}) == T{3}
        && Snap(T{-1.5}, T{1}) == T{-2}
        && Quantize(T{1.25}, T{0.5}) == T{1.5}
        && IsNaN(PositiveMod(T{1}, T{0}))
        && IsNaN(Wrap(T{1}, T{2}, T{2}))
        && IsNaN(PingPong(T{1}, T{-1}))
        && IsNaN(Snap(T{1}, T{0}));
}

template <std::floating_point T>
bool CheckNumeric()
{
    const T inf = InfinityV<T>;
    const T nan = NaNV<T>;
    const T max = std::numeric_limits<T>::max();
    const std::array<T, 3> values{max / T{4}, T{1}, -max / T{4}};
    const std::array<T, 3> ordinary{T{1}, T{2}, T{3}};
    return NearlyEqual(T{100}, T{101}, T{0}, T{0.02})
        && NearlyEqual(max, -max, T{0}, T{1}) == false
        && NearlyEqual(inf, inf, T{0}, T{0})
        && NearlyEqual(nan, nan, T{1}, T{1}) == false
        && NearlyZero(T{0.01}, T{0.02})
        && AbsoluteError(T{3}, T{2}) == T{1}
        && RelativeError(T{3}, T{2}) == T{0.5}
        && IsInf(RelativeError(T{1}, T{0}))
        && Ulp(T{1}) == MachineEpsilonV<T>
        && IsFinite(T{1}) && IsNormal(T{1}) && IsNaN(nan) && IsInf(inf)
        && SafeDivide(T{1}, T{0}, T{-1}) == T{-1}
        && SafeDivide(max, T{0.5}, T{-1}) == T{-1}
        && SafeReciprocal(T{2}) == T{0.5}
        && SafeSqrt(T{-1}, T{7}) == T{7}
        && NextAfter(T{1}, T{2}) > T{1}
        && KahanSum<T>(ordinary) == T{6}
        && NeumaierSum<T>(values) == T{1};
}

int main()
{
    if (CheckRounding<float>() == false || CheckRounding<double>() == false || CheckRounding<long double>() == false
        || CheckNumeric<float>() == false || CheckNumeric<double>() == false || CheckNumeric<long double>() == false
        || UlpDistance(0.0, -0.0) != 0u || UlpDistance(1.0, NextAfter(1.0, 2.0)) != 1u
        || UlpDistance(-std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::denorm_min()) != 2u
        || UlpDistance(InfinityV<double>, 1.0) != std::nullopt)
    {
        std::fputs("MathStage1 tests failed\n", stderr);
        return 1;
    }
    std::puts("MathStage1 tests passed");
    return 0;
}
