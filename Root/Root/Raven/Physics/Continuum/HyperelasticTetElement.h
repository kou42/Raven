#pragma once
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include "Raven/Physics/Continuum/NeoHookeanMaterial.h"
#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <array>

// Continuum Advanced Candidates CA04: 有限変形の 4 節点四面体要素（P1）です（Raven_Continuum_CA00_Baseline.md CA04）。
//
// 責務: 静止形状の不変量（CM02 の LinearTetElement をそのまま使います）と節点変位から、変形勾配 F、要素のエネルギー V Ψ(F)、
// 内力 f_a = V P ∇N_a、接線剛性 K_e を返します。材料は CA03 の NeoHookeanMaterial、全体組立と求解は HyperelasticStatic.h です。
//
// 規約:
// - 局所自由度の並びは CM02 と同じ（節点 a の x、y、z が 3a、3a + 1、3a + 2）。変位は静止位置からの変位です。
// - F = I + Σa u_a ⊗ ∇N_a です。変形後の位置 X + u から F を作ると、静止座標が大きいとき 1 との桁落ちが生じるため（Roadmap §10）、
//   変位から直接作ります。
// - 接線剛性 K_e(3a + i, 3b + k) = V Σj Σl Aijkl ∇N_a,j ∇N_b,l です（A = ∂P/∂F）。上三角だけを計算して下三角へ写すため、厳密に対称です。
// - 材料の失敗（J ≤ 0 の InvertedElement など）はそのまま返します。m_Element は NoElement で、全体組立では呼出側がセル番号に置き換えます。
namespace Raven::ph::continuum
{
// 要素のエネルギーと内力です。
struct HyperelasticElementForce
{
    // V Ψ(F) です。
    double m_Energy = 0.0;
    // f_a = V P ∇N_a（12 成分）。要素のエネルギーの節点変位についての勾配です。
    std::array<double, 12> m_Force{};
};

// F = I + Σa u_a ⊗ ∇N_a です。
[[nodiscard]] math::DMat3 ComputeElementDeformationGradient(const LinearTetElement& element, const std::array<double, 12>& displacement);

// 要素のエネルギーと内力です。失敗は ComputeNeoHookeanStress と同じです。
[[nodiscard]] ContinuumResult<HyperelasticElementForce> ComputeHyperelasticElementForce(const LinearTetElement& element,
                                                                                      const NeoHookeanMaterial& material,
                                                                                      const std::array<double, 12>& displacement);

// 接線剛性 K_e（12 × 12、内力の節点変位についての Jacobian）です。失敗は ComputeNeoHookeanTangent と同じです。
// 変位 0 では CM02 の ComputeElementStiffness と同じ行列になります（F = I で A が線形弾性の C と一致するため）。
[[nodiscard]] ContinuumResult<math::DenseMatrix<double, 12>> ComputeHyperelasticElementStiffness(const LinearTetElement& element,
                                                                                               const NeoHookeanMaterial& material,
                                                                                               const std::array<double, 12>& displacement);
}
