#pragma once
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Physics/Continuum/LinearElasticMaterial.h"
#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <array>

// Computational Science ロードマップ Phase 5（Continuum）CM02: 4 節点の線形四面体要素（P1）です（Raven_Continuum_CM00_Baseline.md §5）。
//
// 責務: 静止形状から形状関数の勾配と体積を作り、ひずみ–変位行列 B、要素剛性 Ke、内力を返します。材料は CM01 の
// LinearElasticMaterial を受け取るだけで、全体組立・境界条件・求解（CM03）は知りません。
//
// 規約:
// - 要素の局所自由度は節点順で、節点 a（0〜3）の x、y、z が 3a、3a + 1、3a + 2 です（Baseline §3 の全体の順序と同じ並び）。
// - 形状関数 N1〜N3 の勾配は Dm⁻¹ の行、N0 の勾配はその負の和です（Dm = [X1 − X0, X2 − X0, X3 − X0]）。P1 では勾配が
//   要素内で一定なので、体積積分は 1 点（体積 × 被積分関数）で厳密です。
// - 6 成分表記は Math/Tensor と同じ xx, yy, zz, yz, xz, xy、ひずみは工学せん断ひずみです（ε_voigt = B · u_e）。
// - 線形の微小ひずみ要素なので、変形後の要素の反転は検査しません（静止形状だけを検査します）。
namespace Raven::ph::continuum
{
// 静止形状から作った要素の不変量です。構築後に変えません。
struct LinearTetElement
{
    // 静止体積 det(Dm) / 6（正）です。
    double m_RestVolume = 0.0;
    // 形状関数 N0〜N3 の勾配（静止座標についての勾配）です。
    std::array<math::DVec3, 4> m_ShapeGradients{};
};

// 4 節点の静止位置から要素を作ります。
// 失敗（m_Element は NoElement。全体組立では呼出側がセル番号に置き換えます）:
// - 座標が非有限なら NonFiniteInput。
// - |det(Dm)| <= 16ε · |X1 − X0| · |X2 − X0| · |X3 − X0| なら DegenerateElement。判定式は既存の
//   InverseTetrahedronEdgeMatrix（BarycentricCoordinates.inl）と同じで、辺長で正規化しているので相似変換で変わりません。
// - det(Dm) < 0（負の向き）なら InvertedElement。BuildTetMesh と同じく正の向きだけを受理します。
[[nodiscard]] ContinuumResult<LinearTetElement> BuildLinearTetElement(const std::array<math::DVec3, 4>& restPositions);

// ひずみ–変位行列 B（6 × 12）です。
[[nodiscard]] math::DenseMatrixRect<double, 6, 12> ComputeStrainDisplacementMatrix(const LinearTetElement& element);

// 要素の微小ひずみ ε = sym(Σa u_a ⊗ ∇N_a)（3 × 3）です。
[[nodiscard]] math::DMat3 ComputeElementStrain(const LinearTetElement& element, const std::array<double, 12>& displacement);

// 要素剛性 Ke = V Bᵀ D B（12 × 12）です。上三角だけを計算して下三角へ写すため、厳密に対称です。
[[nodiscard]] math::DenseMatrix<double, 12> ComputeElementStiffness(const LinearTetElement& element, const LinearElasticMaterial& material);

// 内力 f_a = V σ ∇N_a（12 成分、弾性エネルギー V Ψ(ε(u)) の u についての勾配）です。Ke · u と同じ値を、行列を作らずに求めます。
[[nodiscard]] std::array<double, 12> ComputeElementInternalForce(const LinearTetElement& element, const LinearElasticMaterial& material, const std::array<double, 12>& displacement);
}
