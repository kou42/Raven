#pragma once

#include "Raven/Math/Math.h"
#include "Raven/Math/MathScalar.h"

#include <array>
#include <cstddef>

namespace Raven::math
{
namespace detail
{
// Dual、HyperDual、FixedPoint も、型を保つ基本演算で利用できます。
// 長さや正規化のように浮動小数点の契約を持つ操作は個別に制約します。
template<class T>
concept VectorElement = Scalar<T> || (std::regular<T> && requires(T a, T b)
{
    { -a } -> std::same_as<T>;
    { a + b } -> std::same_as<T>;
    { a - b } -> std::same_as<T>;
    { a * b } -> std::same_as<T>;
    { a / b } -> std::same_as<T>;
});

// 2〜4 次元の float 型は公開成分の順序を維持します。添字はメンバーポインタで解決します。
template<class T, std::size_t N>
struct VectorStorage
{
    std::array<T, N> m_Values{};
};

template<class T>
struct VectorStorage<T, 2>
{
    T x{};
    T y{};

    static constexpr T VectorStorage::* s_Members[]{&VectorStorage::x, &VectorStorage::y};
};

template<class T>
struct VectorStorage<T, 3>
{
    T x{};
    T y{};
    T z{};

    static constexpr T VectorStorage::* s_Members[]{&VectorStorage::x, &VectorStorage::y, &VectorStorage::z};
};

template<class T>
struct VectorStorage<T, 4>
{
    T x{};
    T y{};
    T z{};
    T w{};

    static constexpr T VectorStorage::* s_Members[]{&VectorStorage::x, &VectorStorage::y, &VectorStorage::z, &VectorStorage::w};
};
}

template<detail::VectorElement T, std::size_t N>
    requires (N > 0)
struct Vector : detail::VectorStorage<T, N>
{
    constexpr Vector() = default;
    explicit constexpr Vector(T value);

    template<class... TValues>
        requires (N > 1 && sizeof...(TValues) == N && (std::convertible_to<TValues, T> && ...))
    constexpr Vector(TValues... values);

    constexpr Vector(const Vector<T, 2>& prefix, T last) requires (N == 3);
    constexpr Vector(const Vector<T, 3>& prefix, T last) requires (N == 4);

    constexpr T& operator[](std::size_t index);
    constexpr const T& operator[](std::size_t index) const;

    constexpr Vector operator+() const;
    constexpr Vector operator-() const;
    constexpr Vector operator+(const Vector& other) const;
    constexpr Vector& operator+=(const Vector& other);
    constexpr Vector operator-(const Vector& other) const;
    constexpr Vector& operator-=(const Vector& other);
    constexpr Vector operator*(T scalar) const;
    constexpr Vector& operator*=(T scalar);
    constexpr Vector operator/(T scalar) const;
    constexpr Vector& operator/=(T scalar);
    constexpr bool operator==(const Vector& other) const;
    constexpr bool operator!=(const Vector& other) const;
    constexpr T LengthSq() const;
    T Length() const requires std::floating_point<T>;
    Vector Normalized(T epsilon = static_cast<T>(Epsilon)) const requires std::floating_point<T>;
    void Normalize(T epsilon = static_cast<T>(Epsilon)) requires std::floating_point<T>;
    static constexpr T Dot(const Vector& a, const Vector& b);
    static constexpr T Cross(const Vector& a, const Vector& b) requires (N == 2);
    static constexpr Vector Cross(const Vector& a, const Vector& b) requires (N == 3);
    static constexpr Vector Perpendicular(const Vector& value) requires (N == 2);
    static T Distance(const Vector& a, const Vector& b) requires std::floating_point<T>;
    static constexpr Vector Lerp(const Vector& a, const Vector& b, T t) requires std::floating_point<T>;
    // ゼロ軸への射影はゼロとし、Reject は元のベクトルを返します。
    static constexpr Vector Project(const Vector& value, const Vector& axis) requires std::floating_point<T>;
    static constexpr Vector Reject(const Vector& value, const Vector& axis) requires std::floating_point<T>;
};

template<detail::VectorElement T, std::size_t N>
constexpr Vector<T, N> operator*(std::type_identity_t<T> scalar, const Vector<T, N>& vector);

template<std::floating_point T, std::size_t N>
constexpr std::array<T, N> ToDense(const Vector<T, N>& value);

template<std::floating_point T, std::size_t N>
constexpr Vector<T, N> FromDense(const std::array<T, N>& value);

using Vec2 = Vector<float, 2>;
using Vec3 = Vector<float, 3>;
using Vec4 = Vector<float, 4>;
using DVec2 = Vector<double, 2>;
using DVec3 = Vector<double, 3>;
using DVec4 = Vector<double, 4>;
}

#include "Raven/Math/MathVector.inl"
