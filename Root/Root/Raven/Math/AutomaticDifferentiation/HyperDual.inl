#pragma once
namespace Raven::math
{
namespace detail
{
// 1変数関数 f を Hyper-Dual 数に適用します。value = f(a)、first = f'(a)、second = f''(a) です。
// f(a + bε₁ + cε₂ + dε₁ε₂) = f(a) + f'(a)b·ε₁ + f'(a)c·ε₂ + (f'(a)d + f''(a)bc)·ε₁ε₂
template<std::floating_point T>
constexpr HyperDual<T> ApplyHyperDual(const HyperDual<T>& a, T value, T first, T second) noexcept
{
    return {value, first * a.m_E1, first * a.m_E2, first * a.m_E1E2 + second * a.m_E1 * a.m_E2};
}
}

template<std::floating_point T>
template<Scalar TScalar>
constexpr HyperDual<T>::HyperDual(TScalar value) noexcept
    : m_Value(static_cast<T>(value))
{
}

template<std::floating_point T>
constexpr HyperDual<T>::HyperDual(T value, T e1, T e2, T e1e2) noexcept
    : m_Value(value)
    , m_E1(e1)
    , m_E2(e2)
    , m_E1E2(e1e2)
{
}

template<std::floating_point T>
constexpr HyperDual<T> operator-(const HyperDual<T>& a) noexcept
{
    return {-a.m_Value, -a.m_E1, -a.m_E2, -a.m_E1E2};
}

template<std::floating_point T>
constexpr HyperDual<T> operator+(const HyperDual<T>& a, const HyperDual<T>& b) noexcept
{
    return {a.m_Value + b.m_Value, a.m_E1 + b.m_E1, a.m_E2 + b.m_E2, a.m_E1E2 + b.m_E1E2};
}

template<std::floating_point T>
constexpr HyperDual<T> operator-(const HyperDual<T>& a, const HyperDual<T>& b) noexcept
{
    return {a.m_Value - b.m_Value, a.m_E1 - b.m_E1, a.m_E2 - b.m_E2, a.m_E1E2 - b.m_E1E2};
}

template<std::floating_point T>
constexpr HyperDual<T> operator*(const HyperDual<T>& a, const HyperDual<T>& b) noexcept
{
    return {a.m_Value * b.m_Value,
        a.m_Value * b.m_E1 + a.m_E1 * b.m_Value,
        a.m_Value * b.m_E2 + a.m_E2 * b.m_Value,
        a.m_Value * b.m_E1E2 + a.m_E1 * b.m_E2 + a.m_E2 * b.m_E1 + a.m_E1E2 * b.m_Value};
}

template<std::floating_point T>
constexpr HyperDual<T> operator/(const HyperDual<T>& a, const HyperDual<T>& b) noexcept
{
    // 1/x の値・1階・2階微分は 1/x、-1/x²、2/x³ です。
    const T inverse = 1 / b.m_Value;
    const HyperDual<T> reciprocal = detail::ApplyHyperDual(b, inverse, -inverse * inverse, 2 * inverse * inverse * inverse);
    return a * reciprocal;
}

template<std::floating_point T, Scalar TScalar>
constexpr HyperDual<T> operator+(const HyperDual<T>& a, TScalar b) noexcept
{
    return {a.m_Value + static_cast<T>(b), a.m_E1, a.m_E2, a.m_E1E2};
}

template<std::floating_point T, Scalar TScalar>
constexpr HyperDual<T> operator+(TScalar a, const HyperDual<T>& b) noexcept
{
    return b + a;
}

template<std::floating_point T, Scalar TScalar>
constexpr HyperDual<T> operator-(const HyperDual<T>& a, TScalar b) noexcept
{
    return {a.m_Value - static_cast<T>(b), a.m_E1, a.m_E2, a.m_E1E2};
}

template<std::floating_point T, Scalar TScalar>
constexpr HyperDual<T> operator-(TScalar a, const HyperDual<T>& b) noexcept
{
    return {static_cast<T>(a) - b.m_Value, -b.m_E1, -b.m_E2, -b.m_E1E2};
}

template<std::floating_point T, Scalar TScalar>
constexpr HyperDual<T> operator*(const HyperDual<T>& a, TScalar b) noexcept
{
    const T s = static_cast<T>(b);
    return {a.m_Value * s, a.m_E1 * s, a.m_E2 * s, a.m_E1E2 * s};
}

template<std::floating_point T, Scalar TScalar>
constexpr HyperDual<T> operator*(TScalar a, const HyperDual<T>& b) noexcept
{
    return b * a;
}

template<std::floating_point T, Scalar TScalar>
constexpr HyperDual<T> operator/(const HyperDual<T>& a, TScalar b) noexcept
{
    const T s = static_cast<T>(b);
    return {a.m_Value / s, a.m_E1 / s, a.m_E2 / s, a.m_E1E2 / s};
}

template<std::floating_point T, Scalar TScalar>
constexpr HyperDual<T> operator/(TScalar a, const HyperDual<T>& b) noexcept
{
    return HyperDual<T>(a) / b;
}

template<std::floating_point T>
constexpr bool operator==(const HyperDual<T>& a, const HyperDual<T>& b) noexcept
{
    return a.m_Value == b.m_Value;
}

template<std::floating_point T, Scalar TScalar>
constexpr bool operator==(const HyperDual<T>& a, TScalar b) noexcept
{
    return a.m_Value == static_cast<T>(b);
}

template<std::floating_point T>
constexpr std::partial_ordering operator<=>(const HyperDual<T>& a, const HyperDual<T>& b) noexcept
{
    return a.m_Value <=> b.m_Value;
}

template<std::floating_point T, Scalar TScalar>
constexpr std::partial_ordering operator<=>(const HyperDual<T>& a, TScalar b) noexcept
{
    return a.m_Value <=> static_cast<T>(b);
}

template<std::floating_point T>
HyperDual<T> Sin(const HyperDual<T>& a) noexcept
{
    const T s = Sin(a.m_Value);
    const T c = Cos(a.m_Value);
    return detail::ApplyHyperDual(a, s, c, -s);
}

template<std::floating_point T>
HyperDual<T> Cos(const HyperDual<T>& a) noexcept
{
    const T s = Sin(a.m_Value);
    const T c = Cos(a.m_Value);
    return detail::ApplyHyperDual(a, c, -s, -c);
}

template<std::floating_point T>
HyperDual<T> Tan(const HyperDual<T>& a) noexcept
{
    const T t = Tan(a.m_Value);
    const T first = 1 + t * t;
    return detail::ApplyHyperDual(a, t, first, 2 * t * first);
}

template<std::floating_point T>
HyperDual<T> Exp(const HyperDual<T>& a) noexcept
{
    const T e = Exp(a.m_Value);
    return detail::ApplyHyperDual(a, e, e, e);
}

template<std::floating_point T>
HyperDual<T> Log(const HyperDual<T>& a) noexcept
{
    const T inverse = 1 / a.m_Value;
    return detail::ApplyHyperDual(a, Log(a.m_Value), inverse, -inverse * inverse);
}

template<std::floating_point T>
HyperDual<T> Sqrt(const HyperDual<T>& a) noexcept
{
    const T root = Sqrt(a.m_Value);
    const T first = 1 / (2 * root);
    return detail::ApplyHyperDual(a, root, first, -first / (2 * a.m_Value));
}

template<std::floating_point T, Scalar TScalar>
HyperDual<T> Pow(const HyperDual<T>& a, TScalar exponent) noexcept
{
    const T p = static_cast<T>(exponent);
    if (p == 0)
    {
        return HyperDual<T>(1);
    }
    const T value = Pow(a.m_Value, p);
    const T first = p * Pow(a.m_Value, p - 1);
    const T second = p == 1 ? T(0) : p * (p - 1) * Pow(a.m_Value, p - 2);
    return detail::ApplyHyperDual(a, value, first, second);
}

template<std::floating_point T>
HyperDual<T> Pow(const HyperDual<T>& a, const HyperDual<T>& b) noexcept
{
    return Exp(b * Log(a));
}

template<std::floating_point T>
HyperDual<T> Abs(const HyperDual<T>& a) noexcept
{
    if (a.m_Value < 0)
    {
        return -a;
    }
    if (a.m_Value > 0)
    {
        return a;
    }
    return {a.m_Value, 0, 0, 0};
}
}
