// Continuum Advanced Candidates CA03 のテストです（Raven_Continuum_CA00_Baseline.md CA03）。
// ビルド: Physics/Continuum/NeoHookeanMaterial.cpp、LinearElasticMaterial.cpp、ContinuumTypes.cpp をリンクします（Math/Tensor はヘッダーのみ）。
// 判定は Check で数えるため、assert が無効になる Release でも同じ検証が有効です。
#include "Raven/Physics/Continuum/NeoHookeanMaterial.h"
#include "Raven/Physics/Continuum/LinearElasticMaterial.h"
#include "Raven/Math/AutomaticDifferentiation/Dual.h"
#include "Raven/Math/AutomaticDifferentiation/HyperDual.h"
#include "Raven/Math/Tensor/TensorAutoDiff.h"
#include "Raven/Math/Tensor/TensorInvariants.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <random>
#include <vector>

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

// 閾値（CA00 Baseline の CA03 の判定。開始時に固定し、実施中に緩めない）。
constexpr double GradientTolerance = 1e-12;
constexpr double HessianTolerance = 1e-12;
constexpr double RotationTolerance = 1e-12;
constexpr double LinearLimitStrain = 1e-6;
constexpr double LinearLimitTolerance = 1e-5;
// 中心差分は Baseline の CA03 にない追加の照合です。CM01 と同じ刻み 1e−6、相対 1e−7 で判定します。
constexpr double FiniteDifferenceStep = 1e-6;
constexpr double FiniteDifferenceTolerance = 1e-7;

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

double MaxDifference(const MathTensor4& a, const MathTensor4& b)
{
    double result = 0.0;
    for (std::size_t index = 0; index < a.m_Values.size(); ++index)
    {
        result = std::max(result, std::abs(a.m_Values[index] - b.m_Values[index]));
    }
    return result;
}

struct MaterialCase
{
    const char* m_Name;
    double m_YoungsModulus;
    double m_PoissonRatio;
};

constexpr std::array<MaterialCase, 6> MaterialCases{{
    {"E=1 nu=0.3", 1.0, 0.3},
    {"E=1 nu=0", 1.0, 0.0},
    {"E=1 nu=-0.5", 1.0, -0.5},
    {"E=1 nu=0.49", 1.0, 0.49},
    {"E=1 nu=0.4999", 1.0, 0.4999},
    {"E=2e11 nu=0.3", 2e11, 0.3},
}};

// AD 用のエネルギー Ψ(F) です。Dual・HyperDual の行列でも評価できるよう関数オブジェクトにしています。
// F を直接の変数にするため、CM01 の F = I + ε の桁落ち（Roadmap §9）は生じません。
struct NeoHookeanEnergy
{
    double m_Lambda = 0.0;
    double m_Mu = 0.0;

    template<class TMatrix>
    auto operator()(const TMatrix& f) const
    {
        const auto logJ = Raven::math::Log(MathTensor::ThirdInvariant(f));
        auto inner = f[0][0] * 0.0;
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                inner = inner + f[i][j] * f[i][j];
            }
        }
        return (inner - 3.0) * (0.5 * m_Mu) - logJ * m_Mu + logJ * logJ * (0.5 * m_Lambda);
    }
};

// Rodrigues の式による回転行列です（axis は正規化して使います）。
MathDMat3 Rotation(double ax, double ay, double az, double angle)
{
    const double length = std::sqrt(ax * ax + ay * ay + az * az);
    const std::array<double, 3> k{ax / length, ay / length, az / length};
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    MathDMat3 cross;
    cross[0][1] = -k[2];
    cross[0][2] = k[1];
    cross[1][0] = k[2];
    cross[1][2] = -k[0];
    cross[2][0] = -k[1];
    cross[2][1] = k[0];
    MathDMat3 result;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            result[i][j] = c * Delta(i, j) + s * cross[i][j] + (1.0 - c) * k[i] * k[j];
        }
    }
    return result;
}

