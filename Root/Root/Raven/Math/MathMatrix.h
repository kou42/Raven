#pragma once

#include "Raven/Math/MathVector.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"

namespace Raven::math
{
// Mat3 / Mat4 と同じ行優先格納で、右から列ベクトルを掛けます。
template<detail::VectorElement T, std::size_t Rows, std::size_t Cols = Rows>
    requires (Rows > 0 && Cols > 0)
struct Matrix
{
    T m[Rows][Cols]{};

    constexpr Matrix() = default;

    template<class... TValues>
        requires (sizeof...(TValues) == Rows * Cols && (std::convertible_to<TValues, T> && ...))
    constexpr Matrix(TValues... values);

    constexpr T* operator[](std::size_t row);
    constexpr const T* operator[](std::size_t row) const;

    template<std::size_t OtherCols>
    constexpr Matrix<T, Rows, OtherCols> operator*(const Matrix<T, Cols, OtherCols>& other) const;

    constexpr Matrix operator+(const Matrix& other) const;
    constexpr Matrix operator-(const Matrix& other) const;
    constexpr Matrix operator*(T scalar) const;
    constexpr Vector<T, Rows> operator*(const Vector<T, Cols>& vector) const;
    constexpr Matrix<T, Cols, Rows> Transposed() const;
    constexpr Vector<T, Cols> Row(std::size_t row) const;
    constexpr Vector<T, Rows> Column(std::size_t column) const;
    static constexpr Matrix Identity() requires (Rows == Cols);
    constexpr T Trace() const requires (Rows == Cols);
    // 3×3 は既存の余因子式。それ以外は LU を使い、非有限や演算中の失敗は NaN です。
    T Determinant() const requires (Rows == Cols && std::floating_point<T>);
    // 許容値以下のピボット、非有限値または不正な許容値で失敗します。
    std::optional<Matrix> Inverse(T tolerance = T{}) const requires (Rows == Cols && std::floating_point<T>);
    // Mat3 互換。行列式の絶対値が eps より大きいことが呼び出し側の前提です。
    Matrix Inversed(T eps = static_cast<T>(Epsilon)) const requires (Rows == 3 && Cols == 3 && std::floating_point<T>);
    static constexpr Matrix Translation(const Vector<T, 3>& t) requires (Rows == 4 && Cols == 4 && std::floating_point<T>);
    static constexpr Matrix Scaling(const Vector<T, 3>& s) requires (Rows == 4 && Cols == 4 && std::floating_point<T>);
    static Matrix RotationX(T rad) requires (Rows == 4 && Cols == 4 && std::floating_point<T>);
    static Matrix RotationY(T rad) requires (Rows == 4 && Cols == 4 && std::floating_point<T>);
    static Matrix RotationZ(T rad) requires (Rows == 4 && Cols == 4 && std::floating_point<T>);
    static Matrix Perspective(T fovyRad, T aspect, T nearZ, T farZ) requires (Rows == 4 && Cols == 4 && std::floating_point<T>);
    static Matrix Orthographic(T left, T right, T bottom, T top, T nearZ, T farZ) requires (Rows == 4 && Cols == 4 && std::floating_point<T>);
    static Matrix LookAt(const Vector<T, 3>& eye, const Vector<T, 3>& target, const Vector<T, 3>& up) requires (Rows == 4 && Cols == 4 && std::floating_point<T>);
};

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
constexpr Matrix<T, Rows, Cols> HadamardProduct(const Matrix<T, Rows, Cols>& a, const Matrix<T, Rows, Cols>& b);

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
constexpr Matrix<T, Rows, Cols> OuterProduct(const Vector<T, Rows>& a, const Vector<T, Cols>& b);

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
constexpr DenseMatrixRect<T, Rows, Cols> ToDense(const Matrix<T, Rows, Cols>& value);

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
constexpr Matrix<T, Rows, Cols> FromDense(const DenseMatrixRect<T, Rows, Cols>& value);

using Mat2 = Matrix<float, 2>;
using Mat3 = Matrix<float, 3>;
using Mat4 = Matrix<float, 4>;
using DMat2 = Matrix<double, 2>;
using DMat3 = Matrix<double, 3>;
using DMat4 = Matrix<double, 4>;
}

#include "Raven/Math/MathMatrix.inl"
