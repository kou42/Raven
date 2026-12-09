#include "Raven/Math/MathScalar.h"

#include <cstdio>
#include <limits>

using namespace Raven::math;

static_assert(Abs(std::numeric_limits<int>::min()) == static_cast<unsigned>(std::numeric_limits<int>::max()) + 1u);
static_assert(Abs(static_cast<signed char>(-128)) == 128u);
static_assert(Abs(-3) == 3u);
static_assert(Abs(3u) == 3u);
static_assert(Sign(-2) == -1 && Sign(0u) == 0 && Sign(2u) == 1);
static_assert(Min(2, 3) == 2 && Max(2, 3) == 3);
static_assert(MinMax(3, 2).m_Min == 2 && MinMax(3, 2).m_Max == 3);
static_assert(Clamp(-1, 0, 2) == 0 && Clamp(3, 0, 2) == 2 && Clamp(1, 0, 2) == 1);
static_assert(Saturate(2.0) == 1.0 && Saturate(-2.0) == 0.0);
static_assert(Square(3.0) == 9.0 && Cube(-2.0) == -8.0);
static_assert(Reciprocal(4.0) == 0.25);
static_assert(Scalar<bool> == false);

template <typename T>
concept HasSquare = requires(T value) { Square(value); };
static_assert(HasSquare<int> == false);

template <std::floating_point T>
bool CheckFloating()
{
    const T nan = std::numeric_limits<T>::quiet_NaN();
    const T inf = std::numeric_limits<T>::infinity();
    const T large = std::numeric_limits<T>::max() / T{4};
    const T tiny = std::numeric_limits<T>::min();
    const T epsilon = std::numeric_limits<T>::epsilon();
    return Abs(T{-3}) == T{3}
        && std::signbit(Abs(-T{0})) == false
        && Sign(nan) == 0 && Sign(-T{0}) == 0
        && std::signbit(CopySign(T{0}, T{-1}))
        && std::isnan(Min(nan, T{1}))
        && Min(T{1}, nan) == T{1}
        && std::isnan(Clamp(nan, T{0}, T{1}))
        && Sqrt(T{4}) == T{2}
        && std::isnan(Sqrt(T{-1}))
        && InvSqrt(T{4}) == T{0.5}
        && std::isinf(InvSqrt(T{0}))
        && std::fabs(Cbrt(T{-8}) + T{2}) <= T{8} * epsilon
        && Pow(T{2}, T{3}) == T{8}
        && std::isnan(Pow(T{-2}, T{0.5}))
        && Reciprocal(T{4}) == T{0.25}
        && Reciprocal(-T{0}) == -inf
        && std::fabs(Hypot(T{3}, T{4}) - T{5}) <= T{8} * epsilon
        && std::fabs(Hypot(T{1}, T{2}, T{2}) - T{3}) <= T{8} * epsilon
        && std::isfinite(Hypot(large, large))
        && Hypot(tiny, tiny) > tiny
        && Fma(T{1} + epsilon, T{1} - epsilon, T{-1}) == -epsilon * epsilon
        && std::isinf(Square(std::numeric_limits<T>::max()));
}

int main()
{
    if (CheckFloating<float>() == false || CheckFloating<double>() == false || CheckFloating<long double>() == false)
    {
        std::fputs("MathScalar tests failed\n", stderr);
        return 1;
    }
    std::puts("MathScalar tests passed");
    return 0;
}