double Determinant(const MathDMat3& f)
{
    return f[0][0] * (f[1][1] * f[2][2] - f[1][2] * f[2][1]) - f[0][1] * (f[1][0] * f[2][2] - f[1][2] * f[2][0]) + f[0][2] * (f[1][0] * f[2][1] - f[1][1] * f[2][0]);
}

// 有限変形の F です。ランダム（I + 0.4 の摂動、J ≥ 0.2 のものだけ）と、回転を含む大きな伸縮・強い圧縮の固定例です。
std::vector<MathDMat3> MakeDeformations()
{
    std::vector<MathDMat3> result;
    std::mt19937 random(20261220);
    std::uniform_real_distribution<double> distribution(-0.4, 0.4);
    while (result.size() < 12)
    {
        MathDMat3 f = MathDMat3::Identity();
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                f[i][j] += distribution(random);
            }
        }
        if (Determinant(f) >= 0.2)
        {
            result.push_back(f);
        }
    }
    MathDMat3 stretch;
    stretch[0][0] = 2.0;
    stretch[1][1] = 0.5;
    stretch[2][2] = 1.5;
    result.push_back(Rotation(1.0, 2.0, 3.0, 0.7) * stretch);
    MathDMat3 compression;
    compression[0][0] = 0.3;
    compression[1][1] = 0.4;
    compression[2][2] = 0.5;
    result.push_back(compression * Rotation(-1.0, 0.5, 2.0, 2.5));
    return result;
}

// F = I で P = 0、Ψ = 0、接線が CM01 の C と一致することを確かめます（式の上では厳密に一致するため == で比べます）。
void TestReferenceConfiguration()
{
    for (const MaterialCase& item : MaterialCases)
    {
        const auto material = Continuum::MakeNeoHookeanMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        const auto linear = Continuum::MakeLinearElasticMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        Check(material.HasValue() && linear.HasValue(), item.m_Name);
        if (material.HasValue() == false || linear.HasValue() == false)
        {
            continue;
        }
        Check(material->m_Lambda == linear->m_Lambda && material->m_Mu == linear->m_Mu, "reference: same Lame constants as CM01");
        const MathDMat3 identity = MathDMat3::Identity();
        const auto energy = Continuum::ComputeNeoHookeanEnergyDensity(*material, identity);
        const auto stress = Continuum::ComputeNeoHookeanStress(*material, identity);
        const auto tangent = Continuum::ComputeNeoHookeanTangent(*material, identity);
        Check(energy.HasValue() && *energy == 0.0, "reference: energy(I) == 0");
        Check(stress.HasValue() && MaxAbs(*stress) == 0.0, "reference: P(I) == 0");
        Check(tangent.HasValue() && MaxDifference(*tangent, Continuum::ComputeElasticityTensor(*linear)) == 0.0, "reference: tangent(I) == linear C");
    }
}

