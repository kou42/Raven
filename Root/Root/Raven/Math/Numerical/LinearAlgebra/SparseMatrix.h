#pragma once

#include "Raven/Math/MathMatrix.h"

#include <span>
#include <vector>

namespace Raven::math
{
// BlockSize > 1 の COO 位置はブロック単位、Apply と GetDiagonal はスカラー単位です。
template<std::floating_point T, std::size_t BlockSize = 1>
    requires (BlockSize > 0)
class SparseMatrix
{
public:
    using Value = std::conditional_t<BlockSize == 1, T, Matrix<T, BlockSize>>;

    struct Entry
    {
        std::size_t m_Row;
        std::size_t m_Column;
        Value m_Value;
    };

    // COO の重複を入力順に加算し、ゼロを除いて列番号順の CSR にします。
    // 範囲外の添字、非有限値、加算や寸法のオーバーフローは nullopt です。
    [[nodiscard]] static std::optional<SparseMatrix> FromCOO(
        std::size_t rows, std::size_t columns, std::span<const Entry> entries);

    [[nodiscard]] std::size_t GetSize() const;
    [[nodiscard]] std::size_t GetColumnCount() const;
    [[nodiscard]] std::span<const std::size_t> GetRowOffsets() const;
    [[nodiscard]] std::span<const std::size_t> GetColumnIndices() const;
    [[nodiscard]] std::span<const Value> GetValues() const;
    [[nodiscard]] std::size_t GetStorageBytes() const;

    // 入出力は別領域です。演算中に失敗した場合の出力は未規定です。
    [[nodiscard]] bool Apply(std::span<const T> input, std::span<T> output) const;
    // Aᵀ·input を output に書きます（input は行数、output は列数の寸法）。CSR を転置せずに列方向へ散布加算します。
    // LSQR / LSMR の転置作用の契約（MatrixFreeTransposeOperator）を満たすために使います。入出力は別領域です。
    [[nodiscard]] bool ApplyTranspose(std::span<const T> input, std::span<T> output) const;
    [[nodiscard]] bool GetDiagonal(std::span<T> output) const;

private:
    SparseMatrix() = default;
    std::size_t m_BlockColumns = 0;
    std::vector<std::size_t> m_RowOffsets;
    std::vector<std::size_t> m_ColumnIndices;
    std::vector<Value> m_Values;
};

template<std::floating_point T, std::size_t BlockSize = 3>
    requires (BlockSize > 1)
using BlockSparseMatrix = SparseMatrix<T, BlockSize>;
}

#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.inl"
