#pragma once

#include <algorithm>
#include <new>

namespace Raven::ai
{
template<std::floating_point T>
AiStatus BatchMatrix<T>::Resize(TensorShape shape)
{
    std::size_t count = 0;
    const AiStatus status = shape.ComputeElementCount(sizeof(T), count);
    if (status != AiStatus::Success)
    {
        return status;
    }
    try
    {
        // 確保に失敗しても以前の値を残すため、値を消す前に容量を用意します。
        m_Values.reserve(count);
    }
    catch (const std::bad_alloc&)
    {
        return AiStatus::LimitReached;
    }
    m_Values.assign(count, T(0));
    m_Shape = shape;
    return AiStatus::Success;
}

template<std::floating_point T>
AiStatus BatchMatrix<T>::Assign(TensorShape shape, std::span<const T> values)
{
    std::size_t count = 0;
    const AiStatus status = shape.ComputeElementCount(sizeof(T), count);
    if (status != AiStatus::Success)
    {
        return status;
    }
    if (values.size() != count)
    {
        return AiStatus::ShapeMismatch;
    }
    try
    {
        // valuesがこの行列自身の一部でも壊れないよう、別の領域へコピーしてから入れ替えます。
        std::vector<T> copied(values.begin(), values.end());
        m_Values.swap(copied);
    }
    catch (const std::bad_alloc&)
    {
        return AiStatus::LimitReached;
    }
    m_Shape = shape;
    return AiStatus::Success;
}

template<std::floating_point T>
void BatchMatrix<T>::Fill(T value)
{
    std::fill(m_Values.begin(), m_Values.end(), value);
}

template<std::floating_point T>
T& BatchMatrix<T>::operator()(std::size_t row, std::size_t column)
{
    return m_Values[row * m_Shape.m_Columns + column];
}

template<std::floating_point T>
const T& BatchMatrix<T>::operator()(std::size_t row, std::size_t column) const
{
    return m_Values[row * m_Shape.m_Columns + column];
}

template<std::floating_point T>
TensorShape BatchMatrix<T>::GetShape() const
{
    return m_Shape;
}

template<std::floating_point T>
std::span<T> BatchMatrix<T>::GetValues()
{
    return m_Values;
}

template<std::floating_point T>
std::span<const T> BatchMatrix<T>::GetValues() const
{
    return m_Values;
}

template<std::floating_point T>
MatrixView<T> BatchMatrix<T>::GetView()
{
    return MatrixView<T>(m_Values.data(), m_Shape.m_Rows, m_Shape.m_Columns);
}

template<std::floating_point T>
ConstMatrixView<T> BatchMatrix<T>::GetView() const
{
    return ConstMatrixView<T>(m_Values.data(), m_Shape.m_Rows, m_Shape.m_Columns);
}
}
