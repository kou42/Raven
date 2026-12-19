// Computational Science ロードマップ Phase 5（Continuum）CM01 のテストです（Raven_Continuum_CM00_Baseline.md §4、§8 CM01）。
// ビルド: Physics/Continuum/LinearElasticMaterial.cpp と ContinuumTypes.cpp をリンクします（Math/Tensor はヘッダーのみ）。
// 判定は Check で数えるため、assert が無効になる Release でも同じ検証が有効です。
#include "Raven/Physics/Continuum/LinearElasticMaterial.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseEigen.h"
#include "Raven/Math/Tensor/FourthOrderTensor.h"
#include "Raven/Math/Tensor/TensorAutoDiff.h"
#include "Raven/Math/Tensor/TensorNotation.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <random>
#include <type_traits>

// テストでは using namespace を使わず、名前空間エイリアスと別名宣言で修飾します（AGENTS.md 3 章）。
namespace Continuum = Raven::ph::continuum;
namespace MathTensor = Raven::math::tensor;
using MathDMat3 = Raven::math::DMat3;
using MathTensor4 = Raven::math::tensor::Tensor4<double>;

namespace
{
int g_FailureCount = 0;

void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

// 閾値（Baseline §8 CM01。開始時に固定し、実施中に緩めない）。
constexpr double FormulaTolerance = 1e-12;
constexpr double GradientTolerance = 1e-12;
constexpr double FiniteDifferenceStep = 1e-6;
constexpr double FiniteDifferenceTolerance = 1e-7;
// AD の Hessian は Baseline §8 にない追加の照合です。勾配と同じ相対 1e−12 で判定します。
constexpr double HessianTolerance = 1e-12;
// 固有値の解析値との照合（Baseline §8 にない追加の照合）。Jacobi 法の収束判定 1e−14 に対して余裕を持たせた相対 1e−12 です。
constexpr double EigenTolerance = 1e-12;

double Delta(std::size_t i, std::size_t j)
{
    return i == j ? 1.0 : 0.0;
}

double MaxAbs(const MathTensor4& value)
{
    double result = 0.0;
    for (const double entry : value.m_Values)
    {
        result = std::max(result, std::abs(entry));
    }
    return result;
}

double MaxAbs(const MathDMat3& value)
{
    double result = 0.0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            result = std::max(result, std::abs(value[i][j]));
        }
    }
    return result;
}

double MaxDifference(const MathDMat3& a, const MathDMat3& b)
{
    return MaxAbs(a - b);
}

// 固定 seed の対称ひずみです。値は ±1e−3 程度（微小ひずみ）。
MathDMat3 RandomSymmetricStrain(std::mt19937& random)
{
    std::uniform_real_distribution<double> distribution(-1e-3, 1e-3);
    MathDMat3 strain;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = i; j < 3; ++j)
        {
            strain[i][j] = distribution(random);
            strain[j][i] = strain[i][j];
        }
    }
    return strain;
}

// Baseline §4 の材料（E = 1、ν = 0.3）と、ν の範囲の両端に近い材料です。
struct MaterialCase
{
    const char* m_Name;
    double m_YoungsModulus;
    double m_PoissonRatio;
};

constexpr std::array<MaterialCase, 7> MaterialCases{{
    {"E=1 nu=0.3", 1.0, 0.3},
    {"E=1 nu=0", 1.0, 0.0},
    {"E=1 nu=-0.5", 1.0, -0.5},
    {"E=1 nu=-0.99", 1.0, -0.99},
    {"E=1 nu=0.49", 1.0, 0.49},
    {"E=1 nu=0.4999", 1.0, 0.4999},
    {"E=2e11 nu=0.3", 2e11, 0.3},
}};

// 9 成分の行列 G の対称部分を ε とする線形弾性エネルギー Ψ(sym(G)) です。Dual・HyperDual でも評価できるよう関数オブジェクトにしています。
// G についての勾配は σ(sym(G))、Hessian は minor symmetry を持つ C になります。
// 変位勾配 G = F − I を直接の変数にするのは、F = I + ε から ε = sym(F) − I を作ると 1 との桁落ち（相対 1e−16 / |ε|）が生じ、
// ν → 0.5 で λ / μ 倍に拡大されて参照値自体が閾値 1e−12 を超えたためです（初回実行で確認。Roadmap §9 に記録）。
struct LinearElasticEnergy
{
    double m_Lambda = 0.0;
    double m_Mu = 0.0;

    template<class TMatrix>
    auto operator()(const TMatrix& f) const
    {
        auto inner = f[0][0] * 0.0;
        auto trace = f[0][0] * 0.0;
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                const auto strain = (f[i][j] + f[j][i]) * 0.5;
                inner = inner + strain * strain;
            }
            trace = trace + f[i][i];
        }
        return inner * m_Mu + trace * trace * (0.5 * m_Lambda);
    }
};

