#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace Raven::math
{
template<std::floating_point T, std::size_t BlockSize>
    requires (BlockSize > 0)
std::optional<SparseMatrix<T, BlockSize>> SparseMatrix<T, BlockSize>::FromCOO(
    std::size_t rows, std::size_t columns, std::span<const Entry> entries)
{
    constexpr auto maxSize = std::numeric_limits<std::size_t>::max();
    if (rows == maxSize || rows > maxSize / BlockSize || columns > maxSize / BlockSize)
    {
        return std::nullopt;
    }
    const auto isFinite = [](const Value& value)
    {
        if constexpr (BlockSize == 1)
        {
            return std::isfinite(value);
        }
        else
        {
            for (const auto& row : value.m)
            {
                for (const T component : row)
                {
                    if (std::isfinite(component) == false)
                    {
                        return false;
                    }
                }
            }
            return true;
        }
    };
    for (const auto& entry : entries)
    {
        if (entry.m_Row >= rows || entry.m_Column >= columns || isFinite(entry.m_Value) == false)
        {
            return std::nullopt;
        }
    }

    SparseMatrix result;
    if (rows >= result.m_RowOffsets.max_size())
    {
        return std::nullopt;
    }
    result.m_BlockColumns = columns;
    result.m_RowOffsets.resize(rows + 1);
    std::vector<Entry> sorted;
    if (entries.empty() == false)
    {
        sorted.assign(entries.begin(), entries.end());
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](const Entry& a, const Entry& b)
    {
        return a.m_Row < b.m_Row || (a.m_Row == b.m_Row && a.m_Column < b.m_Column);
    });
    for (std::size_t first = 0; first < sorted.size();)
    {
        const auto& entry = sorted[first];
        auto value = entry.m_Value;
        std::size_t next = first + 1;
        while (next < sorted.size() && sorted[next].m_Row == entry.m_Row && sorted[next].m_Column == entry.m_Column)
        {
            value = value + sorted[next].m_Value;
            ++next;
        }
        if (isFinite(value) == false)
        {
            return std::nullopt;
        }
        bool isNonzero = false;
        if constexpr (BlockSize == 1)
        {
            isNonzero = value != T{};
        }
        else
        {
            for (const auto& row : value.m)
            {
                isNonzero = isNonzero || std::ranges::any_of(row, [](T component) { return component != T{}; });
            }
        }
        if (isNonzero == true)
        {
            result.m_ColumnIndices.push_back(entry.m_Column);
            result.m_Values.push_back(value);
            ++result.m_RowOffsets[entry.m_Row + 1];
        }
        first = next;
    }
    for (std::size_t row = 0; row < rows; ++row)
    {
        result.m_RowOffsets[row + 1] += result.m_RowOffsets[row];
    }
    return result;
}

template<std::floating_point T, std::size_t BlockSize>
    requires (BlockSize > 0)
std::size_t SparseMatrix<T, BlockSize>::GetSize() const
{
    return m_RowOffsets.empty() ? 0 : (m_RowOffsets.size() - 1) * BlockSize;
}

template<std::floating_point T, std::size_t BlockSize>
    requires (BlockSize > 0)
std::size_t SparseMatrix<T, BlockSize>::GetColumnCount() const
{
    return m_BlockColumns * BlockSize;
}

template<std::floating_point T, std::size_t BlockSize>
    requires (BlockSize > 0)
std::span<const std::size_t> SparseMatrix<T, BlockSize>::GetRowOffsets() const
{
    return m_RowOffsets;
}

template<std::floating_point T, std::size_t BlockSize>
    requires (BlockSize > 0)
std::span<const std::size_t> SparseMatrix<T, BlockSize>::GetColumnIndices() const
{
    return m_ColumnIndices;
}

template<std::floating_point T, std::size_t BlockSize>
    requires (BlockSize > 0)
std::span<const typename SparseMatrix<T, BlockSize>::Value> SparseMatrix<T, BlockSize>::GetValues() const
{
    return m_Values;
}

template<std::floating_point T, std::size_t BlockSize>
    requires (BlockSize > 0)
