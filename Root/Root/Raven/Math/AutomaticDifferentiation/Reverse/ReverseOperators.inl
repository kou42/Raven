#pragma once
namespace Raven::math
{
namespace detail
{
// 2項演算の記録先 Tape を返します。無効・別 Tape の組み合わせは nullptr です。
template<std::floating_point T>
Tape<T>* CommonTape(const Variable<T>& a, const Variable<T>& b) noexcept
{
    if (a.IsValid() == false || b.IsValid() == false || a.GetTape() != b.GetTape())
    {
        return nullptr;
    }
    return a.GetTape();
}

// 1項演算（値 value、局所偏微分 partial）を a の Tape へ記録します。
template<std::floating_point T>
Variable<T> RecordUnary(const Variable<T>& a, T value, T partial)
{
    if (a.IsValid() == false)
    {
        return Variable<T>();
    }
    return a.GetTape()->Record(value, a, partial);
}

// 2項演算を共通の Tape へ記録します。
template<std::floating_point T>
Variable<T> RecordBinary(const Variable<T>& a, const Variable<T>& b, T value, T partialA, T partialB)
{
    Tape<T>* pTape = CommonTape(a, b);
    if (pTape == nullptr)
    {
        return Variable<T>();
    }
    return pTape->Record(value, a, partialA, b, partialB);
}
}

template<std::floating_point T>
Variable<T> operator+(const Variable<T>& a)
{
    return a;
}

template<std::floating_point T>
Variable<T> operator-(const Variable<T>& a)
{
    return detail::RecordUnary(a, -a.GetValue(), T(-1));
}

template<std::floating_point T>
Variable<T> operator+(const Variable<T>& a, const Variable<T>& b)
{
    return detail::RecordBinary(a, b, a.GetValue() + b.GetValue(), T(1), T(1));
}

template<std::floating_point T>
Variable<T> operator-(const Variable<T>& a, const Variable<T>& b)
{
    return detail::RecordBinary(a, b, a.GetValue() - b.GetValue(), T(1), T(-1));
}

template<std::floating_point T>
Variable<T> operator*(const Variable<T>& a, const Variable<T>& b)
{
    const T x = a.GetValue();
    const T y = b.GetValue();
    return detail::RecordBinary(a, b, x * y, y, x);
}

template<std::floating_point T>
Variable<T> operator/(const Variable<T>& a, const Variable<T>& b)
{
    const T y = b.GetValue();
    const T value = a.GetValue() / y;
    return detail::RecordBinary(a, b, value, 1 / y, -value / y);
}

template<std::floating_point T, Scalar TScalar>
Variable<T> operator+(const Variable<T>& a, TScalar b)
{
    return detail::RecordUnary(a, a.GetValue() + static_cast<T>(b), T(1));
}

template<std::floating_point T, Scalar TScalar>
Variable<T> operator+(TScalar a, const Variable<T>& b)
{
    return b + a;
}

template<std::floating_point T, Scalar TScalar>
Variable<T> operator-(const Variable<T>& a, TScalar b)
{
    return detail::RecordUnary(a, a.GetValue() - static_cast<T>(b), T(1));
}

template<std::floating_point T, Scalar TScalar>
Variable<T> operator-(TScalar a, const Variable<T>& b)
{
    return detail::RecordUnary(b, static_cast<T>(a) - b.GetValue(), T(-1));
}

template<std::floating_point T, Scalar TScalar>
Variable<T> operator*(const Variable<T>& a, TScalar b)
{
    const T s = static_cast<T>(b);
    return detail::RecordUnary(a, a.GetValue() * s, s);
}

template<std::floating_point T, Scalar TScalar>
Variable<T> operator*(TScalar a, const Variable<T>& b)
{
    return b * a;
}

template<std::floating_point T, Scalar TScalar>
Variable<T> operator/(const Variable<T>& a, TScalar b)
{
    const T s = static_cast<T>(b);
    return detail::RecordUnary(a, a.GetValue() / s, 1 / s);
}

template<std::floating_point T, Scalar TScalar>
Variable<T> operator/(TScalar a, const Variable<T>& b)
{
    const T y = b.GetValue();
    const T value = static_cast<T>(a) / y;
    return detail::RecordUnary(b, value, -value / y);
}

template<std::floating_point T>
bool operator==(const Variable<T>& a, const Variable<T>& b) noexcept
{
    return a.GetValue() == b.GetValue();
}

template<std::floating_point T, Scalar TScalar>
bool operator==(const Variable<T>& a, TScalar b) noexcept
{
    return a.GetValue() == static_cast<T>(b);
}

template<std::floating_point T>
std::partial_ordering operator<=>(const Variable<T>& a, const Variable<T>& b) noexcept
{
    return a.GetValue() <=> b.GetValue();
}

template<std::floating_point T, Scalar TScalar>
std::partial_ordering operator<=>(const Variable<T>& a, TScalar b) noexcept
{
    return a.GetValue() <=> static_cast<T>(b);
}

template<std::floating_point T>
Variable<T> Sin(const Variable<T>& a)
{
    const T x = a.GetValue();
    return detail::RecordUnary(a, Sin(x), Cos(x));
}

template<std::floating_point T>
Variable<T> Cos(const Variable<T>& a)
{
    const T x = a.GetValue();
    return detail::RecordUnary(a, Cos(x), -Sin(x));
}

template<std::floating_point T>
Variable<T> Tan(const Variable<T>& a)
{
    const T value = Tan(a.GetValue());
    return detail::RecordUnary(a, value, 1 + value * value);
}

template<std::floating_point T>
Variable<T> Exp(const Variable<T>& a)
{
    const T value = Exp(a.GetValue());
    return detail::RecordUnary(a, value, value);
}

template<std::floating_point T>
Variable<T> Log(const Variable<T>& a)
{
    const T x = a.GetValue();
    return detail::RecordUnary(a, Log(x), 1 / x);
}

template<std::floating_point T>
Variable<T> Sqrt(const Variable<T>& a)
{
    const T value = Sqrt(a.GetValue());
    return detail::RecordUnary(a, value, 1 / (2 * value));
}

template<std::floating_point T, Scalar TScalar>
Variable<T> Pow(const Variable<T>& a, TScalar exponent)
{
    const T p = static_cast<T>(exponent);
    const T x = a.GetValue();
    if (p == 0)
    {
        return detail::RecordUnary(a, T(1), T(0));
    }
    return detail::RecordUnary(a, Pow(x, p), p * Pow(x, p - 1));
}

template<std::floating_point T>
Variable<T> Pow(const Variable<T>& a, const Variable<T>& b)
{
    const T x = a.GetValue();
    const T y = b.GetValue();
    const T value = Pow(x, y);
    return detail::RecordBinary(a, b, value, y * value / x, value * Log(x));
}

template<std::floating_point T>
Variable<T> Abs(const Variable<T>& a)
{
    const T x = a.GetValue();
    T partial = 0;
    if (x < 0)
    {
        partial = -1;
    }
    else if (x > 0)
    {
        partial = 1;
    }
    return detail::RecordUnary(a, std::abs(x), partial);
}
}