// Lamé 定数の換算（Wikipedia の (E, ν) 行）を、手計算できる値と逆換算で確かめます。
void TestLameConversion()
{
    // E = 1、ν = 0.25: λ = 0.25 / (1.25 · 0.5) = 0.4、μ = 1 / 2.5 = 0.4。
    const auto quarter = Continuum::MakeLinearElasticMaterial(1.0, 0.25);
    Check(quarter.HasValue(), "lame: E=1 nu=0.25 accepted");
    if (quarter.HasValue())
    {
        Check(std::abs(quarter->m_Lambda - 0.4) <= 1e-15 && std::abs(quarter->m_Mu - 0.4) <= 1e-15, "lame: E=1 nu=0.25 -> lambda=mu=0.4");
    }
    // ν = 0 では λ = 0、μ = E / 2。
    const auto zero = Continuum::MakeLinearElasticMaterial(3.0, 0.0);
    Check(zero.HasValue() && zero->m_Lambda == 0.0 && zero->m_Mu == 1.5, "lame: nu=0 -> lambda=0, mu=E/2");
    // 逆換算 E = μ(3λ + 2μ) / (λ + μ)、ν = λ / (2(λ + μ)) は上の 2 式を λ、μ について解いたものです。
    for (const MaterialCase& item : MaterialCases)
    {
        const auto material = Continuum::MakeLinearElasticMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        Check(material.HasValue(), item.m_Name);
        if (material.HasValue() == false)
        {
            continue;
        }
        const double lambda = material->m_Lambda;
        const double mu = material->m_Mu;
        const double youngs = mu * (3.0 * lambda + 2.0 * mu) / (lambda + mu);
        const double poisson = lambda / (2.0 * (lambda + mu));
        Check(std::abs(youngs - item.m_YoungsModulus) <= 1e-9 * item.m_YoungsModulus, "lame: round trip E");
        Check(std::abs(poisson - item.m_PoissonRatio) <= 1e-9, "lame: round trip nu");
        Check(mu > 0.0, "lame: mu > 0");
    }
}

// C が Tensor Roadmap L185 の式と一致し、minor・major の対称性を厳密に持つことを確かめます。
void TestElasticityTensor()
{
    for (const MaterialCase& item : MaterialCases)
    {
        const auto material = Continuum::MakeLinearElasticMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        if (material.HasValue() == false)
        {
            Check(false, item.m_Name);
            continue;
        }
        const MathTensor4 tangent = Continuum::ComputeElasticityTensor(*material);
        MathTensor4 reference;
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                for (std::size_t k = 0; k < 3; ++k)
                {
                    for (std::size_t l = 0; l < 3; ++l)
                    {
                        reference(i, j, k, l) = material->m_Lambda * Delta(i, j) * Delta(k, l) + material->m_Mu * (Delta(i, k) * Delta(j, l) + Delta(i, l) * Delta(j, k));
                    }
                }
            }
        }
        double difference = 0.0;
        for (std::size_t index = 0; index < tangent.m_Values.size(); ++index)
        {
            difference = std::max(difference, std::abs(tangent.m_Values[index] - reference.m_Values[index]));
        }
        Check(difference <= FormulaTolerance * MaxAbs(reference), "tensor: C matches lambda d_ij d_kl + mu (d_ik d_jl + d_il d_jk)");
        // 対称性は成分の完全一致で判定します（Baseline §8「厳密に一致」）。
        bool isMinorSymmetric = true;
        bool isMajorSymmetric = true;
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                for (std::size_t k = 0; k < 3; ++k)
                {
                    for (std::size_t l = 0; l < 3; ++l)
                    {
                        const double value = tangent(i, j, k, l);
                        if (value != tangent(j, i, k, l) || value != tangent(i, j, l, k))
                        {
                            isMinorSymmetric = false;
                        }
                        if (value != tangent(k, l, i, j))
                        {
                            isMajorSymmetric = false;
                        }
                    }
                }
            }
        }
        Check(isMinorSymmetric, "tensor: minor symmetry (exact)");
        Check(isMajorSymmetric, "tensor: major symmetry (exact)");
        // 既存の判定関数でも同じ結論になることを確かめます。
        Check(MathTensor::HasMinorSymmetry(tangent) && MathTensor::HasMajorSymmetry(tangent), "tensor: existing symmetry checks agree");
    }
}

