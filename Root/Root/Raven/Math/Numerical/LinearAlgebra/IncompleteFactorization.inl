#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
bool IncompleteFactorizationFinite(std::span<const T> values)
{
    return std::ranges::all_of(values, [](T value) { return std::isfinite(value); });
}
}

template<std::floating_point T>
std::optional<IncompleteLU0<T>> IncompleteLU0<T>::FromMatrix(const SparseMatrix<T>& matrix)
{
    const std::size_t size = matrix.GetSize();
    if (matrix.GetColumnCount() != size)
    {
        return std::nullopt;
    }
    IncompleteLU0 factor;
    const auto offsets = matrix.GetRowOffsets();
    factor.m_RowOffsets.assign(offsets.begin(), offsets.end());
    factor.m_ColumnIndices.assign(matrix.GetColumnIndices().begin(), matrix.GetColumnIndices().end());
    factor.m_Values.assign(matrix.GetValues().begin(), matrix.GetValues().end());
    factor.m_DiagonalPositions.resize(size);
    // SparseMatrix の CSR は各行が列番号順に並んでいるため、対角の位置より前が L、以降が U です。
    for (std::size_t row = 0; row < size; ++row)
    {
        const auto first = factor.m_ColumnIndices.begin() + static_cast<std::ptrdiff_t>(factor.m_RowOffsets[row]);
        const auto last = factor.m_ColumnIndices.begin() + static_cast<std::ptrdiff_t>(factor.m_RowOffsets[row + 1]);
        const auto diagonal = std::lower_bound(first, last, row);
        if (diagonal == last || *diagonal != row)
        {
            return std::nullopt;
        }
        factor.m_DiagonalPositions[row] = static_cast<std::size_t>(diagonal - factor.m_ColumnIndices.begin());
    }
    // IKJ 版（Saad Algorithm 10.4）。行 i の各列の位置を position に記録し、行 k の U 部分のうち
    // 行 i のパターンにある列だけを更新します（パターン外の fill-in は捨てる）。
    constexpr std::size_t absent = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> position(size, absent);
    for (std::size_t row = 0; row < size; ++row)
    {
        const std::size_t begin = factor.m_RowOffsets[row];
        const std::size_t end = factor.m_RowOffsets[row + 1];
        for (std::size_t entry = begin; entry < end; ++entry)
        {
            position[factor.m_ColumnIndices[entry]] = entry;
        }
        for (std::size_t entry = begin; entry < factor.m_DiagonalPositions[row]; ++entry)
        {
            const std::size_t pivotRow = factor.m_ColumnIndices[entry];
            // pivotRow < row の U の対角は処理済みで、零・非有限でないことを確認済みです。
            const T multiplier = factor.m_Values[entry] / factor.m_Values[factor.m_DiagonalPositions[pivotRow]];
            factor.m_Values[entry] = multiplier;
            for (std::size_t upper = factor.m_DiagonalPositions[pivotRow] + 1; upper < factor.m_RowOffsets[pivotRow + 1]; ++upper)
            {
                const std::size_t target = position[factor.m_ColumnIndices[upper]];
                if (target != absent)
                {
                    factor.m_Values[target] = std::fma(-multiplier, factor.m_Values[upper], factor.m_Values[target]);
                }
            }
        }
        for (std::size_t entry = begin; entry < end; ++entry)
        {
            position[factor.m_ColumnIndices[entry]] = absent;
        }
        const T pivot = factor.m_Values[factor.m_DiagonalPositions[row]];
        if (std::isfinite(pivot) == false || pivot == T{} ||
            detail::IncompleteFactorizationFinite<T>(std::span<const T>(factor.m_Values).subspan(begin, end - begin)) == false)
        {
            return std::nullopt;
        }
    }
    return factor;
}