// P と接線を AD の勾配・Hessian と中心差分に照合し、接線の major symmetry を確かめます。
void TestDerivatives()
{
    const std::vector<MathDMat3> deformations = MakeDeformations();
    double maxGradient = 0.0;
    double maxHessian = 0.0;
    double maxStressDifference = 0.0;
    double maxTangentDifference = 0.0;
    for (const MaterialCase& item : MaterialCases)
    {
        const auto material = Continuum::MakeNeoHookeanMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        if (material.HasValue() == false)
        {
            Check(false, item.m_Name);
            continue;
        }
        const NeoHookeanEnergy energyFunction{material->m_Lambda, material->m_Mu};
        for (const MathDMat3& f : deformations)
        {
            const auto energy = Continuum::ComputeNeoHookeanEnergyDensity(*material, f);
            const auto stress = Continuum::ComputeNeoHookeanStress(*material, f);
            const auto tangent = Continuum::ComputeNeoHookeanTangent(*material, f);
            Check(energy.HasValue() && stress.HasValue() && tangent.HasValue(), "derivative: J > 0 accepted");
            if (energy.HasValue() == false || stress.HasValue() == false || tangent.HasValue() == false)
            {
                continue;
            }
            const double stressScale = MaxAbs(*stress);
            const double tangentScale = MaxAbs(*tangent);
            const auto gradient = MathTensor::EnergyGradient(energyFunction, f);
            const double gradientError = MaxAbs(gradient.m_Gradient - *stress) / stressScale;
            maxGradient = std::max(maxGradient, gradientError);
            Check(gradientError <= GradientTolerance, "derivative: P == AD gradient");
            Check(std::abs(gradient.m_Value - *energy) <= GradientTolerance * std::max(std::abs(*energy), 1e-300), "derivative: energy == AD value");
            const double hessianError = MaxDifference(MathTensor::EnergyHessian(energyFunction, f), *tangent) / tangentScale;
            maxHessian = std::max(maxHessian, hessianError);
            Check(hessianError <= HessianTolerance, "derivative: tangent == AD Hessian");
            // 中心差分: Ψ → P と P → 接線。
            double stressDifference = 0.0;
            double tangentDifference = 0.0;
            for (std::size_t k = 0; k < 3; ++k)
            {
                for (std::size_t l = 0; l < 3; ++l)
                {
                    MathDMat3 plus = f;
                    MathDMat3 minus = f;
                    plus[k][l] += FiniteDifferenceStep;
                    minus[k][l] -= FiniteDifferenceStep;
                    const auto energyPlus = Continuum::ComputeNeoHookeanEnergyDensity(*material, plus);
                    const auto energyMinus = Continuum::ComputeNeoHookeanEnergyDensity(*material, minus);
                    const auto stressPlus = Continuum::ComputeNeoHookeanStress(*material, plus);
                    const auto stressMinus = Continuum::ComputeNeoHookeanStress(*material, minus);
                    if (energyPlus.HasValue() == false || energyMinus.HasValue() == false || stressPlus.HasValue() == false || stressMinus.HasValue() == false)
                    {
                        Check(false, "derivative: perturbed F accepted");
                        continue;
                    }
                    const double estimate = (*energyPlus - *energyMinus) / (2.0 * FiniteDifferenceStep);
                    stressDifference = std::max(stressDifference, std::abs(estimate - (*stress)[k][l]));
                    for (std::size_t i = 0; i < 3; ++i)
                    {
                        for (std::size_t j = 0; j < 3; ++j)
                        {
                            const double slope = ((*stressPlus)[i][j] - (*stressMinus)[i][j]) / (2.0 * FiniteDifferenceStep);
                            tangentDifference = std::max(tangentDifference, std::abs(slope - (*tangent)(i, j, k, l)));
                        }
                    }
                }
            }
            maxStressDifference = std::max(maxStressDifference, stressDifference / stressScale);
            maxTangentDifference = std::max(maxTangentDifference, tangentDifference / tangentScale);
            Check(stressDifference <= FiniteDifferenceTolerance * stressScale, "derivative: P == central difference of energy");
            Check(tangentDifference <= FiniteDifferenceTolerance * tangentScale, "derivative: tangent == central difference of P");
            // major symmetry（式の上で同じ積の順序違いのため厳密に一致します）。
            bool isMajorSymmetric = true;
            for (std::size_t i = 0; i < 3; ++i)
            {
                for (std::size_t j = 0; j < 3; ++j)
                {
                    for (std::size_t k = 0; k < 3; ++k)
                    {
                        for (std::size_t l = 0; l < 3; ++l)
                        {
                            isMajorSymmetric = isMajorSymmetric && (*tangent)(i, j, k, l) == (*tangent)(k, l, i, j);
                        }
                    }
                }
            }
            Check(isMajorSymmetric, "derivative: tangent major symmetry (exact)");
        }
    }
    std::printf("derivatives: %zu materials x %zu F, max relative error | AD gradient %.3e, AD Hessian %.3e, FD stress %.3e, FD tangent %.3e\n",
        MaterialCases.size(), deformations.size(), maxGradient, maxHessian, maxStressDifference, maxTangentDifference);
}

