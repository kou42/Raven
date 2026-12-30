#pragma once

#include <cstdint>
#include <limits>

namespace Raven::ai
{
template<class TValue>
requires std::floating_point<std::remove_const_t<TValue>>
MatrixView<TValue>::MatrixView(TValue* pData, std::size_t rows, std::size_t columns)
    : MatrixView(pData, rows, columns, columns)
{
}

template<class TValue>
requires std::floating_point<std::remove_const_t<TValue>>
MatrixView<TValue>::MatrixView(TValue* pData, std::size_t rows, std::size_t columns, std::size_t stride)
    : m_pData(pData)
    , m_Rows(rows)
    , m_Columns(columns)
    , m_Stride(stride)
{
}

template<class TValue>
requires std::floating_point<std::remove_const_t<TValue>>
TValue& MatrixView<TValue>::operator()(std::size_t row, std::size_t column) const
{
    return m_pData[row * m_Stride + column];
}

template<class TValue>
requires std::floating_point<std::remove_const_t<TValue>>
bool MatrixView<TValue>::IsValid() const
{
    if (m_pData == nullptr || m_Rows == 0 || m_Columns == 0 || m_Stride < m_Columns)
    {
        return false;
    }
    constexpr std::size_t maxElements = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()) / sizeof(TValue);
    return m_Stride <= maxElements && m_Rows <= maxElements / m_Stride;
}

template<class TValue>
requires std::floating_point<std::remove_const_t<TValue>>
TValue* MatrixView<TValue>::GetData() const
{
    return m_pData;
}

template<class TValue>
requires std::floating_point<std::remove_const_t<TValue>>
TensorShape MatrixView<TValue>::GetShape() const
{
    return TensorShape{ m_Rows, m_Columns };
}

template<class TValue>
requires std::floating_point<std::remove_const_t<TValue>>
std::size_t MatrixView<TValue>::GetRows() const
{
    return m_Rows;
}

template<class TValue>
requires std::floating_point<std::remove_const_t<TValue>>
std::size_t MatrixView<TValue>::GetColumns() const
{
    return m_Columns;
}

template<class TValue>
requires std::floating_point<std::remove_const_t<TValue>>
std::size_t MatrixView<TValue>::GetStride() const
{
    return m_Stride;
}

template<class TLeft, class TRight>
bool Overlaps(MatrixView<TLeft> left, MatrixView<TRight> right)
{
    // 別の配列を指すポインタの大小比較は未規定のため、整数へ変換して比べます。
    const auto leftBegin = reinterpret_cast<std::uintptr_t>(left.GetData());
    const auto rightBegin = reinterpret_cast<std::uintptr_t>(right.GetData());
    const std::size_t leftCount = (left.GetRows() - 1) * left.GetStride() + left.GetColumns();
    const std::size_t rightCount = (right.GetRows() - 1) * right.GetStride() + right.GetColumns();
    return leftBegin < rightBegin + rightCount * sizeof(TRight) && rightBegin < leftBegin + leftCount * sizeof(TLeft);
}
}
