#pragma once
#include "Raven/Math/Tensor/TensorDecomposition.h"
#include "Raven/Math/Tensor/TensorOperations.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseEigen.h"
#include <array>
#include <concepts>
#include <cstddef>
#include <optional>

// Geometry / Tensor ロードマップ T08（不変量）と T09（主値・主方向）です。
//
// 規約:
// - I1 = tr(A)、I2 = ((tr A)² − tr(A²)) / 2、I3 = det(A)（3 次元）です。特性多項式は det(λI − A) = λ³ − I1 λ² + I2 λ − I3 です。
//   I2 は除算を避けるため、主小行列式の和 Σ(i<j) (Aii Ajj − Aij Aji) で計算します（数式としては上と同じ値です）。
// - J2 = dev(A):dev(A) / 2、J3 = det(dev(A)) です（ロードマップの定義）。対称 Tensor では J2 = −I2(dev(A)) と一致します。
//   非対称 Tensor にも計算はできますが、塑性論などで使う J2 / J3 は対称 Tensor を前提にしています。
// - 主値・主方向は既存の JacobiEigenvalue（巡回 Jacobi 法）を使います。主値は昇順、主方向は m_Directions の第 k 列です。
//   JacobiEigenvalue は成分が完全一致しない行列を非対称として拒否するため、ほぼ対称な入力は先に Symmetric() を通してください。
// - 重複した主値に対応する主方向は一意に決まりません（その固有空間内の任意の正規直交基底が解です）。
//   隣の主値との差が separationTolerance × max|λ| 以下の場合、m_IsDirectionUnique[k] を false にして知らせます。
namespace Raven::math::tensor
{
// 3 次元の主不変量です。
template<Raven::math::detail::VectorElement T>
struct PrincipalInvariantSet
{
    T m_First{};
    T m_Second{};
    T m_Third{};
};

// 対称 Tensor の主値・主方向です。
template<std::floating_point T, std::size_t N>
struct PrincipalDecomposition
{
    // 主値（昇順）です。
    std::array<T, N> m_Values{};
    // 第 k 列が m_Values[k] の単位主方向です。3 次元では右手系（det = +1）にそろえます。
    Matrix<T, N> m_Directions{};
    // 隣の主値と分離していて、主方向が（符号を除き）一意なら true です。
    std::array<bool, N> m_IsDirectionUnique{};
    // Jacobi 法の掃引回数です。
    std::size_t m_Sweeps = 0;
};

// I1 = tr(A) です。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr T FirstInvariant(const Matrix<T, N>& value);

// I2 = ((tr A)² − tr(A²)) / 2 です。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr T SecondInvariant(const Matrix<T, N>& value);

// I3 = det(A) を余因子展開で計算します（Matrix::Determinant は浮動小数点限定のため、Dual でも使えるよう別に実装します）。
template<Raven::math::detail::VectorElement T>
[[nodiscard]] constexpr T ThirdInvariant(const Matrix<T, 3>& value);

template<Raven::math::detail::VectorElement T>
[[nodiscard]] constexpr PrincipalInvariantSet<T> PrincipalInvariants(const Matrix<T, 3>& value);

// J2 = dev(A):dev(A) / 2 です。
template<FractionalElement T, std::size_t N>
[[nodiscard]] constexpr T J2(const Matrix<T, N>& value);

// J3 = det(dev(A)) です。
template<FractionalElement T>
[[nodiscard]] constexpr T J3(const Matrix<T, 3>& value);

// 対称 Tensor の主値・主方向です。非対称（成分が完全一致しない）・非有限・Jacobi 法の非収束は nullopt です。
// eigenTolerance は JacobiEigenvalue の収束判定（非対角の Frobenius ノルム <= eigenTolerance × ‖A‖_F）です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<PrincipalDecomposition<T, N>> PrincipalValues(const Matrix<T, N>& value, T separationTolerance = T(64) * std::numeric_limits<T>::epsilon(), T eigenTolerance = T(8) * std::numeric_limits<T>::epsilon());
}

#include "Raven/Math/Tensor/TensorInvariants.inl"
