#pragma once
#include "Raven/Math/Tensor/TensorOperations.h"
#include <array>
#include <concepts>
#include <cstddef>

// Geometry / Tensor ロードマップ T04（縮約）と T05（二重縮約・軸置換）です。
//
// 規約:
// - 軸番号は 0 始まりで、テンプレート引数として与えます。軸の重複、範囲外の軸、次元の不一致は requires 制約で拒否し、
//   コンパイルエラーになります（実行時の失敗値は返しません）。
// - 縮約の結果の軸は、残った軸を元の順序のまま並べたものです。二つの Tensor 間の縮約では A の残りの軸、B の残りの軸の順です。
//   全軸が縮約された場合（二階 Tensor の Trace、一階同士の縮約）の結果はスカラー T です。
// - 置換 Permute<P0, ..., P(r-1)>(A) の結果 B は「B の第 k 軸 = A の第 Pk 軸」で、B[i0, ..., i(r-1)] = A[j]、j[Pk] = ik です。
//   InversePermute<P...> は Permute<P...> の逆で、InversePermute<P...>(Permute<P...>(A)) == A です。
// - 二重縮約は隣接する 2 軸同士の縮約で、(C:X)ij = Σkl Cijkl Xkl、(X:C)kl = Σij Xij Cijkl、(C:D)ijmn = Σkl Cijkl Dklmn です。
//   二階同士の A:B は TensorOperations.h の FrobeniusInner を使います。
// - Contract は全成分を走査する参照実装です（二つの Tensor 間では O(SizeA × SizeB)）。性能が必要な特定の形は
//   DoubleContract のような専用関数を使います。
namespace Raven::math::tensor
{
namespace detail
{
// 2 軸が範囲内・互いに異なり・同じ次元なら true です。範囲外の軸でも配列を範囲外参照しません（制約式で使うため）。
template<std::size_t N>
[[nodiscard]] constexpr bool CanContractAxes(const std::array<std::size_t, N>& shape, std::size_t axisA, std::size_t axisB) noexcept;

// 2 つの Tensor の指定軸が範囲内で同じ次元なら true です。
template<std::size_t NA, std::size_t NB>
[[nodiscard]] constexpr bool CanContractPair(const std::array<std::size_t, NA>& shapeA, std::size_t axisA, const std::array<std::size_t, NB>& shapeB, std::size_t axisB) noexcept;

// values が 0..N-1 の置換なら true です。
template<std::size_t N, std::size_t M>
[[nodiscard]] constexpr bool IsPermutation(const std::array<std::size_t, M>& values) noexcept;

// 2 軸を取り除いた並びです。範囲外の軸は無視します。
template<std::size_t N>
[[nodiscard]] constexpr std::array<std::size_t, (N >= 2 ? N - 2 : 0)> RemoveAxes(const std::array<std::size_t, N>& values, std::size_t axisA, std::size_t axisB) noexcept;

// 1 軸を取り除いた並びです。範囲外の軸は無視します。
template<std::size_t N>
[[nodiscard]] constexpr std::array<std::size_t, (N >= 1 ? N - 1 : 0)> RemoveAxis(const std::array<std::size_t, N>& values, std::size_t axis) noexcept;

template<std::size_t NA, std::size_t NB>
[[nodiscard]] constexpr std::array<std::size_t, NA + NB> Concatenate(const std::array<std::size_t, NA>& a, const std::array<std::size_t, NB>& b) noexcept;

// Permute<P...> の結果の Shape（第 k 軸 = 入力の第 Pk 軸）です。範囲外の Pk は 1 とします。
template<std::size_t N, std::size_t M>
[[nodiscard]] constexpr std::array<std::size_t, M> PermutedShape(const std::array<std::size_t, N>& shape, const std::array<std::size_t, M>& permutation) noexcept;

// InversePermute<P...> の結果の Shape（第 Pk 軸 = 入力の第 k 軸）です。
template<std::size_t N, std::size_t M>
[[nodiscard]] constexpr std::array<std::size_t, N> InversePermutedShape(const std::array<std::size_t, N>& shape, const std::array<std::size_t, M>& permutation) noexcept;

template<class T, std::size_t AxisA, std::size_t AxisB, std::size_t... Extents>
using ContractionResult = ShapedTensor<T, (sizeof...(Extents) >= 2 ? sizeof...(Extents) - 2 : 0), RemoveAxes(std::array<std::size_t, sizeof...(Extents)>{Extents...}, AxisA, AxisB)>;

template<class T, std::size_t AxisA, std::size_t AxisB, class TExtentsA, class TExtentsB>
struct PairContractionResultImpl;

template<class T, std::size_t AxisA, std::size_t AxisB, std::size_t... ExtentsA, std::size_t... ExtentsB>
struct PairContractionResultImpl<T, AxisA, AxisB, std::index_sequence<ExtentsA...>, std::index_sequence<ExtentsB...>>
{
    static constexpr std::size_t RankA = sizeof...(ExtentsA);
    static constexpr std::size_t RankB = sizeof...(ExtentsB);
    static constexpr std::size_t ResultRank = (RankA >= 1 ? RankA - 1 : 0) + (RankB >= 1 ? RankB - 1 : 0);
    using type = ShapedTensor<T, ResultRank, Concatenate(RemoveAxis(std::array<std::size_t, RankA>{ExtentsA...}, AxisA), RemoveAxis(std::array<std::size_t, RankB>{ExtentsB...}, AxisB))>;
};

template<class T, std::size_t AxisA, std::size_t AxisB, class TExtentsA, class TExtentsB>
using PairContractionResult = typename PairContractionResultImpl<T, AxisA, AxisB, TExtentsA, TExtentsB>::type;
}

// 単一 Tensor の第 AxisA 軸と第 AxisB 軸の縮約 Σk A[..., k, ..., k, ...] です。
template<std::size_t AxisA, std::size_t AxisB, Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (detail::CanContractAxes(std::array<std::size_t, sizeof...(Extents)>{Extents...}, AxisA, AxisB))
[[nodiscard]] constexpr detail::ContractionResult<T, AxisA, AxisB, Extents...> Contract(const Tensor<T, Extents...>& value);

// A の第 AxisA 軸と B の第 AxisB 軸の縮約 Σk A[..., k, ...] B[..., k, ...] です。
// 一階同士では内積、二階同士の Contract<1, 0> では行列積になります。
template<std::size_t AxisA, std::size_t AxisB, Raven::math::detail::VectorElement T, std::size_t... ExtentsA, std::size_t... ExtentsB>
    requires (detail::CanContractPair(std::array<std::size_t, sizeof...(ExtentsA)>{ExtentsA...}, AxisA, std::array<std::size_t, sizeof...(ExtentsB)>{ExtentsB...}, AxisB))
[[nodiscard]] constexpr detail::PairContractionResult<T, AxisA, AxisB, std::index_sequence<ExtentsA...>, std::index_sequence<ExtentsB...>> Contract(const Tensor<T, ExtentsA...>& a, const Tensor<T, ExtentsB...>& b);

// 二階 Tensor の Trace Σi Aii です（Matrix には既存の Matrix::Trace があります）。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr T Trace(const Tensor<T, N, N>& value);

// (C:X)ij = Σkl Cijkl Xkl です。
template<Raven::math::detail::VectorElement T, std::size_t A, std::size_t B, std::size_t C, std::size_t D>
[[nodiscard]] constexpr Tensor<T, A, B> DoubleContract(const Tensor<T, A, B, C, D>& left, const Tensor<T, C, D>& right);

// (X:C)kl = Σij Xij Cijkl です。
template<Raven::math::detail::VectorElement T, std::size_t A, std::size_t B, std::size_t C, std::size_t D>
[[nodiscard]] constexpr Tensor<T, C, D> DoubleContract(const Tensor<T, A, B>& left, const Tensor<T, A, B, C, D>& right);

// (C:D)ijmn = Σkl Cijkl Dklmn です。
template<Raven::math::detail::VectorElement T, std::size_t A, std::size_t B, std::size_t C, std::size_t D, std::size_t E, std::size_t F>
[[nodiscard]] constexpr Tensor<T, A, B, E, F> DoubleContract(const Tensor<T, A, B, C, D>& left, const Tensor<T, C, D, E, F>& right);

// Matrix を相手にした二重縮約です（二階は既存 Matrix を優先するため）。
template<Raven::math::detail::VectorElement T, std::size_t A, std::size_t B, std::size_t C, std::size_t D>
[[nodiscard]] constexpr Matrix<T, A, B> DoubleContract(const Tensor<T, A, B, C, D>& left, const Matrix<T, C, D>& right);

template<Raven::math::detail::VectorElement T, std::size_t A, std::size_t B, std::size_t C, std::size_t D>
[[nodiscard]] constexpr Matrix<T, C, D> DoubleContract(const Matrix<T, A, B>& left, const Tensor<T, A, B, C, D>& right);

// 軸の置換です（規約はファイル冒頭）。Axes が 0..Rank-1 の置換でなければコンパイルエラーです。
template<std::size_t... Axes, Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (detail::IsPermutation<sizeof...(Extents)>(std::array<std::size_t, sizeof...(Axes)>{Axes...}))
[[nodiscard]] constexpr detail::ShapedTensor<T, sizeof...(Axes), detail::PermutedShape(std::array<std::size_t, sizeof...(Extents)>{Extents...}, std::array<std::size_t, sizeof...(Axes)>{Axes...})> Permute(const Tensor<T, Extents...>& value);

// Permute<Axes...> の逆置換です。
template<std::size_t... Axes, Raven::math::detail::VectorElement T, std::size_t... Extents>
    requires (detail::IsPermutation<sizeof...(Extents)>(std::array<std::size_t, sizeof...(Axes)>{Axes...}))
[[nodiscard]] constexpr detail::ShapedTensor<T, sizeof...(Extents), detail::InversePermutedShape(std::array<std::size_t, sizeof...(Extents)>{Extents...}, std::array<std::size_t, sizeof...(Axes)>{Axes...})> InversePermute(const Tensor<T, Extents...>& value);

// 二階 Tensor の転置 (Aᵀ)ij = Aji です（Matrix には既存の Matrix::Transposed があります）。
template<Raven::math::detail::VectorElement T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] constexpr Tensor<T, Cols, Rows> Transpose(const Tensor<T, Rows, Cols>& value);

// 第 AxisA 軸と第 AxisB 軸についての対称化 (A + A の 2 軸を入れ替えたもの) / 2 です。
// 二階では sym(A) = (A + Aᵀ) / 2、四階の <0, 1> では minor symmetry の前半 (Cijkl + Cjikl) / 2 になります。
template<std::size_t AxisA, std::size_t AxisB, std::floating_point T, std::size_t... Extents>
    requires (detail::CanContractAxes(std::array<std::size_t, sizeof...(Extents)>{Extents...}, AxisA, AxisB))
[[nodiscard]] constexpr Tensor<T, Extents...> SymmetrizeAxes(const Tensor<T, Extents...>& value);
}

#include "Raven/Math/Tensor/TensorContraction.inl"