// 客観性: 有限回転 R に対して Ψ(RF) = Ψ(F)、P(RF) = R P(F) です。
void TestObjectivity()
{
    const std::vector<MathDMat3> deformations = MakeDeformations();
    const std::array<MathDMat3, 3> rotations{Rotation(1.0, 0.0, 0.0, 1.2), Rotation(0.3, -0.7, 0.2, 2.9), Rotation(-1.0, 1.0, 1.0, 0.4)};
    double maxStress = 0.0;
    double maxEnergy = 0.0;
    for (const MaterialCase& item : MaterialCases)
    {
        const auto material = Continuum::MakeNeoHookeanMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        if (material.HasValue() == false)
        {
            Check(false, item.m_Name);
            continue;
        }
        for (const MathDMat3& f : deformations)
        {
            const auto energy = Continuum::ComputeNeoHookeanEnergyDensity(*material, f);
            const auto stress = Continuum::ComputeNeoHookeanStress(*material, f);
            for (const MathDMat3& rotation : rotations)
            {
                const auto rotatedEnergy = Continuum::ComputeNeoHookeanEnergyDensity(*material, rotation * f);
                const auto rotatedStress = Continuum::ComputeNeoHookeanStress(*material, rotation * f);
                if (energy.HasValue() == false || stress.HasValue() == false || rotatedEnergy.HasValue() == false || rotatedStress.HasValue() == false)
                {
                    Check(false, "objectivity: accepted");
                    continue;
                }
                const double stressError = MaxAbs(*rotatedStress - rotation * *stress) / MaxAbs(*stress);
                const double energyError = std::abs(*rotatedEnergy - *energy) / std::abs(*energy);
                maxStress = std::max(maxStress, stressError);
                maxEnergy = std::max(maxEnergy, energyError);
                Check(stressError <= RotationTolerance, "objectivity: P(RF) == R P(F)");
                Check(energyError <= RotationTolerance, "objectivity: energy(RF) == energy(F)");
            }
        }
    }
    std::printf("objectivity: max relative error | P %.3e, energy %.3e\n", maxStress, maxEnergy);
}

// 微小変形の極限: F = I + ε（max|ε| = 1e−6）で P と CM01 の線形応力 σ(sym ε) の差が相対 1e−5 以下です。
void TestLinearLimit()
{
    std::mt19937 random(7);
    std::uniform_real_distribution<double> distribution(-LinearLimitStrain, LinearLimitStrain);
    for (const MaterialCase& item : MaterialCases)
    {
        const auto material = Continuum::MakeNeoHookeanMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        const auto linear = Continuum::MakeLinearElasticMaterial(item.m_YoungsModulus, item.m_PoissonRatio);
        if (material.HasValue() == false || linear.HasValue() == false)
        {
            Check(false, item.m_Name);
            continue;
        }
        double maxError = 0.0;
        for (int sample = 0; sample < 8; ++sample)
        {
            MathDMat3 gradient;
            for (std::size_t i = 0; i < 3; ++i)
            {
                for (std::size_t j = 0; j < 3; ++j)
                {
                    gradient[i][j] = distribution(random);
                }
            }
            const MathDMat3 strain = (gradient + gradient.Transposed()) * 0.5;
            const auto stress = Continuum::ComputeNeoHookeanStress(*material, MathDMat3::Identity() + gradient);
            if (stress.HasValue() == false)
            {
                Check(false, "linear limit: accepted");
                continue;
            }
            const MathDMat3 linearStress = Continuum::ComputeStress(*linear, strain);
            maxError = std::max(maxError, MaxAbs(*stress - linearStress) / MaxAbs(linearStress));
        }
        std::printf("linear limit %s: max relative difference %.3e\n", item.m_Name, maxError);
        Check(maxError <= LinearLimitTolerance, "linear limit: P ~ linear sigma");
    }
}