// σ、Ψ を AD の勾配・Hessian と、接線を中心差分と照合します。
void TestStressAgainstDerivatives()
{
    std::mt19937 random(20261219);
    for (const MaterialCase& item : MaterialCases)
    {
        const auto material = Continuum::MakeLinearElasticMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        if (material.HasValue() == false)
        {
            Check(false, item.m_Name);
            continue;
        }
        const LinearElasticEnergy energy{material->m_Lambda, material->m_Mu};
        const MathTensor4 tangent = Continuum::ComputeElasticityTensor(*material);
        for (int sample = 0; sample < 8; ++sample)
        {
            const MathDMat3 strain = RandomSymmetricStrain(random);
            const MathDMat3 stress = Continuum::ComputeStress(*material, strain);
            const double stressScale = MaxAbs(stress);

            // σ = ∂Ψ/∂G（G = ε）と Ψ の値。
            const MathDMat3 deformation = strain;
            const auto gradient = MathTensor::EnergyGradient(energy, deformation);
            Check(MaxDifference(gradient.m_Gradient, stress) <= GradientTolerance * stressScale, "derivative: stress == AD gradient of energy");
            const double density = Continuum::ComputeEnergyDensity(*material, strain);
            Check(std::abs(gradient.m_Value - density) <= GradientTolerance * std::abs(density), "derivative: energy density == AD energy value");

            // 対称な ε では Ψ = σ:ε / 2。
            double halfWork = 0.0;
            for (std::size_t i = 0; i < 3; ++i)
            {
                for (std::size_t j = 0; j < 3; ++j)
                {
                    halfWork += 0.5 * stress[i][j] * strain[i][j];
                }
            }
            Check(std::abs(halfWork - density) <= GradientTolerance * std::abs(density), "derivative: energy == sigma:eps / 2");

            // ∂²Ψ/∂G∂G = C（AD Hessian）。
            const MathTensor4 hessian = MathTensor::EnergyHessian(energy, deformation);
            double hessianDifference = 0.0;
            for (std::size_t index = 0; index < hessian.m_Values.size(); ++index)
            {
                hessianDifference = std::max(hessianDifference, std::abs(hessian.m_Values[index] - tangent.m_Values[index]));
            }
            Check(hessianDifference <= HessianTolerance * MaxAbs(tangent), "derivative: tangent == AD Hessian of energy");

            // 中心差分: ε に対称な摂動 h(E_kl + E_lk)/2 を与えると、minor symmetry により ∂σij = Cijkl h になります。
            double differenceMax = 0.0;
            for (std::size_t k = 0; k < 3; ++k)
            {
                for (std::size_t l = 0; l < 3; ++l)
                {
                    MathDMat3 perturbation;
                    perturbation[k][l] += 0.5 * FiniteDifferenceStep;
                    perturbation[l][k] += 0.5 * FiniteDifferenceStep;
                    const MathDMat3 plus = Continuum::ComputeStress(*material, strain + perturbation);
                    const MathDMat3 minus = Continuum::ComputeStress(*material, strain - perturbation);
                    for (std::size_t i = 0; i < 3; ++i)
                    {
                        for (std::size_t j = 0; j < 3; ++j)
                        {
                            const double estimate = (plus[i][j] - minus[i][j]) / (2.0 * FiniteDifferenceStep);
                            differenceMax = std::max(differenceMax, std::abs(estimate - tangent(i, j, k, l)));
                        }
                    }
                }
            }
            Check(differenceMax <= FiniteDifferenceTolerance * MaxAbs(tangent), "derivative: tangent == central difference of stress");
        }
    }
}

// 6×6 の D が既存の ToVoigtStiffness(C) と一致し、σ_voigt = D · ε_voigt（工学せん断ひずみ）になることを確かめます。
void TestVoigtStiffness()
{
    std::mt19937 random(5);
    for (const MaterialCase& item : MaterialCases)
    {
        const auto material = Continuum::MakeLinearElasticMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        if (material.HasValue() == false)
        {
            Check(false, item.m_Name);
            continue;
        }
        const auto voigt = Continuum::ComputeVoigtStiffness(*material);
        const auto reference = MathTensor::ToVoigtStiffness(Continuum::ComputeElasticityTensor(*material));
        Check(reference.has_value(), "voigt: ToVoigtStiffness accepts C");
        if (reference.has_value() == false)
        {
            continue;
        }
        double scale = 0.0;
        double difference = 0.0;
        for (std::size_t i = 0; i < 6; ++i)
        {
            for (std::size_t j = 0; j < 6; ++j)
            {
                scale = std::max(scale, std::abs((*reference)[i][j]));
                difference = std::max(difference, std::abs(voigt[i][j] - (*reference)[i][j]));
            }
        }
        Check(difference <= FormulaTolerance * scale, "voigt: D == ToVoigtStiffness(C)");

        const MathDMat3 strain = RandomSymmetricStrain(random);
        const auto strainVoigt = MathTensor::ToVoigtStrain(strain);
        const auto stressVoigt = MathTensor::ToVoigtStress(Continuum::ComputeStress(*material, strain));
        Check(strainVoigt.has_value() && stressVoigt.has_value(), "voigt: notation accepts symmetric strain and stress");
        if (strainVoigt.has_value() == false || stressVoigt.has_value() == false)
        {
            continue;
        }
        double productDifference = 0.0;
        double stressScale = 0.0;
        for (std::size_t i = 0; i < 6; ++i)
        {
            double product = 0.0;
            for (std::size_t j = 0; j < 6; ++j)
            {
                product += voigt[i][j] * (*strainVoigt)[j];
            }
            productDifference = std::max(productDifference, std::abs(product - (*stressVoigt)[i]));
            stressScale = std::max(stressScale, std::abs((*stressVoigt)[i]));
        }
        Check(productDifference <= GradientTolerance * stressScale, "voigt: D * eps_voigt == sigma_voigt");
    }
}

