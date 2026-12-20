#pragma once
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/Tensor/Tensor.h"

// Continuum Advanced Candidates CA03: 圧縮性 Neo-Hookean の構成則です（Raven_Continuum_CA00_Baseline.md CA03）。
//
// 責務: 変形勾配 F からエネルギー密度 Ψ、第 1 Piola–Kirchhoff 応力 P、材料接線 ∂P/∂F を返すことだけを担います。
// 要素・全体組立・Newton 法は別の層（CA04）で扱い、この層はそれらを知りません（Master L105 の分離）。
//
// 式（Sifakis & Barbič 2012 §3.6。J = det F、I1 = F:F）:
//   Ψ = μ/2 (I1 − 3) − μ ln J + λ/2 (ln J)²
//   P = μ (F − F⁻ᵀ) + λ ln J F⁻ᵀ
//   ∂Pij/∂Fkl = μ δik δjl + (μ − λ ln J) F⁻¹jk F⁻¹li + λ F⁻ᵀij F⁻ᵀkl
// F = I では P = 0、∂P/∂F は CM01 の線形弾性の Cijkl と同じ値になります。
//
// 規約:
// - λ・μ は CM01 と同じ (E, ν) からの換算（MakeLinearElasticMaterial）で作ります。
// - J ≤ 0 ではエネルギーと応力が定義されない（ln J が実数でない）ため InvertedElement を返します。F を別の値に置き換える
//   処理（反転要素の修正）は行いません。
// - F の成分が非有限なら NonFiniteInput です。J > 0 でも J が極端に小さく F⁻¹ や ln J が有限でなくなる場合は
//   DegenerateElement です。どの失敗も m_Element は NoElement です（要素の位置は呼出側が知っています）。
// - F⁻ᵀ は余因子行列 cof(F) を J で割って作ります（DMat3::Inverse の許容値判定は使いません）。
namespace Raven::ph::continuum
{
// Lamé 定数 λ、μ で表した圧縮性 Neo-Hookean 材料です。MakeNeoHookeanMaterial で作ると受理条件を満たします。
struct NeoHookeanMaterial
{
    double m_Lambda = 0.0;
    double m_Mu = 0.0;
};

// ヤング率 E と Poisson 比 ν から作ります。受理条件と失敗は MakeLinearElasticMaterial と同じです（InvalidMaterial）。
[[nodiscard]] ContinuumResult<NeoHookeanMaterial> MakeNeoHookeanMaterial(double youngsModulus, double poissonRatio);

// Ψ(F) です。
[[nodiscard]] ContinuumResult<double> ComputeNeoHookeanEnergyDensity(const NeoHookeanMaterial& material, const math::DMat3& deformationGradient);

// 第 1 Piola–Kirchhoff 応力 P = ∂Ψ/∂F です。
[[nodiscard]] ContinuumResult<math::DMat3> ComputeNeoHookeanStress(const NeoHookeanMaterial& material, const math::DMat3& deformationGradient);

// 材料接線 Aijkl = ∂Pij/∂Fkl です。major symmetry（Aijkl = Aklij）を丸めも含めて厳密に持ち、minor symmetry は一般には持ちません。
[[nodiscard]] ContinuumResult<math::tensor::Tensor4<double>> ComputeNeoHookeanTangent(const NeoHookeanMaterial& material, const math::DMat3& deformationGradient);
}
