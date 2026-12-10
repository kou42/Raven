#pragma once

#include <cassert>

namespace Raven::math
{
template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N>::Vector(T value)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        (*this)[i] = value;
    }
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
template<class... TValues>
    requires (N > 1 && sizeof...(TValues) == N && (std::convertible_to<TValues, T> && ...))
constexpr Vector<T, N>::Vector(TValues... values)
{
    const std::array<T, N> components{static_cast<T>(values)...};
    if constexpr (N >= 2 && N <= 4)
    {
        this->x = components[0];
        this->y = components[1];
        if constexpr (N >= 3)
        {
            this->z = components[2];
        }
        if constexpr (N == 4)
        {
            this->w = components[3];
        }
    }
    else
    {
        this->m_Values = components;
    }
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N>::Vector(const Vector<T, 2>& prefix, T last) requires (N == 3)
{
    this->x = prefix.x;
    this->y = prefix.y;
    this->z = last;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N>::Vector(const Vector<T, 3>& prefix, T last) requires (N == 4)
{
    this->x = prefix.x;
    this->y = prefix.y;
    this->z = prefix.z;
    this->w = last;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr T& Vector<T, N>::operator[](std::size_t index)
{
    return Component(*this, index);
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr const T& Vector<T, N>::operator[](std::size_t index) const
{
    return Component(*this, index);
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
template<class TSelf>
constexpr decltype(auto) Vector<T, N>::Component(TSelf& vector, std::size_t index)
{
    assert(index < N);
    // 名前付き成分を直接参照し、静的なメンバーポインタ表に頼らず定数評価できます。
    if constexpr (N == 2)
    {
        return index == 0 ? vector.x : vector.y;
    }
    else if constexpr (N == 3 || N == 4)
    {
        if (index == 0)
        {
            return (vector.x);
        }
        if (index == 1)
        {
            return (vector.y);
        }
        if constexpr (N == 4)
        {
            return index == 2 ? vector.z : vector.w;
        }
        else
        {
            return (vector.z);
        }
    }
    else
    {
        return vector.m_Values[index];
    }
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::operator+() const
{
    return *this;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::operator-() const
{
    Vector result;
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = -(*this)[i];
    }
    return result;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::operator+(const Vector& other) const
{
    Vector result = *this;
    result += other;
    return result;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N>& Vector<T, N>::operator+=(const Vector& other)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        (*this)[i] = (*this)[i] + other[i];
    }
    return *this;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::operator-(const Vector& other) const
{
    Vector result = *this;
    result -= other;
    return result;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N>& Vector<T, N>::operator-=(const Vector& other)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        (*this)[i] = (*this)[i] - other[i];
    }
    return *this;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::operator*(T scalar) const
{
    Vector result = *this;
    result *= scalar;
    return result;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N>& Vector<T, N>::operator*=(T scalar)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        (*this)[i] = (*this)[i] * scalar;
    }
    return *this;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::operator/(T scalar) const
{
    // 名前付き成分の小さいベクトルでは、正規化時の除算を直接展開できます。
    if constexpr (N == 2)
    {
        return {this->x / scalar, this->y / scalar};
    }
    else if constexpr (N == 3)
    {
        return {this->x / scalar, this->y / scalar, this->z / scalar};
    }
    else if constexpr (N == 4)
    {
        return {this->x / scalar, this->y / scalar, this->z / scalar, this->w / scalar};
    }
    else
    {
        Vector result = *this;
        result /= scalar;
        return result;
    }
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N>& Vector<T, N>::operator/=(T scalar)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        (*this)[i] = (*this)[i] / scalar;
    }
    return *this;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr bool Vector<T, N>::operator==(const Vector& other) const
{
    for (std::size_t i = 0; i < N; ++i)
    {
        if ((*this)[i] != other[i])
        {
            return false;
        }
    }
    return true;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr bool Vector<T, N>::operator!=(const Vector& other) const
{
    return (*this == other) == false;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr T Vector<T, N>::LengthSq() const
{
    return Dot(*this, *this);
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
T Vector<T, N>::Length() const requires std::floating_point<T>
{
    return std::sqrt(LengthSq());
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
Vector<T, N> Vector<T, N>::Normalized(T epsilon) const requires std::floating_point<T>
{
    const T length = Length();
    if (length <= epsilon)
    {
        return {};
    }
    return *this / length;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
void Vector<T, N>::Normalize(T epsilon) requires std::floating_point<T>
{
    *this = Normalized(epsilon);
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr T Vector<T, N>::Dot(const Vector& a, const Vector& b)
{
    if constexpr (N == 2)
    {
        return a.x * b.x + a.y * b.y;
    }
    else if constexpr (N == 3)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }
    else if constexpr (N == 4)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    }
    else
    {
        T result = a[0] * b[0];
        for (std::size_t i = 1; i < N; ++i)
        {
            result = result + a[i] * b[i];
        }
        return result;
    }
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr T Vector<T, N>::Cross(const Vector& a, const Vector& b) requires (N == 2)
{
    return a.x * b.y - a.y * b.x;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::Cross(const Vector& a, const Vector& b) requires (N == 3)
{
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::Perpendicular(const Vector& value) requires (N == 2)
{
    return {-value.y, value.x};
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
T Vector<T, N>::Distance(const Vector& a, const Vector& b) requires std::floating_point<T>
{
    return (a - b).Length();
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::Lerp(const Vector& a, const Vector& b, T t) requires std::floating_point<T>
{
    return a * (T{1} - t) + b * t;
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::Project(const Vector& value, const Vector& axis) requires std::floating_point<T>
{
    const T lengthSquared = axis.LengthSq();
    if (lengthSquared == T{})
    {
        return {};
    }
    return axis * (Dot(value, axis) / lengthSquared);
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
constexpr Vector<T, N> Vector<T, N>::Reject(const Vector& value, const Vector& axis) requires std::floating_point<T>
{
    return value - Project(value, axis);
}

template<detail::VectorElement T, std::size_t N>
constexpr Vector<T, N> operator*(std::type_identity_t<T> scalar, const Vector<T, N>& vector)
{
    return vector * scalar;
}

template<std::floating_point T, std::size_t N>
constexpr std::array<T, N> ToDense(const Vector<T, N>& value)
{
    std::array<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = value[i];
    }
    return result;
}

template<std::floating_point T, std::size_t N>
constexpr Vector<T, N> FromDense(const std::array<T, N>& value)
{
    Vector<T, N> result;
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = value[i];
    }
    return result;
}
}
