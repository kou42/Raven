#pragma once
#include "Raven/Math/Tensor/Tensor.h"
#include <concepts>
#include <cstddef>
#include <type_traits>

// Geometry / Tensor ロードマップ T02（基本演算）と T03（テンソル積）です。
//
// 規約:
// - 演算はすべて成分ごとに定義し、同じ形（Extents が完全に一致）の Tensor 同士でのみ行います。形が違えばコンパイルエラーです。
// - Frobenius 内積 A:B = Σ A[i...] B[i...]（全成分の積和）、Frobenius ノルム |A| = sqrt(A:A) です。
// - テンソル積 (A⊗B)[i..., j...] = A[i...] B[j...] で、結果の軸は A の軸の後に B の軸を並べたものです。
//   行優先格納では、結果の線形位置は (A の線形位置) × B::Size + (B の線形位置) になります。
//   一階同士では既存の OuterProduct（Matrix を返す）と同じ成分です。
// - 非有限値の扱い: 加減算・積は IEEE 754 の規則どおりに伝播します。ノルムは NaN を含めば NaN、無限大を含めば +inf です。
namespace Raven::math::tensor
{
template<Raven::math::detail::VectorElement T, std::size_t... Extents>
[[nodiscard]] constexpr Tensor<T, Extents...> operator+(const Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b);

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
[[nodiscard]] constexpr Tensor<T, Extents...> operator-(const Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b);

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
[[nodiscard]] constexpr Tensor<T, Extents...> operator-(const Tensor<T, Extents...>& value);

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
[[nodiscard]] constexpr Tensor<T, Extents...> operator*(const Tensor<T, Extents...>& value, const std::type_identity_t<T>& scalar);

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
[[nodiscard]] constexpr Tensor<T, Extents...> operator*(const std::type_identity_t<T>& scalar, const Tensor<T, Extents...>& value);

// スカラーでの除算です。0 での除算は T の規則（浮動小数点なら IEEE 754）に従います。
template<Raven::math::detail::VectorElement T, std::size_t... Extents>
[[nodiscard]] constexpr Tensor<T, Extents...> operator/(const Tensor<T, Extents...>& value, const std::type_identity_t<T>& scalar);

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...>& operator+=(Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b);

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...>& operator-=(Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b);

template<Raven::math::detail::VectorElement T, std::size_t... Extents>
constexpr Tensor<T, Extents...>& operator*=(Tensor<T, Extents...>& value, const std::type_identity_t<T>& scalar);

// 成分積（アダマール積）です。
template<Raven::math::detail::VectorElement T, std::size_t... Extents>
[[nodiscard]] constexpr Tensor<T, Extents...> HadamardProduct(const Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b);

// Frobenius 内積 A:B です。
template<Raven::math::detail::VectorElement T, std::size_t... Extents>
[[nodiscard]] constexpr T FrobeniusInner(const Tensor<T, Extents...>& a, const Tensor<T, Extents...>& b);

// Matrix 同士の Frobenius 内積 A:B = Σij Aij Bij です（二階は既存 Matrix を優先するため、Tensor へ変換せずに使えるようにします）。
template<Raven::math::detail::VectorElement T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] constexpr T FrobeniusInner(const Matrix<T, Rows, Cols>& a, const Matrix<T, Rows, Cols>& b);

// Frobenius ノルムです。最大絶対値で正規化してから二乗和を取るため、成分が 1e200 程度でも途中で溢れません。
template<std::floating_point T, std::size_t... Extents>
[[nodiscard]] T FrobeniusNorm(const Tensor<T, Extents...>& value);

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
[[nodiscard]] T FrobeniusNorm(const Matrix<T, Rows, Cols>& value);

// 成分の絶対値の最大値です。NaN を含めば NaN を返します。
template<std::floating_point T, std::size_t... Extents>
[[nodiscard]] T MaxAbs(const Tensor<T, Extents...>& value);

// 全成分が有限なら true です。
template<std::floating_point T, std::size_t... Extents>
[[nodiscard]] bool IsFinite(const Tensor<T, Extents...>& value);

// テンソル積 A⊗B です。結果は Tensor<T, A の Extents..., B の Extents...> です。
template<Raven::math::detail::VectorElement T, std::size_t... ExtentsA, std::size_t... ExtentsB>
[[nodiscard]] constexpr Tensor<T, ExtentsA..., ExtentsB...> TensorProduct(const Tensor<T, ExtentsA...>& a, const Tensor<T, ExtentsB...>& b);

// ベクトル同士のテンソル積 (a⊗b)ij = ai bj を二階 Tensor で返します（Matrix が必要なら既存の OuterProduct を使います）。
template<Raven::math::detail::VectorElement T, std::size_t N, std::size_t M>
[[nodiscard]] constexpr Tensor<T, N, M> TensorProduct(const Vector<T, N>& a, const Vector<T, M>& b);

// 行列同士のテンソル積 (A⊗B)ijkl = Aij Bkl を四階 Tensor で返します。
template<Raven::math::detail::VectorElement T, std::size_t RowsA, std::size_t ColsA, std::size_t RowsB, std::size_t ColsB>
[[nodiscard]] constexpr Tensor<T, RowsA, ColsA, RowsB, ColsB> TensorProduct(const Matrix<T, RowsA, ColsA>& a, const Matrix<T, RowsB, ColsB>& b);
}

#include "Raven/Math/Tensor/TensorOperations.inl"