// C の正定値性: 受理した全材料で Mandel 表記の 6×6 の固有値が正で、解析値 3λ + 2μ（1 個）と 2μ（5 個）に一致することを確かめます。
// C = (3λ + 2μ)·(I⊗I / 3) + 2μ·(I_sym − I⊗I / 3) と書き直せ、2 つの射影は互いに直交し、階数は 1 と 5 です。
void TestPositiveDefiniteness()
{
    for (const MaterialCase& item : MaterialCases)
    {
        const auto material = Continuum::MakeLinearElasticMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        if (material.HasValue() == false)
        {
            Check(false, item.m_Name);
            continue;
        }
        const auto mandel = MathTensor::ToMandelStiffness(Continuum::ComputeElasticityTensor(*material));
        Check(mandel.has_value(), "definite: ToMandelStiffness accepts C");
        if (mandel.has_value() == false)
        {
            continue;
        }
        const auto eigen = Raven::math::JacobiEigenvalue(*mandel, 1e-14);
        Check(eigen.has_value() && eigen->m_Converged, "definite: Jacobi converged");
        if (eigen.has_value() == false)
        {
            continue;
        }
        const double bulk = 3.0 * material->m_Lambda + 2.0 * material->m_Mu;
        const double shear = 2.0 * material->m_Mu;
        std::array<double, 6> expected{shear, shear, shear, shear, shear, bulk};
        std::sort(expected.begin(), expected.end());
        const double scale = std::max(bulk, shear);
        bool isMatched = true;
        for (std::size_t k = 0; k < 6; ++k)
        {
            if (std::abs(eigen->m_Values[k] - expected[k]) > EigenTolerance * scale)
            {
                isMatched = false;
            }
        }
        Check(isMatched, "definite: eigenvalues == {3 lambda + 2 mu, 2 mu x5}");
        Check(eigen->m_Values[0] > 0.0, "definite: all eigenvalues positive");
    }
}

// 受理条件の外側は InvalidMaterial で失敗し、値を返さないことを確かめます。
void TestInvalidMaterials()
{
    const double infinity = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    struct InvalidCase
    {
        const char* m_Name;
        double m_YoungsModulus;
        double m_PoissonRatio;
    };
    const std::array<InvalidCase, 10> cases{{
        {"invalid: E = 0", 0.0, 0.3},
        {"invalid: E < 0", -1.0, 0.3},
        {"invalid: nu = 0.5", 1.0, 0.5},
        {"invalid: nu > 0.5", 1.0, 0.6},
        {"invalid: nu = -1", 1.0, -1.0},
        {"invalid: nu < -1", 1.0, -1.5},
        {"invalid: E = NaN", nan, 0.3},
        {"invalid: nu = NaN", 1.0, nan},
        {"invalid: E = inf", infinity, 0.3},
        // 有限な入力でも λ が溢れる場合（λ = Eν / ((1 + ν)(1 − 2ν)) で E が最大値に近く、1 − 2ν が小さい）。
        {"invalid: lambda overflows", std::numeric_limits<double>::max(), 0.49},
    }};
    for (const InvalidCase& item : cases)
    {
        const auto material = Continuum::MakeLinearElasticMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        Check(material.HasValue() == false, item.m_Name);
        if (material.HasValue() == false)
        {
            Check(material.GetError().m_Status == Continuum::ContinuumStatus::InvalidMaterial, item.m_Name);
            Check(material.GetError().m_Element == Continuum::ContinuumError::NoElement, item.m_Name);
        }
    }
    Check(Continuum::GetContinuumStatusName(Continuum::ContinuumStatus::InvalidMaterial) == "InvalidMaterial", "invalid: status name");
}
}

int main()
{
    TestLameConversion();
    TestElasticityTensor();
    TestStressAgainstDerivatives();
    TestVoigtStiffness();
    TestPositiveDefiniteness();
    TestInvalidMaterials();
    if (g_FailureCount != 0)
    {
        std::printf("ContinuumMaterialTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("ContinuumMaterialTests: all passed\n");
    return 0;
}
