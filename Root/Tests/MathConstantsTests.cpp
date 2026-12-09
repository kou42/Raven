#include "Raven/Math/MathConstants.h"
#include "Raven/Math/Math.h"

#include <cmath>
#include <cstdio>
#include <type_traits>

namespace
{
using namespace Raven::math;

template <typename T>
concept HasPi = requires { PiV<T>; };

static_assert(HasPi<float>);
static_assert(HasPi<double>);
static_assert(HasPi<long double>);
static_assert(HasPi<int> == false);
static_assert(std::is_same_v<decltype(Pi), const float>);
static_assert(std::is_same_v<decltype(Epsilon), const float>);
static_assert(Pi == 3.14159265358979323846f);
static_assert(Epsilon == 1e-6f);
static_assert(ToRadians(90.0f) == 90.0f * Pi / 180.0f);
static_assert(ToDegrees(Pi) == Pi * 180.0f / Pi);

template <typename T>
constexpr bool CheckConstants()
{
    // 独立した高精度リテラルを参照値とし、派生定数の丸めも検証します。
    return PiV<T> == static_cast<T>(3.141592653589793238462643383279502884L)
        && TwoPiV<T> == static_cast<T>(6.283185307179586476925286766559005768L)
        && HalfPiV<T> == static_cast<T>(1.570796326794896619231321691639751442L)
        && QuarterPiV<T> == static_cast<T>(0.785398163397448309615660845819875721L)
        && InvPiV<T> == static_cast<T>(0.318309886183790671537767526745028724L)
        && InvTwoPiV<T> == static_cast<T>(0.159154943091895335768883763372514362L)
        && EV<T> == static_cast<T>(2.718281828459045235360287471352662498L)
        && Ln2V<T> == static_cast<T>(0.693147180559945309417232121458176568L)
        && Ln10V<T> == static_cast<T>(2.302585092994045684017991454684364208L)
        && Sqrt2V<T> == static_cast<T>(1.414213562373095048801688724209698079L)
        && Sqrt3V<T> == static_cast<T>(1.732050807568877293527446341505872367L)
        && InvSqrt2V<T> == static_cast<T>(0.707106781186547524400844362104849039L)
        && GoldenRatioV<T> == static_cast<T>(1.618033988749894848204586834365638118L)
        && DegToRadV<T> == static_cast<T>(0.017453292519943295769236907684886127L)
        && RadToDegV<T> == static_cast<T>(57.29577951308232087679815481410517L)
        && MachineEpsilonV<T> == std::numeric_limits<T>::epsilon()
        && std::is_same_v<decltype(PiV<T>), const T>;
}

static_assert(CheckConstants<float>());
static_assert(CheckConstants<double>());
static_assert(CheckConstants<long double>());

template <typename T>
bool CheckSpecialValues()
{
    return std::isinf(InfinityV<T>) && InfinityV<T> > T{0}
        && std::isnan(NaNV<T>);
}
}

int main()
{
    // Release でも検証を実行するため assert に依存しません。
    if (CheckSpecialValues<float>() == false
        || CheckSpecialValues<double>() == false
        || CheckSpecialValues<long double>() == false
        || NearlyEqual(1.0f, 1.0f) == false
        || NearlyEqual(1.0f, 2.0f) == true)
    {
        std::fputs("MathConstants tests failed\n", stderr);
        return 1;
    }
    std::puts("MathConstants tests passed");
    return 0;
}
