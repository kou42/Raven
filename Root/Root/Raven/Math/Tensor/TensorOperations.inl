#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
namespace Raven::math::tensor
{
namespace detail
{
// 成分ごとの二項演算です。
template<class TOperation, class T, std::size_t... Extents>
constexpr Tensor<T, Extents...> Componentwise(const Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b, TOperation operation)
{
    Tensor<T, Extents...> result;
    for (std::size_t i = 0; i < Tensor<T, Extents...>::Size; ++i)
    {
        result.m_Values[i] = operation(a.m_Values[i], b.m_Values[i]);
    }
    return result;
}

// 値の並びの Frobenius ノルムです。Tensor と Matrix で共有します。
template<std::floating_point T, std::size_t N>
T FrobeniusNormOf(const std::array<T, N>& values)
{
    // 非有限値を含む場合は正規化できないため、単純な二乗和で NaN / +inf をそのまま返します。
    bool isFinite = true;
    for (const T& value : values)
    {
        if (std::isfinite(value) == false)
        {
            isFinite = false;
        }
    }
    if (isFinite == false)
    {
        T sum = 0;
        for (const T& value : values)
        {
            sum += value * value;
        }
        return std::sqrt(sum);
    }

    T scale = 0;
    for (const T& value : values)
    {
        scale = std::max(scale, std::abs(value));
    }
    if (scale == T(0))
    {
        return T(0);
    }
    // 最大絶対値で割ってから二乗和を取り、溢れ・アンダーフローを避けます。
    T sum = 0;
    for (const T& value : values)
    {
        const T scaled = value / scale;
        sum += scaled * scaled;
    }
    return scale * std::sqrt(sum);
}
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...> operator+(const Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b)
{
    return detail::Componentwise(a, b, [](const T& x, const T& y)
    {
        return x + y;
    });
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...> operator-(const Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b)
{
    return detail::Componentwise(a, b, [](const T& x, const T& y)
    {
        return x - y;
    });
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...> operator-(const Tensor<T, Extents...>& value)
{
    Tensor<T, Extents...> result;
    for (std::size_t i = 0; i < Tensor<T, Extents...>::Size; ++i)
    {
        result.m_Values[i] = -value.m_Values[i];
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...> operator*(const Tensor<T, Extents...>& value, const std::type_identity_t<T>& scalar)
{
    Tensor<T, Extents...> result;
    for (std::size_t i = 0; i < Tensor<T, Extents...>::Size; ++i)
    {
        result.m_Values[i] = value.m_Values[i] * scalar;
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...> operator*(const std::type_identity_t<T>& scalar, const Tensor<T, Extents...>& value)
{
    Tensor<T, Extents...> result;
    for (std::size_t i = 0; i < Tensor<T, Extents...>::Size; ++i)
    {
        result.m_Values[i] = scalar * value.m_Values[i];
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...> operator/(const Tensor<T, Extents...>& value, const std::type_identity_t<T>& scalar)
{
    Tensor<T, Extents...> result;
    for (std::size_t i = 0; i < Tensor<T, Extents...>::Size; ++i)
    {
        result.m_Values[i] = value.m_Values[i] / scalar;
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...>& operator+=(Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b)
{
    a = a + b;
    return a;
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...>& operator-=(Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b)
{
    a = a - b;
    return a;
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...>& operator*=(Tensor<T, Extents...>& value, const std::type_identity_t<T>& scalar)
{
    value = value * scalar;
    return value;
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...> HadamardProduct(const Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b)
{
    return detail::Componentwise(a, b, [](const T& x, const T& y)
    {
        return x * y;
    });
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr T FrobeniusInner(const Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b)
{
    T sum{};
    for (std::size_t i = 0; i < Tensor<T, Extents...>::Size; ++i)
    {
        sum = sum + a.m_Values[i] * b.m_Values[i];
    }
    return sum;
}

template<Raven::math::detail::VectorElement T, std::size_t Rows, std::size_t Cols>
constexpr T FrobeniusInner(const Matrix<T, Rows, Cols>& a, const Matrix<T, Rows, Cols>& b)
{
    T sum{};
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            sum = sum + a[row][column] * b[row][column];
        }
    }
    return sum;
}

template<std::floating_point T, std::size_t... Extents>
T FrobeniusNorm(const Tensor<T, Extents...>& value)
{
    return detail::FrobeniusNormOf(value.m_Values);
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
T FrobeniusNorm(const Matrix<T, Rows, Cols>& value)
{
    return detail::FrobeniusNormOf(ToTensor(value).m_Values);
}

template<std::floating_point T, std::size_t... Extents>
T MaxAbs(const Tensor<T, Extents...>& value)
{
    T result = 0;
    for (const T& component : value.m_Values)
    {
        // std::max は NaN を無視し得るため、NaN は明示的に返します。
        if (std::isnan(component))
        {
            return std::numeric_limits<T>::quiet_NaN();
        }
        result = std::max(result, std::abs(component));
    }
    return result;
}

template<std::floating_point T, std::size_t... Extents>
bool IsFinite(const Tensor<T, Extents...>& value)
{
    for (const T& component : value.m_Values)
    {
        if (std::isfinite(component) == false)
        {
            return false;
        }
    }
    return true;
}

template<Raven::math::detail::VectorElement T, std::size_t... ExtentsA, std::size_t... ExtentsB>
constexpr Tensor<T, ExtentsA..., ExtentsB...> TensorProduct(const Tensor<T, ExtentsA...>& a, const Tensor<T, ExtentsB...>& b)
{
    constexpr std::size_t sizeA = Tensor<T, ExtentsA...>::Size;
    constexpr std::size_t sizeB = Tensor<T, ExtentsB...>::Size;
    Tensor<T, ExtentsA..., ExtentsB...> result;
    // 行優先格納では、軸を連結した Tensor の線形位置は (A の位置) × sizeB + (B の位置) です。
    for (std::size_t i = 0; i < sizeA; ++i)
    {
        for (std::size_t j = 0; j < sizeB; ++j)
        {
            result.m_Values[i * sizeB + j] = a.m_Values[i] * b.m_Values[j];
        }
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t N, std::size_t M>
constexpr Tensor<T, N, M> TensorProduct(const Vector<T, N>& a, const Vector<T, M>& b)
{
    return TensorProduct(ToTensor(a), ToTensor(b));
}

template<Raven::math::detail::VectorElement T, std::size_t RowsA, std::size_t ColsA, std::size_t RowsB, std::size_t ColsB>
constexpr Tensor<T, RowsA, ColsA, RowsB, ColsB> TensorProduct(const Matrix<T, RowsA, ColsA>& a, const Matrix<T, RowsB, ColsB>& b)
{
    return TensorProduct(ToTensor(a), ToTensor(b));
}
}
