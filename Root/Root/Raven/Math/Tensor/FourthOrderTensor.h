#pragma once
#include "Raven/Math/Tensor/Tensor.h"
#include "Raven/Math/Tensor/TensorDecomposition.h"
#include <concepts>
#include <cstddef>

// Geometry / Tensor ロードマップ T11（四階 Tensor）です。
//
// 規約:
// - 四階 Tensor は T1 の Tensor<T, N, N, N, N>（3 次元では Tensor4<T>、81 成分）で表し、二重縮約は TensorContraction.h の
//   DoubleContract（(C:X)ij = Σkl Cijkl Xkl）を使います。
// - 恒等作用素 Iijkl = δik δjl（I:X = X）、転置作用素 Tijkl = δil δjk（T:X = Xᵀ）、
//   対称恒等作用素 Sijkl = (δik δjl + δil δjk) / 2（S:X = sym(X)）です。
// - minor symmetry は Cijkl = Cjikl = Cijlk、major symmetry は Cijkl = Cklij です。対称性は材料や演算に依存するため、
//   Tensor 型には強制せず判定関数だけを提供します（例: 変形勾配に関する接線 ∂P/∂F は一般に minor symmetry を持ちません）。
// - 判定の相対許容値は成分の最大絶対値に対する比です。非有限成分を含めば false です。
namespace Raven::math::tensor
{
// 恒等作用素 Iijkl = δik δjl です。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr Tensor<T, N, N, N, N> IdentityFourth();

// 転置作用素 Tijkl = δil δjk です。
template<Raven::math::detail::VectorElement T, std::size_t N>
[[nodiscard]] constexpr Tensor<T, N, N, N, N> TransposerFourth();

// 対称恒等作用素 Sijkl = (δik δjl + δil δjk) / 2 です。S:X = sym(X)、S:S = S です。
template<FractionalElement T, std::size_t N>
[[nodiscard]] constexpr Tensor<T, N, N, N, N> SymmetricIdentityFourth();

// minor symmetry（Cijkl = Cjikl かつ Cijkl = Cijlk）を持てば true です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] bool HasMinorSymmetry(const Tensor<T, N, N, N, N>& value, T relativeTolerance = DefaultTensorTolerance<T>());

// major symmetry（Cijkl = Cklij）を持てば true です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] bool HasMajorSymmetry(const Tensor<T, N, N, N, N>& value, T relativeTolerance = DefaultTensorTolerance<T>());
}

#include "Raven/Math/Tensor/FourthOrderTensor.inl"
