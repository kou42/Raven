#pragma once
#include "Raven/Physics/Continuum/ContinuumTypes.h"
#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Tensor/Tensor.h"

// Computational Science ロードマップ Phase 5（Continuum）CM01: 等方線形弾性の構成則です（Raven_Continuum_CM00_Baseline.md §4）。
//
// 責務: 微小ひずみ ε から応力 σ、エネルギー密度 Ψ、材料接線 C を返すことだけを担います。形状関数・要素・全体組立・境界条件は
// 別の層（CM02〜CM03）で扱い、この層はそれらを知りません（Master L105 の分離）。
//
// 規約:
// - 単位は呼出側で一貫させます（E と σ は同じ単位。ひずみは無次元）。
// - ε は対称な微小ひずみテンソル（3×3）を前提とします。非対称な入力は検査せず、式どおりに計算します。
//   要素側で sym(∇u) を作って渡すのが呼出側の責務です。
// - 6 成分表記は Math/Tensor（TensorNotation.h）と同じ順序 xx, yy, zz, yz, xz, xy で、ひずみは工学せん断ひずみ
//   （テンソル成分の 2 倍）です。ComputeVoigtStiffness はこの表記で σ_voigt = D · ε_voigt となる 6×6 の D を返します。
// - 線形弾性は回転不変ではなく、剛体回転でも 0 でない応力が生じるため、小さな変形にだけ使います
//   （Sifakis & Barbič 2012 §3.2）。
namespace Raven::ph::continuum
{
// Lamé 定数 λ、μ で表した等方線形弾性材料です。MakeLinearElasticMaterial で作ると受理条件を満たします。
struct LinearElasticMaterial
{
    double m_Lambda = 0.0;
    double m_Mu = 0.0;
};

// ヤング率 E と Poisson 比 ν から作ります。λ = Eν / ((1 + ν)(1 − 2ν))、μ = E / (2(1 + ν))。
// 失敗: E・ν が非有限、E <= 0、ν <= −1、ν >= 0.5、または換算した λ・μ が有限でない場合は InvalidMaterial（m_Element は NoElement）。
// ν = 0.5 は λ の分母が 0 になる非圧縮の極限で、この線形モデルでは表せないため受理しません。
[[nodiscard]] ContinuumResult<LinearElasticMaterial> MakeLinearElasticMaterial(double youngsModulus, double poissonRatio);

// σ = 2μ ε + λ tr(ε) I です。
[[nodiscard]] math::DMat3 ComputeStress(const LinearElasticMaterial& material, const math::DMat3& strain);

// Ψ = μ ε:ε + (λ / 2) tr²(ε) です（Sifakis & Barbič 2012 式 3.2）。対称な ε では Ψ = σ:ε / 2 と一致します。
[[nodiscard]] double ComputeEnergyDensity(const LinearElasticMaterial& material, const math::DMat3& strain);

// 材料接線 Cijkl = λ δij δkl + μ (δik δjl + δil δjk) です。minor・major の対称性を厳密に持ちます。
[[nodiscard]] math::tensor::Tensor4<double> ComputeElasticityTensor(const LinearElasticMaterial& material);

// 6 成分表記の D（6×6）です。上の Cijkl を TensorNotation.h の Voigt 表記にしたものと同じ値です。
[[nodiscard]] math::DenseMatrix<double, 6> ComputeVoigtStiffness(const LinearElasticMaterial& material);
}
