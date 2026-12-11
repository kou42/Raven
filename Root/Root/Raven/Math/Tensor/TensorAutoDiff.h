#pragma once
#include "Raven/Math/Tensor/TensorNotation.h"
#include "Raven/Math/AutomaticDifferentiation/AutoDifferentiation.h"
#include "Raven/Math/AutomaticDifferentiation/Dual.h"
#include "Raven/Math/AutomaticDifferentiation/HyperDual.h"
#include <concepts>
#include <array>
#include <cstddef>
#include <type_traits>

// Geometry / Tensor ロードマップ T14（自動微分との連携）です。
//
// スカラーエネルギー Ψ(F)（F は 3×3、9 自由度）の勾配 P = ∂Ψ/∂F、Hessian ∂²Ψ/∂F∂F、Hessian の作用 (∂²Ψ/∂F∂F):ΔF を、
// 既存の前進モード自動微分（AutoGradient: Dual、AutoHessian / AutoHessianVectorProduct: HyperDual）で求めます。
//
// 規約:
// - 自由度の順序は TensorNotation.h の 9 成分表記（index = 3i + j）です。Pij = ∂Ψ/∂Fij、Hijkl = ∂²Ψ/∂Fij∂Fkl です。
//   Hessian は Hijkl = Hklij（major symmetry）を厳密に満たします（AutoHessian が上三角だけ評価して写すため）。
// - psi は Matrix<Dual<T>, 3> と Matrix<HyperDual<T>, 3> の両方を受け取れる汎用ラムダ等で書き、
//   Raven::math の Log / Sqrt などの Dual・HyperDual 版関数と T2 の不変量関数（ThirdInvariant など）を使います。
// - 計算量: 勾配は Ψ を 9 回、Hessian は 45 回、Hessian の作用は 9 回評価します。
// - 微分不能点（例: SVD を使うエネルギーの特異値の重複、Log(J) の J <= 0）は扱いません。そのような点での値は
//   自動微分の規則で機械的に計算された結果で、数学的な微分とは一致しない可能性があります。
namespace Raven::math::tensor
{
template<std::floating_point T>
struct EnergyGradientResult
{
    T m_Value = 0;
    Matrix<T, 3> m_Gradient{};
};

// Ψ(F) と P = ∂Ψ/∂F です。
template<std::floating_point T, class TEnergy>
[[nodiscard]] EnergyGradientResult<T> EnergyGradient(TEnergy&& psi, const Matrix<T, 3>& deformation);

// 9×9 の Hessian K[3i + j][3k + l] = ∂²Ψ/∂Fij∂Fkl です。
template<std::floating_point T, class TEnergy>
[[nodiscard]] DenseMatrix<T, 9> EnergyHessianMatrix(TEnergy&& psi, const Matrix<T, 3>& deformation);

// 四階 Tensor の Hessian Hijkl = ∂²Ψ/∂Fij∂Fkl です。
template<std::floating_point T, class TEnergy>
[[nodiscard]] Tensor4<T> EnergyHessian(TEnergy&& psi, const Matrix<T, 3>& deformation);

// Hessian の作用 (H:ΔF)ij = Σkl Hijkl ΔFkl を、Hessian を構築せずに求めます。
template<std::floating_point T, class TEnergy>
[[nodiscard]] Matrix<T, 3> EnergyHessianAction(TEnergy&& psi, const Matrix<T, 3>& deformation, const Matrix<T, 3>& direction);
}

#include "Raven/Math/Tensor/TensorAutoDiff.inl"