// J ≤ 0、非有限、桁あふれの失敗契約です。
void TestFailures()
{
    const auto material = Continuum::MakeNeoHookeanMaterial(1.0, 0.3);
    Check(material.HasValue(), "failure: material");
    if (material.HasValue() == false)
    {
        return;
    }
    const auto expectAll = [&](const MathDMat3& f, Continuum::ContinuumStatus status, const char* name)
    {
        const auto energy = Continuum::ComputeNeoHookeanEnergyDensity(*material, f);
        const auto stress = Continuum::ComputeNeoHookeanStress(*material, f);
        const auto tangent = Continuum::ComputeNeoHookeanTangent(*material, f);
        const bool isFailed = energy.HasValue() == false && stress.HasValue() == false && tangent.HasValue() == false;
        Check(isFailed, name);
        if (isFailed)
        {
            Check(energy.GetError().m_Status == status && stress.GetError().m_Status == status && tangent.GetError().m_Status == status, name);
            Check(energy.GetError().m_Element == Continuum::ContinuumError::NoElement, name);
        }
    };
    MathDMat3 reflection = MathDMat3::Identity();
    reflection[0][0] = -1.0;
    expectAll(reflection, Continuum::ContinuumStatus::InvertedElement, "failure: reflection J = -1");
    expectAll(MathDMat3{}, Continuum::ContinuumStatus::InvertedElement, "failure: zero F (J = 0)");
    MathDMat3 flat = MathDMat3::Identity();
    flat[2][2] = 0.0;
    expectAll(flat, Continuum::ContinuumStatus::InvertedElement, "failure: rank-deficient F (J = 0)");
    expectAll(Rotation(1.0, 1.0, 0.0, 0.5) * reflection, Continuum::ContinuumStatus::InvertedElement, "failure: rotated reflection");
    MathDMat3 nan = MathDMat3::Identity();
    nan[1][2] = std::numeric_limits<double>::quiet_NaN();
    expectAll(nan, Continuum::ContinuumStatus::NonFiniteInput, "failure: NaN");
    MathDMat3 infinite = MathDMat3::Identity();
    infinite[0][0] = std::numeric_limits<double>::infinity();
    expectAll(infinite, Continuum::ContinuumStatus::NonFiniteInput, "failure: inf");
    // J = 1e100 は有限ですが、余因子 F00 F11 = 1e400 が溢れます。
    MathDMat3 overflow;
    overflow[0][0] = 1e200;
    overflow[1][1] = 1e200;
    overflow[2][2] = 1e-300;
    expectAll(overflow, Continuum::ContinuumStatus::DegenerateElement, "failure: cofactor overflow");
    // J = 1 で F⁻ᵀ も有限ですが、F:F = 1e400 が溢れるため Ψ だけが失敗します。
    MathDMat3 large;
    large[0][0] = 1e200;
    large[1][1] = 1e-100;
    large[2][2] = 1e-100;
    const auto largeEnergy = Continuum::ComputeNeoHookeanEnergyDensity(*material, large);
    Check(largeEnergy.HasValue() == false && largeEnergy.GetError().m_Status == Continuum::ContinuumStatus::DegenerateElement, "failure: energy overflow");
    Check(Continuum::ComputeNeoHookeanStress(*material, large).HasValue(), "failure: stress finite for large F");
    // 材料定数は MakeLinearElasticMaterial と同じ受理条件です。
    const auto invalid = Continuum::MakeNeoHookeanMaterial(1.0, 0.5);
    Check(invalid.HasValue() == false && invalid.GetError().m_Status == Continuum::ContinuumStatus::InvalidMaterial, "failure: nu = 0.5 rejected");
    const auto negative = Continuum::MakeNeoHookeanMaterial(-1.0, 0.3);
    Check(negative.HasValue() == false && negative.GetError().m_Status == Continuum::ContinuumStatus::InvalidMaterial, "failure: E < 0 rejected");
}
}

int main()
{
    TestReferenceConfiguration();
    TestDerivatives();
    TestObjectivity();
    TestLinearLimit();
    TestFailures();
    if (g_FailureCount != 0)
    {
        std::printf("ContinuumNeoHookeanTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("ContinuumNeoHookeanTests: all passed\n");
    return 0;
}