template<std::floating_point T>
bool IncompleteLU0<T>::operator()(std::span<const T> input, std::span<T> output) const
{
    const std::size_t size = GetSize();
    if (input.size() != size || output.size() != size)
    {
        return false;
    }
    std::ranges::copy(input, output.begin());
    // L·y = r（L は単位下三角）。output を上書きしながら前進代入します。
    for (std::size_t row = 0; row < size; ++row)
    {
        T sum = output[row];
        for (std::size_t entry = m_RowOffsets[row]; entry < m_DiagonalPositions[row]; ++entry)
        {
            sum = std::fma(-m_Values[entry], output[m_ColumnIndices[entry]], sum);
        }
        output[row] = sum;
    }
    // U·z = y。後退代入します。
    for (std::size_t row = size; row-- > 0;)
    {
        T sum = output[row];
        for (std::size_t entry = m_DiagonalPositions[row] + 1; entry < m_RowOffsets[row + 1]; ++entry)
        {
            sum = std::fma(-m_Values[entry], output[m_ColumnIndices[entry]], sum);
        }
        output[row] = sum / m_Values[m_DiagonalPositions[row]];
    }
    return true;
}

template<std::floating_point T>
std::size_t IncompleteLU0<T>::GetSize() const
{
    return m_DiagonalPositions.size();
}

template<std::floating_point T>
std::span<const std::size_t> IncompleteLU0<T>::GetRowOffsets() const
{
    return m_RowOffsets;
}

template<std::floating_point T>
std::span<const std::size_t> IncompleteLU0<T>::GetColumnIndices() const
{
    return m_ColumnIndices;
}

template<std::floating_point T>
std::span<const T> IncompleteLU0<T>::GetValues() const
{
    return m_Values;
}

template<std::floating_point T>
std::size_t IncompleteLU0<T>::GetStorageBytes() const
{
    return (m_RowOffsets.capacity() + m_ColumnIndices.capacity() + m_DiagonalPositions.capacity()) * sizeof(std::size_t) +
        m_Values.capacity() * sizeof(T);
}

template<std::floating_point T>
std::optional<IncompleteCholesky0<T>> IncompleteCholesky0<T>::FromMatrix(const SparseMatrix<T>& matrix)
{
    const std::size_t size = matrix.GetSize();
    if (matrix.GetColumnCount() != size)
    {
        return std::nullopt;
    }
    const auto offsets = matrix.GetRowOffsets();
    const auto columns = matrix.GetColumnIndices();
    const auto values = matrix.GetValues();
    IncompleteCholesky0 factor;
    factor.m_RowOffsets.reserve(size + 1);
    factor.m_RowOffsets.push_back(0);
    // 下三角（列 ≤ 行）だけを複製します。各行は列番号順なので、最後の要素が対角であることを確認します。
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t entry = offsets[row]; entry < offsets[row + 1] && columns[entry] <= row; ++entry)
        {
            factor.m_ColumnIndices.push_back(columns[entry]);
            factor.m_Values.push_back(values[entry]);
        }
        if (factor.m_ColumnIndices.size() == factor.m_RowOffsets.back() || factor.m_ColumnIndices.back() != row)
        {
            return std::nullopt;
        }
        factor.m_RowOffsets.push_back(factor.m_ColumnIndices.size());
    }
    // 行指向の左方参照版: l_ij = (a_ij − Σ_{k<j} l_ik·l_jk) / l_jj、l_ii = √(a_ii − Σ_{k<i} l_ik²)。
    // 和は行 i と行 j の共通パターンだけを取ります（パターン外の fill-in は捨てる）。
    constexpr std::size_t absent = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> position(size, absent);
    for (std::size_t row = 0; row < size; ++row)
    {
        const std::size_t begin = factor.m_RowOffsets[row];
        const std::size_t diagonal = factor.m_RowOffsets[row + 1] - 1;
        for (std::size_t entry = begin; entry <= diagonal; ++entry)
        {
            position[factor.m_ColumnIndices[entry]] = entry;
        }
        for (std::size_t entry = begin; entry <= diagonal; ++entry)
        {
            const std::size_t column = factor.m_ColumnIndices[entry];
            T sum = factor.m_Values[entry];
            // 行 column の非対角 l_{column,k}（k < column）のうち、行 row のパターンにある k だけを使います。
            // k < column なので l_{row,k} は同じ行の前の列として既に求まっています。
            const std::size_t columnDiagonal = factor.m_RowOffsets[column + 1] - 1;
            for (std::size_t other = factor.m_RowOffsets[column]; other < columnDiagonal; ++other)
            {
                const std::size_t target = position[factor.m_ColumnIndices[other]];
                if (target != absent && target < entry)
                {
                    sum = std::fma(-factor.m_Values[target], factor.m_Values[other], sum);
                }
            }
            if (column < row)
            {
                factor.m_Values[entry] = sum / factor.m_Values[columnDiagonal];
                continue;
            }
            // 対角: 正でなければ L·Lᵀ が作れません（不定値、または IC(0) の破綻）。
            if (std::isfinite(sum) == false || sum <= T{})
            {
                return std::nullopt;
            }
            factor.m_Values[entry] = std::sqrt(sum);
        }
        for (std::size_t entry = begin; entry <= diagonal; ++entry)
        {
            position[factor.m_ColumnIndices[entry]] = absent;
        }
        if (detail::IncompleteFactorizationFinite<T>(std::span<const T>(factor.m_Values).subspan(begin, diagonal + 1 - begin)) == false)
        {
            return std::nullopt;
        }
    }
    return factor;
}

