#pragma once

namespace Raven::math
{
template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
template<class... TValues>
    requires (sizeof...(TValues) == Rows * Cols && (std::convertible_to<TValues, T> && ...))
constexpr Matrix<T, Rows, Cols>::Matrix(TValues... values)
{
    const std::array<T, Rows * Cols> components{static_cast<T>(values)...};
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            m[row][column] = components[row * Cols + column];
        }
    }
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr T* Matrix<T, Rows, Cols>::operator[](std::size_t row)
{
    assert(row < Rows);
    return m[row];
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr const T* Matrix<T, Rows, Cols>::operator[](std::size_t row) const
{
    assert(row < Rows);
    return m[row];
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
template<std::size_t OtherCols>
constexpr Matrix<T, Rows, OtherCols> Matrix<T, Rows, Cols>::operator*(const Matrix<T, Cols, OtherCols>& other) const
{
    Matrix<T, Rows, OtherCols> result;
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < OtherCols; ++column)
        {
            for (std::size_t inner = 0; inner < Cols; ++inner)
            {
                result.m[row][column] = result.m[row][column] + m[row][inner] * other.m[inner][column];
            }
        }
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::operator+(const Matrix& other) const
{
    Matrix result;
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            result.m[row][column] = m[row][column] + other.m[row][column];
        }
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::operator-(const Matrix& other) const
{
    Matrix result;
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            result.m[row][column] = m[row][column] - other.m[row][column];
        }
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::operator*(T scalar) const
{
    Matrix result;
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            result.m[row][column] = m[row][column] * scalar;
        }
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr Vector<T, Rows> Matrix<T, Rows, Cols>::operator*(const Vector<T, Cols>& vector) const
{
    Vector<T, Rows> result;
    for (std::size_t row = 0; row < Rows; ++row)
    {
        result[row] = Vector<T, Cols>::Dot(Row(row), vector);
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr Matrix<T, Cols, Rows> Matrix<T, Rows, Cols>::Transposed() const
{
    Matrix<T, Cols, Rows> result;
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            result.m[column][row] = m[row][column];
        }
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr Vector<T, Cols> Matrix<T, Rows, Cols>::Row(std::size_t row) const
{
    assert(row < Rows);
    Vector<T, Cols> result;
    for (std::size_t column = 0; column < Cols; ++column)
    {
        result[column] = m[row][column];
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr Vector<T, Rows> Matrix<T, Rows, Cols>::Column(std::size_t column) const
{
    assert(column < Cols);
    Vector<T, Rows> result;
    for (std::size_t row = 0; row < Rows; ++row)
    {
        result[row] = m[row][column];
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::Identity() requires (Rows == Cols)
{
    Matrix result;
    for (std::size_t i = 0; i < Rows; ++i)
    {
        if constexpr (requires { { T::FromInt(1) } -> std::same_as<T>; })
        {
            result.m[i][i] = T::FromInt(1);
        }
        else
        {
            result.m[i][i] = T{1};
        }
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr T Matrix<T, Rows, Cols>::Trace() const requires (Rows == Cols)
{
    T result = m[0][0];
    for (std::size_t i = 1; i < Rows; ++i)
    {
        result = result + m[i][i];
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
T Matrix<T, Rows, Cols>::Determinant() const requires (Rows == Cols && std::floating_point<T>)
{
    if constexpr (Rows == 3)
    {
        return
            m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
            m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
            m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    }
    else
    {
        return Raven::math::Determinant(ToDense(*this)).value_or(std::numeric_limits<T>::quiet_NaN());
    }
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
std::optional<Matrix<T, Rows, Cols>> Matrix<T, Rows, Cols>::Inverse(T tolerance) const requires (Rows == Cols && std::floating_point<T>)
{
    if (std::isfinite(tolerance) == false || tolerance < T{})
    {
        return std::nullopt;
    }
    const auto inverse = DenseInverse(ToDense(*this), tolerance);
    if (inverse.has_value() == false)
    {
        return std::nullopt;
    }
    return FromDense(*inverse);
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::Inversed(T eps) const requires (Rows == 3 && Cols == 3 && std::floating_point<T>)
{
    const T det = Determinant();
    (void)eps;
    assert(std::fabs(det) > eps);
    const T invDet = T{1} / det;

    Matrix r;
    r[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * invDet;
    r[0][1] = -(m[0][1] * m[2][2] - m[0][2] * m[2][1]) * invDet;
    r[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * invDet;

    r[1][0] = -(m[1][0] * m[2][2] - m[1][2] * m[2][0]) * invDet;
    r[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * invDet;
    r[1][2] = -(m[0][0] * m[1][2] - m[0][2] * m[1][0]) * invDet;

    r[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * invDet;
    r[2][1] = -(m[0][0] * m[2][1] - m[0][1] * m[2][0]) * invDet;
    r[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * invDet;
    return r;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::Translation(const Vector<T, 3>& t) requires (Rows == 4 && Cols == 4 && std::floating_point<T>)
{
    return {
        1, 0, 0, t.x,
        0, 1, 0, t.y,
        0, 0, 1, t.z,
        0, 0, 0, 1
    };
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
constexpr Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::Scaling(const Vector<T, 3>& s) requires (Rows == 4 && Cols == 4 && std::floating_point<T>)
{
    return {
        s.x, 0,   0,   0,
        0,   s.y, 0,   0,
        0,   0,   s.z, 0,
        0,   0,   0,   1
    };
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::RotationX(T rad) requires (Rows == 4 && Cols == 4 && std::floating_point<T>)
{
    const T c = std::cos(rad);
    const T s = std::sin(rad);
    return {
        1, 0,  0, 0,
        0, c, -s, 0,
        0, s,  c, 0,
        0, 0,  0, 1
    };
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::RotationY(T rad) requires (Rows == 4 && Cols == 4 && std::floating_point<T>)
{
    const T c = std::cos(rad);
    const T s = std::sin(rad);
    return {
         c, 0, s, 0,
         0, 1, 0, 0,
        -s, 0, c, 0,
         0, 0, 0, 1
    };
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::RotationZ(T rad) requires (Rows == 4 && Cols == 4 && std::floating_point<T>)
{
    const T c = std::cos(rad);
    const T s = std::sin(rad);
    return {
        c, -s, 0, 0,
        s,  c, 0, 0,
        0,  0, 1, 0,
        0,  0, 0, 1
    };
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::Perspective(T fovyRad, T aspect, T nearZ, T farZ) requires (Rows == 4 && Cols == 4 && std::floating_point<T>)
{
    const T f = T{1.0} / std::tan(fovyRad * T{0.5});
    const T nf = T{1.0} / (nearZ - farZ);

    return {
        f / aspect, 0, 0,                         0,
        0,          f, 0,                         0,
        0,          0, (farZ + nearZ) * nf,       T{2.0} * farZ * nearZ * nf,
        0,          0, -1,                        0
    };
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::Orthographic(T left, T right, T bottom, T top, T nearZ, T farZ) requires (Rows == 4 && Cols == 4 && std::floating_point<T>)
{
    return {
        T{2.0} / (right - left), 0, 0, -(right + left) / (right - left),
        0, T{2.0} / (top - bottom), 0, -(top + bottom) / (top - bottom),
        0, 0, -T{2.0} / (farZ - nearZ), -(farZ + nearZ) / (farZ - nearZ),
        0, 0, 0, 1
    };
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
    requires (Rows > 0 && Cols > 0)
Matrix<T, Rows, Cols> Matrix<T, Rows, Cols>::LookAt(const Vector<T, 3>& eye, const Vector<T, 3>& target, const Vector<T, 3>& up) requires (Rows == 4 && Cols == 4 && std::floating_point<T>)
{
    Vector<T, 3> f = (target - eye).Normalized();
    Vector<T, 3> r = Vector<T, 3>::Cross(f, up).Normalized();
    Vector<T, 3> u = Vector<T, 3>::Cross(r, f);

    return {
        r.x,  r.y,  r.z, -Vector<T, 3>::Dot(r, eye),
        u.x,  u.y,  u.z, -Vector<T, 3>::Dot(u, eye),
       -f.x, -f.y, -f.z,  Vector<T, 3>::Dot(f, eye),
        0,    0,    0,    1
    };
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
constexpr Matrix<T, Rows, Cols> HadamardProduct(const Matrix<T, Rows, Cols>& a, const Matrix<T, Rows, Cols>& b)
{
    Matrix<T, Rows, Cols> result{};
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            result[row][column] = a.m[row][column] * b.m[row][column];
        }
    }
    return result;
}

template<detail::VectorElement T, std::size_t Rows, std::size_t Cols>
constexpr Matrix<T, Rows, Cols> OuterProduct(const Vector<T, Rows>& a, const Vector<T, Cols>& b)
{
    Matrix<T, Rows, Cols> result{};
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            result[row][column] = a[row] * b[column];
        }
    }
    return result;
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
constexpr DenseMatrixRect<T, Rows, Cols> ToDense(const Matrix<T, Rows, Cols>& value)
{
    DenseMatrixRect<T, Rows, Cols> result{};
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            result[row][column] = value.m[row][column];
        }
    }
    return result;
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
constexpr Matrix<T, Rows, Cols> FromDense(const DenseMatrixRect<T, Rows, Cols>& value)
{
    Matrix<T, Rows, Cols> result{};
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            result[row][column] = value[row][column];
        }
    }
    return result;
}
}
