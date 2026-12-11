#pragma once
#include "Raven/Math/Tensor/FourthOrderTensor.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <array>
#include <concepts>
#include <cstddef>
#include <optional>

// Geometry / Tensor ロードマップ T12（Voigt / Mandel 表記）と T13 の 9×9 表記です。すべて 3 次元です。
//
// 6 成分表記（対称二階 Tensor、minor symmetry を持つ四階 Tensor 専用）:
// - 成分の順序は xx, yy, zz, yz, xz, xy（VoigtIndexPairs、添字 0..5）に固定します。
// - Voigt 応力: [σxx, σyy, σzz, σyz, σxz, σxy]。Voigt ひずみ（工学ひずみ）: せん断成分を 2 倍した [εxx, εyy, εzz, 2εyz, 2εxz, 2εxy]。
//   この組み合わせで σ:ε = σV·εV（エネルギー）と σV = CV εV（作用）が成り立ちます。CV[I][J] = Cijkl（(ij) = 組 I、(kl) = 組 J）。
// - Mandel: せん断成分を √2 倍した [axx, ayy, azz, √2 ayz, √2 axz, √2 axy] で、応力・ひずみを区別せず A:B = AM·BM が成り立ちます。
//   CM[I][J] = wI wJ Cijkl（w は直応力成分で 1、せん断成分で √2）で、σM = CM εM です。Mandel の 6×6 は C の major symmetry に応じて対称になります。
// - 非対称の二階 Tensor、minor symmetry を持たない四階 Tensor を 6 成分へ変換すると情報が失われるため nullopt を返します。
//   変形勾配に関する接線 ∂P/∂F のような一般の四階 Tensor は 9×9 表記を使ってください（6×6 へ無条件には縮約しません）。
//
// 9 成分表記（一般の二階・四階 Tensor）:
// - 二階 Tensor Aij を長さ 9 のベクトル a[3i + j] に、四階 Tensor Cijkl を 9×9 行列 K[3i + j][3k + l] に対応させます。
//   これは Tensor の行優先格納そのもの（81 成分 = 9 行 × 9 列）で、(C:X) は K · flatten(X) と一致します。
namespace Raven::math::tensor
{
// Voigt / Mandel 成分 0..5 に対応する添字の組 (i, j) です（i <= j）。
inline constexpr std::array<std::array<std::size_t, 2>, 6> VoigtIndexPairs{{{0, 0}, {1, 1}, {2, 2}, {1, 2}, {0, 2}, {0, 1}}};

// 対称二階 Tensor → Voigt 応力ベクトルです。非対称（IsSymmetric が false）なら nullopt です。対角外は (Aij + Aji) / 2 を使います。
template<std::floating_point T>
[[nodiscard]] std::optional<DenseVector<T, 6>> ToVoigtStress(const Matrix<T, 3>& value, T relativeTolerance = DefaultTensorTolerance<T>());

template<std::floating_point T>
[[nodiscard]] constexpr Matrix<T, 3> FromVoigtStress(const DenseVector<T, 6>& value);

// 対称二階 Tensor → Voigt ひずみ（工学ひずみ、せん断成分 2 倍）です。非対称なら nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<DenseVector<T, 6>> ToVoigtStrain(const Matrix<T, 3>& value, T relativeTolerance = DefaultTensorTolerance<T>());

template<std::floating_point T>
[[nodiscard]] constexpr Matrix<T, 3> FromVoigtStrain(const DenseVector<T, 6>& value);

// 対称二階 Tensor → Mandel ベクトル（せん断成分 √2 倍）です。非対称なら nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<DenseVector<T, 6>> ToMandel(const Matrix<T, 3>& value, T relativeTolerance = DefaultTensorTolerance<T>());

template<std::floating_point T>
[[nodiscard]] Matrix<T, 3> FromMandel(const DenseVector<T, 6>& value);

// minor symmetry を持つ四階 Tensor → Voigt 6×6 です。minor symmetry を持たなければ nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<DenseMatrix<T, 6>> ToVoigtStiffness(const Tensor4<T>& value, T relativeTolerance = DefaultTensorTolerance<T>());

// Voigt 6×6 → minor symmetry を持つ四階 Tensor です。
template<std::floating_point T>
[[nodiscard]] constexpr Tensor4<T> FromVoigtStiffness(const DenseMatrix<T, 6>& value);

// minor symmetry を持つ四階 Tensor → Mandel 6×6 です。minor symmetry を持たなければ nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<DenseMatrix<T, 6>> ToMandelStiffness(const Tensor4<T>& value, T relativeTolerance = DefaultTensorTolerance<T>());

// Mandel 6×6 → minor symmetry を持つ四階 Tensor です。
template<std::floating_point T>
[[nodiscard]] Tensor4<T> FromMandelStiffness(const DenseMatrix<T, 6>& value);

// 二階 Tensor → 長さ 9 のベクトル a[3i + j] = Aij です。
template<Raven::math::detail::VectorElement T>
[[nodiscard]] constexpr DenseVector<T, 9> FlattenNine(const Matrix<T, 3>& value);

template<Raven::math::detail::VectorElement T>
[[nodiscard]] constexpr Matrix<T, 3> UnflattenNine(const DenseVector<T, 9>& value);

// 四階 Tensor → 9×9 行列 K[3i + j][3k + l] = Cijkl です。対称性は要求しません。
template<Raven::math::detail::VectorElement T>
[[nodiscard]] constexpr DenseMatrix<T, 9> ToNineByNine(const Tensor4<T>& value);

template<Raven::math::detail::VectorElement T>
[[nodiscard]] constexpr Tensor4<T> FromNineByNine(const DenseMatrix<T, 9>& value);
}

#include "Raven/Math/Tensor/TensorNotation.inl"
