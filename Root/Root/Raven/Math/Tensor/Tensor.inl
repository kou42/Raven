#pragma once
#include <cassert>
namespace Raven::math::tensor
{
namespace detail
{
template<std::size_t N>
constexpr std::size_t LinearIndexOf(const std::array<std::size_t, N>& shape, const std::array<std::size_t, N>& index) noexcept
{
    // ホーナー法で行優先の線形位置を求めます（最後の添字の刻み幅が 1）。
    std::size_t linear = 0;
    for (std::size_t axis = 0; axis < N; ++axis)
    {
        linear = linear * shape[axis] + index[axis];
    }
    return linear;
}

template<std::size_t N>
constexpr std::array<std::size_t, N> MultiIndexOf(const std::array<std::size_t, N>& shape, std::size_t linear) noexcept
{
    std::array<std::size_t, N> index{};
    for (std::size_t axis = N; axis > 0; --axis)
    {
        index[axis - 1] = linear % shape[axis - 1];
        linear /= shape[axis - 1];
    }
    return index;
}
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
constexpr Tensor<T, Extents...>::Tensor(const std::array<T, Size>& values)
    : m_Values(values)
{
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
constexpr Tensor<T, Extents...> Tensor<T, Extents...>::Filled(const T& value)
{
    Tensor result;
    result.m_Values.fill(value);
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
constexpr std::size_t Tensor<T, Extents...>::Stride(std::size_t axis)
{
    assert(axis < Rank);
    std::size_t stride = 1;
    for (std::size_t k = axis + 1; k < Rank; ++k)
    {
        stride *= Shape[k];
    }
    return stride;
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
constexpr bool Tensor<T, Extents...>::Contains(const Index& index) noexcept
{
    for (std::size_t axis = 0; axis < Rank; ++axis)
    {
        if (index[axis] >= Shape[axis])
        {
            return false;
        }
    }
    return true;
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
constexpr std::size_t Tensor<T, Extents...>::LinearIndex(const Index& index)
{
    assert(Contains(index));
    return detail::LinearIndexOf(Shape, index);
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
constexpr typename Tensor<T, Extents...>::Index Tensor<T, Extents...>::MultiIndex(std::size_t linear)
{
    assert(linear < Size);
    return detail::MultiIndexOf(Shape, linear);
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
template<std::integral... TIndices>
constexpr T& Tensor<T, Extents...>::operator()(TIndices... indices)
{
    static_assert(sizeof...(TIndices) == sizeof...(Extents), "Tensor::operator() の添字の数は階数と一致する必要があります。");
    // 負の添字は size_t への変換で大きな値になり、範囲外として assert されます。
    return m_Values[LinearIndex(Index{static_cast<std::size_t>(indices)...})];
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
template<std::integral... TIndices>
constexpr const T& Tensor<T, Extents...>::operator()(TIndices... indices) const
{
    static_assert(sizeof...(TIndices) == sizeof...(Extents), "Tensor::operator() の添字の数は階数と一致する必要があります。");
    return m_Values[LinearIndex(Index{static_cast<std::size_t>(indices)...})];
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
constexpr T& Tensor<T, Extents...>::operator[](const Index& index)
{
    return m_Values[LinearIndex(index)];
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
constexpr const T& Tensor<T, Extents...>::operator[](const Index& index) const
{
    return m_Values[LinearIndex(index)];
}

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (sizeof...(Extents) >= 1 && ((Extents > 0) && ...))
constexpr std::optional<T> Tensor<T, Extents...>::TryAt(const Index& index) const
{
    if (Contains(index) == false)
    {
        return std::nullopt;
    }
    return m_Values[detail::LinearIndexOf(Shape, index)];
}

template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr Tensor<T, N> ToTensor(const Vector<T, N>& value)
{
    Tensor<T, N> result;
    for (std::size_t i = 0; i < N; ++i)
    {
        result.m_Values[i] = value[i];
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t Rows, std::size_t Cols>
constexpr Tensor<T, Rows, Cols> ToTensor(const Matrix<T, Rows, Cols>& value)
{
    Tensor<T, Rows, Cols> result;
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            result.m_Values[row * Cols + column] = value[row][column];
        }
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t N>
constexpr Vector<T, N> ToVector(const Tensor<T, N>& value)
{
    Vector<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = value.m_Values[i];
    }
    return result;
}

template<Raven::math::detail::VectorElement T, std::size_t Rows, std::size_t Cols>
constexpr Matrix<T, Rows, Cols> ToMatrix(const Tensor<T, Rows, Cols>& value)
{
    Matrix<T, Rows, Cols> result{};
    for (std::size_t row = 0; row < Rows; ++row)
    {
        for (std::size_t column = 0; column < Cols; ++column)
        {
            result[row][column] = value.m_Values[row * Cols + column];
        }
    }
    return result;
}
}