std::size_t SparseMatrix<T, BlockSize>::GetStorageBytes() const
{
    return (m_RowOffsets.capacity() + m_ColumnIndices.capacity()) * sizeof(std::size_t) + m_Values.capacity() * sizeof(Value);
}

template<std::floating_point T, std::size_t BlockSize>
    requires (BlockSize > 0)
bool SparseMatrix<T, BlockSize>::Apply(std::span<const T> input, std::span<T> output) const
{
    if (input.size() != GetColumnCount() || output.size() != GetSize())
    {
        return false;
    }
    const std::less<const T*> isBefore;
    if (input.empty() == false && output.empty() == false &&
        isBefore(input.data(), output.data() + output.size()) &&
        isBefore(output.data(), input.data() + input.size()))
    {
        return false;
    }
    std::ranges::fill(output, T{});
    for (std::size_t row = 0; row < GetSize() / BlockSize; ++row)
    {
        for (std::size_t index = m_RowOffsets[row]; index < m_RowOffsets[row + 1]; ++index)
        {
            const std::size_t column = m_ColumnIndices[index];
            if constexpr (BlockSize == 1)
            {
                output[row] += m_Values[index] * input[column];
            }
            else
            {
                for (std::size_t i = 0; i < BlockSize; ++i)
                {
                    for (std::size_t j = 0; j < BlockSize; ++j)
                    {
                        output[row * BlockSize + i] += m_Values[index][i][j] * input[column * BlockSize + j];
                    }
                }
            }
        }
    }
    return std::ranges::all_of(input, [](T value) { return std::isfinite(value); }) &&
        std::ranges::all_of(output, [](T value) { return std::isfinite(value); });
}

template<std::floating_point T, std::size_t BlockSize>
    requires (BlockSize > 0)
bool SparseMatrix<T, BlockSize>::ApplyTranspose(std::span<const T> input, std::span<T> output) const
{
    if (input.size() != GetSize() || output.size() != GetColumnCount())
    {
        return false;
    }
    const std::less<const T*> isBefore;
    if (input.empty() == false && output.empty() == false &&
        isBefore(input.data(), output.data() + output.size()) &&
        isBefore(output.data(), input.data() + input.size()))
    {
        return false;
    }
    std::ranges::fill(output, T{});
    // 行 row の非零 a(row, column) を output[column] += a·input[row] として散布します。
    // ブロック版はブロックの転置 (B)ᵀ を掛けます（output[column·B + j] += B[i][j]·input[row·B + i]）。
    for (std::size_t row = 0; row < GetSize() / BlockSize; ++row)
    {
        for (std::size_t index = m_RowOffsets[row]; index < m_RowOffsets[row + 1]; ++index)
        {
            const std::size_t column = m_ColumnIndices[index];
            if constexpr (BlockSize == 1)
            {
                output[column] += m_Values[index] * input[row];
            }
            else
            {
                for (std::size_t i = 0; i < BlockSize; ++i)
                {
                    for (std::size_t j = 0; j < BlockSize; ++j)
                    {
                        output[column * BlockSize + j] += m_Values[index][i][j] * input[row * BlockSize + i];
                    }
                }
            }
        }
    }
    return std::ranges::all_of(input, [](T value) { return std::isfinite(value); }) &&
        std::ranges::all_of(output, [](T value) { return std::isfinite(value); });
}

template<std::floating_point T, std::size_t BlockSize>
    requires (BlockSize > 0)
bool SparseMatrix<T, BlockSize>::GetDiagonal(std::span<T> output) const
{
    if (GetSize() != GetColumnCount() || output.size() != GetSize())
    {
        return false;
    }
    std::ranges::fill(output, T{});
    for (std::size_t row = 0; row < GetSize() / BlockSize; ++row)
    {
        for (std::size_t index = m_RowOffsets[row]; index < m_RowOffsets[row + 1]; ++index)
        {
            if (m_ColumnIndices[index] == row)
            {
                if constexpr (BlockSize == 1)
                {
                    output[row] = m_Values[index];
                }
                else
                {
                    for (std::size_t i = 0; i < BlockSize; ++i)
                    {
                        output[row * BlockSize + i] = m_Values[index][i][i];
                    }
                }
                break;
            }
        }
    }
    return true;
}
}
