#include "Raven/Math/Math.h"
#include <array>
#include <cstdio>
#include <limits>

using namespace Raven::math;

static_assert(Lerp(2.0, 4.0, 0.5) == 3.0);
static_assert(LerpClamped(2.0, 4.0, 2.0) == 4.0);
static_assert(SmoothStep(0.5) == 0.5 && SmootherStep(0.5) == 0.5);
static_assert(ToRadians(90.0f) == 90.0f * Pi / 180.0f);

template <std::floating_point T>
bool CheckStage2()
{
    const T tolerance = T{128} * MachineEpsilonV<T>;
    const auto close = [tolerance](T a, T b)
    {
        return NearlyEqual(a, b, tolerance, tolerance);
    };
    const T pi = PiV<T>;
    const T tiny = MachineEpsilonV<T> / T{4};
    const T max = std::numeric_limits<T>::max();
    const auto sc = SinCos(pi / T{2});
    const auto one = SmoothDamp(T{0}, T{1}, T{0}, T{1}, T{1});
    const auto half = SmoothDamp(T{0}, T{1}, T{0}, T{1}, T{0.5});
    const auto two = SmoothDamp(half.m_Value, T{1}, half.m_Velocity, T{1}, T{0.5});
    if (close(sc.m_Sin, T{1}) == false || close(sc.m_Cos, T{0}) == false
        || close(Tan(pi / T{4}), T{1}) == false
        || close(Asin(T{1}), pi / T{2}) == false
        || close(Acos(T{0}), pi / T{2}) == false
        || close(Atan(T{1}), pi / T{4}) == false
        || close(Atan2(T{1}, T{-1}), T{3} * pi / T{4}) == false
        || SafeAsin(T{2}) != Asin(T{1}) || SafeAcos(T{-2}) != Acos(T{-1})
        || IsNaN(SafeAsin(InfinityV<T>)) == false
        || SinPi(T{1001}) != T{0} || SinPi(T{-0.5}) != T{-1}
        || CosPi(T{0.5}) != T{0} || CosPi(T{1001}) != T{-1}
        || Sinc(T{0}) != T{1} || close(Sinc(tiny), T{1}) == false
        || close(Exp(T{1}), EV<T>) == false || Exp2(T{3}) != T{8}
        || Expm1(tiny) == T{0} || Log1p(tiny) == T{0}
        || close(Log(EV<T>), T{1}) == false || Log2(T{8}) != T{3}
        || close(Log10(T{100}), T{2}) == false || close(LogBase(T{27}, T{3}), T{3}) == false
        || IsNaN(LogBase(T{2}, T{1})) == false || IsNaN(Log(T{-1})) == false
        || IsInf(Exp(max)) == false
        || close(Asinh(Sinh(T{1})), T{1}) == false
        || close(Acosh(Cosh(T{1})), T{1}) == false
        || close(Atanh(Tanh(T{1})), T{1}) == false
        || close(ToRadians<T>(T{180}), pi) == false
        || close(ToDegrees<T>(pi), T{180}) == false
        || NormalizeAngleSigned(pi) != -pi
        || close(NormalizeAnglePositive(-pi / T{2}), T{3} * pi / T{2}) == false
        || DeltaAngle(T{0}, pi) != -pi
        || close(LerpAngle(T{0}, pi, T{0.5}), -pi / T{2}) == false
        || close(LerpAngleClamped(T{0}, pi, T{2}), -pi) == false
        || close(MoveTowardsAngle(T{0}, pi, T{0.5}), T{-0.5}) == false
        || close(UnwrapAngle(TwoPiV<T>, T{0.5}), TwoPiV<T> + T{0.5}) == false
        || InverseLerp(-max, max, T{0}) != T{0.5}
        || IsNaN(InverseLerp(T{1}, T{1}, T{1})) == false
        || Remap(T{5}, T{0}, T{10}, T{0}, T{2}) != T{1}
        || RemapClamped(T{15}, T{0}, T{10}, T{0}, T{2}) != T{2}
        || Bilerp(std::array<T,4>{T{0},T{2},T{4},T{6}}, T{0.5}, T{0.5}) != T{3}
        || Trilerp(std::array<T,8>{T{0},T{2},T{4},T{6},T{8},T{10},T{12},T{14}}, T{0.5}, T{0.5}, T{0.5}) != T{7}
        || MoveTowards(T{0}, T{2}, T{1}) != T{1}
        || HalfLifeDecay(T{8}, T{2}, T{2}) != T{4}
        || close(ExpDecay(T{1}, T{1}, T{1}), T{1}/EV<T>) == false
        || close(Damp(Damp(T{0}, T{1}, T{2}, T{0.5}), T{1}, T{2}, T{0.5}), Damp(T{0}, T{1}, T{2}, T{1})) == false
        || close(one.m_Value, two.m_Value) == false || close(one.m_Velocity, two.m_Velocity) == false)
    {
        return false;
    }
    using Ease = T(*)(T) noexcept;
    const std::array<Ease,30> functions{
        EaseInSine<T>,
        EaseOutSine<T>,
        EaseInOutSine<T>,
        EaseInQuad<T>,
        EaseOutQuad<T>,
        EaseInOutQuad<T>,
        EaseInCubic<T>,
        EaseOutCubic<T>,
        EaseInOutCubic<T>,
        EaseInQuart<T>,
        EaseOutQuart<T>,
        EaseInOutQuart<T>,
        EaseInQuint<T>,
        EaseOutQuint<T>,
        EaseInOutQuint<T>,
        EaseInExpo<T>,
        EaseOutExpo<T>,
        EaseInOutExpo<T>,
        EaseInCirc<T>,
        EaseOutCirc<T>,
        EaseInOutCirc<T>,
        EaseInBack<T>,
        EaseOutBack<T>,
        EaseInOutBack<T>,
        EaseInElastic<T>,
        EaseOutElastic<T>,
        EaseInOutElastic<T>,
        EaseInBounce<T>,
        EaseOutBounce<T>,
        EaseInOutBounce<T>
    };
    for (const auto function : functions)
    {
        if (function(T{0}) != T{0} || function(T{1}) != T{1}
            || function(T{-1}) != T{0} || function(T{2}) != T{1}
            || IsFinite(function(T{0.5})) == false || IsNaN(function(NaNV<T>)) == false)
        {
            return false;
        }
    }
    return EaseInBack(T{0.25}) < T{0} && EaseOutBack(T{0.75}) > T{1};
}

int main()
{
    if (CheckStage2<float>() == false || CheckStage2<double>() == false || CheckStage2<long double>() == false)
    {
        std::fputs("MathStage2 tests failed\n", stderr);
        return 1;
    }
    std::puts("MathStage2 tests passed");
    return 0;
}