template<std::floating_point T>
bool IncompleteCholesky0<T>::operator()(std::span<const T> input, std::span<T> output) const
{
    const std::size_t size = GetSize();
    if (input.size() != size || output.size() != size)
    {
        return false;
    }
    std::ranges::copy(input, output.begin());
    // L·y = r。各行の最後が対角です。
    for (std::size_t row = 0; row < size; ++row)
    {
        const std::size_t diagonal = m_RowOffsets[row + 1] - 1;
        T sum = output[row];
        for (std::size_t entry = m_RowOffsets[row]; entry < diagonal; ++entry)
        {
            sum = std::fma(-m_Values[entry], output[m_ColumnIndices[entry]], sum);
        }
        output[row] = sum / m_Values[diagonal];
    }
    // Lᵀ·z = y。L を行で持つため、Lᵀ の後退代入は列指向（確定した z_i を前の行へ配る）で行います。
    for (std::size_t row = size; row-- > 0;)
    {
        const std::size_t diagonal = m_RowOffsets[row + 1] - 1;
        const T value = output[row] / m_Values[diagonal];
        output[row] = value;
        for (std::size_t entry = m_RowOffsets[row]; entry < diagonal; ++entry)
        {
            output[m_ColumnIndices[entry]] = std::fma(-m_Values[entry], value, output[m_ColumnIndices[entry]]);
        }
    }
    return true;
}

template<std::floating_point T>
std::size_t IncompleteCholesky0<T>::GetSize() const
{
    return m_RowOffsets.empty() ? 0 : m_RowOffsets.size() - 1;
}

template<std::floating_point T>
std::span<const std::size_t> IncompleteCholesky0<T>::GetRowOffsets() const
{
    return m_RowOffsets;
}

template<std::floating_point T>
std::span<const std::size_t> IncompleteCholesky0<T>::GetColumnIndices() const
{
    return m_ColumnIndices;
}

template<std::floating_point T>
std::span<const T> IncompleteCholesky0<T>::GetValues() const
{
    return m_Values;
}

template<std::floating_point T>
std::size_t IncompleteCholesky0<T>::GetStorageBytes() const
{
    return (m_RowOffsets.capacity() + m_ColumnIndices.capacity()) * sizeof(std::size_t) + m_Values.capacity() * sizeof(T);
}
}
