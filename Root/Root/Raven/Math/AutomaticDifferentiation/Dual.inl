#pragma once
namespace Raven::math
{
template<class TValue>
template<Scalar TScalar>
constexpr Dual<TValue>::Dual(TScalar value) noexcept
    : m_Value(value)
    , m_Derivative(0)
{
}

template<class TValue>
constexpr Dual<TValue>::Dual(const TValue& value, const TValue& derivative) noexcept
    : m_Value(value)
    , m_Derivative(derivative)
{
}

template<class TValue>
constexpr Dual<TValue>& Dual<TValue>::operator+=(const Dual& other) noexcept
{
    *this = *this + other;
    return *this;
}

template<class TValue>
constexpr Dual<TValue>& Dual<TValue>::operator-=(const Dual& other) noexcept
{
    *this = *this - other;
    return *this;
}

template<class TValue>
constexpr Dual<TValue>& Dual<TValue>::operator*=(const Dual& other) noexcept
{
    *this = *this * other;
    return *this;
}

template<class TValue>
constexpr Dual<TValue>& Dual<TValue>::operator/=(const Dual& other) noexcept
{
    *this = *this / other;
    return *this;
}

template<class TValue>
constexpr auto ValueOf(const TValue& value) noexcept
{
    if constexpr (std::floating_point<TValue> || std::integral<TValue>)
    {
        return value;
    }
    else
    {
        return ValueOf(value.m_Value);
    }
}

template<class TValue>
constexpr Dual<TValue> operator+(const Dual<TValue>& a) noexcept
{
    return a;
}

template<class TValue>
constexpr Dual<TValue> operator-(const Dual<TValue>& a) noexcept
{
    return {-a.m_Value, -a.m_Derivative};
}

template<class TValue>
constexpr Dual<TValue> operator+(const Dual<TValue>& a, const Dual<TValue>& b) noexcept
{
    return {a.m_Value + b.m_Value, a.m_Derivative + b.m_Derivative};
}

template<class TValue>
constexpr Dual<TValue> operator-(const Dual<TValue>& a, const Dual<TValue>& b) noexcept
{
    return {a.m_Value - b.m_Value, a.m_Derivative - b.m_Derivative};
}

template<class TValue>
constexpr Dual<TValue> operator*(const Dual<TValue>& a, const Dual<TValue>& b) noexcept
{
    return {a.m_Value * b.m_Value, a.m_Derivative * b.m_Value + a.m_Value * b.m_Derivative};
}

template<class TValue>
constexpr Dual<TValue> operator/(const Dual<TValue>& a, const Dual<TValue>& b) noexcept
{
    const TValue value = a.m_Value / b.m_Value;
    // (a'b - ab')/b² = (a' - (a/b)·b')/b として、b² の overflow を避けます。
    return {value, (a.m_Derivative - value * b.m_Derivative) / b.m_Value};
}

template<class TValue, Scalar TScalar>
constexpr Dual<TValue> operator+(const Dual<TValue>& a, TScalar b) noexcept
{
    return {a.m_Value + b, a.m_Derivative};
}

template<class TValue, Scalar TScalar>
constexpr Dual<TValue> operator+(TScalar a, const Dual<TValue>& b) noexcept
{
    return {a + b.m_Value, b.m_Derivative};
}

template<class TValue, Scalar TScalar>
constexpr Dual<TValue> operator-(const Dual<TValue>& a, TScalar b) noexcept
{
    return {a.m_Value - b, a.m_Derivative};
}

template<class TValue, Scalar TScalar>
constexpr Dual<TValue> operator-(TScalar a, const Dual<TValue>& b) noexcept
{
    return {a - b.m_Value, -b.m_Derivative};
}

template<class TValue, Scalar TScalar>
constexpr Dual<TValue> operator*(const Dual<TValue>& a, TScalar b) noexcept
{
    return {a.m_Value * b, a.m_Derivative * b};
}

template<class TValue, Scalar TScalar>
constexpr Dual<TValue> operator*(TScalar a, const Dual<TValue>& b) noexcept
{
    return {a * b.m_Value, a * b.m_Derivative};
}

template<class TValue, Scalar TScalar>
constexpr Dual<TValue> operator/(const Dual<TValue>& a, TScalar b) noexcept
{
    return {a.m_Value / b, a.m_Derivative / b};
}

template<class TValue, Scalar TScalar>
constexpr Dual<TValue> operator/(TScalar a, const Dual<TValue>& b) noexcept
{
    const TValue value = a / b.m_Value;
    return {value, -value * b.m_Derivative / b.m_Value};
}

template<class TValue>
constexpr bool operator==(const Dual<TValue>& a, const Dual<TValue>& b) noexcept
{
    return ValueOf(a) == ValueOf(b);
}

template<class TValue, Scalar TScalar>
constexpr bool operator==(const Dual<TValue>& a, TScalar b) noexcept
{
    return ValueOf(a) == b;
}

template<class TValue>
constexpr std::partial_ordering operator<=>(const Dual<TValue>& a, const Dual<TValue>& b) noexcept
{
    return ValueOf(a) <=> ValueOf(b);
}

template<class TValue, Scalar TScalar>
constexpr std::partial_ordering operator<=>(const Dual<TValue>& a, TScalar b) noexcept
{
    using TBase = typename DualTraits<TValue>::Base;
    return ValueOf(a) <=> static_cast<TBase>(b);
}

template<class TValue>
Dual<TValue> Sin(const Dual<TValue>& a) noexcept
{
    return {Sin(a.m_Value), Cos(a.m_Value) * a.m_Derivative};
}

template<class TValue>
Dual<TValue> Cos(const Dual<TValue>& a) noexcept
{
    return {Cos(a.m_Value), -Sin(a.m_Value) * a.m_Derivative};
}

template<class TValue>
Dual<TValue> Tan(const Dual<TValue>& a) noexcept
{
    const TValue value = Tan(a.m_Value);
    // tan' = 1 + tan² は cos² で割る形より cos = 0 近傍の桁落ちに強い形です。
    return {value, (1 + value * value) * a.m_Derivative};
}

template<class TValue>
Dual<TValue> Exp(const Dual<TValue>& a) noexcept
{
    const TValue value = Exp(a.m_Value);
    return {value, value * a.m_Derivative};
}

template<class TValue>
Dual<TValue> Log(const Dual<TValue>& a) noexcept
{
    return {Log(a.m_Value), a.m_Derivative / a.m_Value};
}

template<class TValue>
Dual<TValue> Sqrt(const Dual<TValue>& a) noexcept
{
    const TValue value = Sqrt(a.m_Value);
    return {value, a.m_Derivative / (2 * value)};
}

template<class TValue, Scalar TScalar>
Dual<TValue> Pow(const Dual<TValue>& a, TScalar exponent) noexcept
{
    using TBase = typename DualTraits<TValue>::Base;
    const TBase p = static_cast<TBase>(exponent);
    if (p == 0)
    {
        // x⁰ = 1 は x = 0 も含めて定数とし、0·∞ による NaN を避けます。
        return {TValue(1), TValue(0)};
    }
    return {Pow(a.m_Value, p), p * Pow(a.m_Value, p - 1) * a.m_Derivative};
}

template<class TValue>
Dual<TValue> Pow(const Dual<TValue>& a, const Dual<TValue>& b) noexcept
{
    const TValue value = Pow(a.m_Value, b.m_Value);
    return {value, value * (b.m_Derivative * Log(a.m_Value) + b.m_Value * a.m_Derivative / a.m_Value)};
}

template<class TValue>
Dual<TValue> Abs(const Dual<TValue>& a) noexcept
{
    const auto value = ValueOf(a);
    if (value < 0)
    {
        return -a;
    }
    if (value > 0)
    {
        return a;
    }
    return {a.m_Value, a.m_Derivative * 0};
}
}
