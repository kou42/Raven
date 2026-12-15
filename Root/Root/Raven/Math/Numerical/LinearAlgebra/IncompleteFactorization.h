#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/SparseMatrix.h"

#include <optional>
#include <span>
#include <vector>

namespace Raven::math
{
// 零 fill-in の不完全 LU 分解 ILU(0) による前処理です（Saad『Iterative Methods for Sparse Linear Systems』第 2 版 §10.3.2）。
// A の非零パターンの上だけで L（単位下三角）と U（上三角）を求め、パターン上では (L·U)_ij = a_ij となります。
// operator()(r, z) は z = U⁻¹·L⁻¹·r を書き、MatrixFree の PCG 以外の解法（GMRES、BiCGSTAB）の前処理 callable として渡せます。
// L·U は一般に非対称なため、SPD を前提とする PCG・MINRES には IncompleteCholesky0 を使います。
// 作成後は元の行列を参照せず、係数を複製して所有します。適用は割当を行わず、読み取り専用なので複数スレッドから同時に呼べます。
template<std::floating_point T>
class IncompleteLU0
{
public:
    // 正方で、全行の対角が非零パターンに含まれる行列が必要です（SparseMatrix はゼロを除くため、値 0 の対角も欠落扱い）。
    // 非正方、対角の欠落、零または非有限のピボット、非有限な係数は nullopt です。
    // ピボット選択は行いません。M 行列（Meijerink & van der Vorst 1977）や対角優位行列以外では失敗し得ます。
    [[nodiscard]] static std::optional<IncompleteLU0> FromMatrix(const SparseMatrix<T>& matrix);

    // output = U⁻¹·L⁻¹·input。寸法が一致しない場合は false です。
    [[nodiscard]] bool operator()(std::span<const T> input, std::span<T> output) const;

    [[nodiscard]] std::size_t GetSize() const;
    // L と U を元の CSR と同じパターンにまとめて保持します（対角は U の対角、L の単位対角は持ちません）。検証用です。
    [[nodiscard]] std::span<const std::size_t> GetRowOffsets() const;
    [[nodiscard]] std::span<const std::size_t> GetColumnIndices() const;
    [[nodiscard]] std::span<const T> GetValues() const;
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    IncompleteLU0() = default;
    std::vector<std::size_t> m_RowOffsets;
    std::vector<std::size_t> m_ColumnIndices;
    std::vector<std::size_t> m_DiagonalPositions;
    std::vector<T> m_Values;
};

// 零 fill-in の不完全 Cholesky 分解 IC(0) による前処理です（Saad 第 2 版 §10.3.2 の対称版）。
// A の下三角（対角を含む）の非零パターンの上だけで L を求め、パターン上では (L·Lᵀ)_ij = a_ij となります。
// M = L·Lᵀ は対称正定値なので、PCG と MINRES（SPD の前処理を要求）にも渡せます。
// 作成後は元の行列を参照せず、下三角の係数を複製して所有します。適用は割当を行わず、複数スレッドから同時に呼べます。
template<std::floating_point T>
class IncompleteCholesky0
{
public:
    // 下三角（列 ≤ 行）だけを読みます。A の対称性は呼出側の前提で、上三角は検査しません。
    // 非正方、対角の欠落、ピボット（l_ii² になる値）が正でない、非有限な係数は nullopt です。
    // 存在が保証されるのは対称 M 行列などで（Meijerink & van der Vorst 1977）、一般の SPD 行列では失敗し得ます。
    [[nodiscard]] static std::optional<IncompleteCholesky0> FromMatrix(const SparseMatrix<T>& matrix);

    // output = L⁻ᵀ·L⁻¹·input。寸法が一致しない場合は false です。
    [[nodiscard]] bool operator()(std::span<const T> input, std::span<T> output) const;

    [[nodiscard]] std::size_t GetSize() const;
    // L の下三角 CSR（各行の最後が対角）です。検証用です。
    [[nodiscard]] std::span<const std::size_t> GetRowOffsets() const;
    [[nodiscard]] std::span<const std::size_t> GetColumnIndices() const;
    [[nodiscard]] std::span<const T> GetValues() const;
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    IncompleteCholesky0() = default;
    std::vector<std::size_t> m_RowOffsets;
    std::vector<std::size_t> m_ColumnIndices;
    std::vector<T> m_Values;
};
}

#include "Raven/Math/Numerical/LinearAlgebra/IncompleteFactorization.inl"
