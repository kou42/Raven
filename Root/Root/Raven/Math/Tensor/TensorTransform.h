#pragma once
#include "Raven/Math/Tensor/Tensor.h"
#include "Raven/Math/Tensor/TensorDecomposition.h"
#include <concepts>
#include <cstddef>

// Geometry / Tensor ロードマップ T10（座標変換）です。
//
// 規約:
// - Q は直交行列（QᵀQ = I）で、ベクトルを v′ = Q v と回転させる「能動回転」を表します（既存 Matrix の列ベクトル規約）。
// - 二階 Tensor の能動回転は A′ = Q A Qᵀ（A′ij = Qip Qjq Apq）、四階は C′ijkl = Qip Qjq Qkr Qls Cpqrs です。
//   これにより (A′ v′) = Q (A v)、C′:(Q X Qᵀ) = Q (C:X) Qᵀ が成り立ちます。
// - 受動変換（同じ Tensor を回転した座標系で表す）は能動回転の逆で、A″ = Qᵀ A Q です（InverseRotate*）。
// - Q の直交性は前提条件で、関数側では検査も補正もしません（必要なら IsOrthogonal で確認します）。
//   直交でない行列を渡した場合は単なる合同変換になり、不変量は保存されません。
// - 一般基底・共変／反変成分の区別、変形勾配の空間側・物質側の区別は扱いません（ロードマップどおり別途設計・Physics 側）。
namespace Raven::math::tensor
{
// ‖QᵀQ − I‖ の最大成分 <= relativeTolerance なら true です。非有限成分を含めば false です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] bool IsOrthogonal(const Matrix<T, N>& q, T relativeTolerance = DefaultTensorTolerance<T>());

// A′ = Q A Qᵀ です。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr Matrix<T, N> RotateTensor(const Matrix<T, N>& q, const Matrix<T, N>& value);

// A″ = Qᵀ A Q です（RotateTensor の逆）。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr Matrix<T, N> InverseRotateTensor(const Matrix<T, N>& q, const Matrix<T, N>& value);

// C′ijkl = Qip Qjq Qkr Qls Cpqrs です。各軸に順に Q を作用させるため、計算量は O(4 N⁵) です。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr Tensor<T, N, N, N, N> RotateTensor(const Matrix<T, N>& q, const Tensor<T, N, N, N, N>& value);

// RotateTensor（四階）の逆で、各軸に Qᵀ を作用させます。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr Tensor<T, N, N, N, N> InverseRotateTensor(const Matrix<T, N>& q, const Tensor<T, N, N, N, N>& value);
}

#include "Raven/Math/Tensor/TensorTransform.inl"
