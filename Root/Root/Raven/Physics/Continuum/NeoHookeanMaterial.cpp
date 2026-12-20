#include "Raven/Physics/Continuum/NeoHookeanMaterial.h"
#include "Raven/Physics/Continuum/LinearElasticMaterial.h"
#include <cmath>
#include <cstddef>

namespace Raven::ph::continuum
{
namespace
{
double KroneckerDelta(std::size_t i, std::size_t j)
{
    return i == j ? 1.0 : 0.0;
}

bool IsFinite(const math::DMat3& value)
{
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            if (std::isfinite(value[i][j]) == false)
            {
                return false;
            }
        }
    }
    return true;
}

// J、ln J、F⁻ᵀ をまとめて求めます。失敗の判定はヘッダーの規約どおりです。
struct Kinematics
{
    double m_LogJ = 0.0;
    math::DMat3 m_InverseTransposed;
};

ContinuumResult<Kinematics> ComputeKinematics(const math::DMat3& f)
{
    if (IsFinite(f) == false)
    {
        return MakeContinuumError(ContinuumStatus::NonFiniteInput);
    }
    // 余因子行列 cof(F)（F⁻ᵀ = cof(F) / J）。J は第 1 行の余因子展開で cof と同じ値から作ります。
    math::DMat3 cofactor;
    cofactor[0][0] = f[1][1] * f[2][2] - f[1][2] * f[2][1];
    cofactor[0][1] = f[1][2] * f[2][0] - f[1][0] * f[2][2];
    cofactor[0][2] = f[1][0] * f[2][1] - f[1][1] * f[2][0];
    cofactor[1][0] = f[0][2] * f[2][1] - f[0][1] * f[2][2];
    cofactor[1][1] = f[0][0] * f[2][2] - f[0][2] * f[2][0];
    cofactor[1][2] = f[0][1] * f[2][0] - f[0][0] * f[2][1];
    cofactor[2][0] = f[0][1] * f[1][2] - f[0][2] * f[1][1];
    cofactor[2][1] = f[0][2] * f[1][0] - f[0][0] * f[1][2];
    cofactor[2][2] = f[0][0] * f[1][1] - f[0][1] * f[1][0];
    const double determinant = f[0][0] * cofactor[0][0] + f[0][1] * cofactor[0][1] + f[0][2] * cofactor[0][2];
    if (std::isfinite(determinant) == false || IsFinite(cofactor) == false)
    {
        return MakeContinuumError(ContinuumStatus::DegenerateElement);
    }
    if (determinant <= 0.0)
    {
        return MakeContinuumError(ContinuumStatus::InvertedElement);
    }
    Kinematics result;
    result.m_LogJ = std::log(determinant);
    result.m_InverseTransposed = cofactor * (1.0 / determinant);
    if (std::isfinite(result.m_LogJ) == false || IsFinite(result.m_InverseTransposed) == false)
    {
        return MakeContinuumError(ContinuumStatus::DegenerateElement);
    }
    return result;
}
}

ContinuumResult<NeoHookeanMaterial> MakeNeoHookeanMaterial(double youngsModulus, double poissonRatio)
{
    const auto linear = MakeLinearElasticMaterial(youngsModulus, poissonRatio);
    if (linear.HasValue() == false)
    {
        return ContinuumFailure{linear.GetError()};
    }
    return NeoHookeanMaterial{linear->m_Lambda, linear->m_Mu};
}

ContinuumResult<double> ComputeNeoHookeanEnergyDensity(const NeoHookeanMaterial& material, const math::DMat3& deformationGradient)
{
    const auto kinematics = ComputeKinematics(deformationGradient);
    if (kinematics.HasValue() == false)
    {
        return ContinuumFailure{kinematics.GetError()};
    }
    double firstInvariant = 0.0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            firstInvariant += deformationGradient[i][j] * deformationGradient[i][j];
        }
    }
    const double logJ = kinematics->m_LogJ;
    const double energy = 0.5 * material.m_Mu * (firstInvariant - 3.0) - material.m_Mu * logJ + 0.5 * material.m_Lambda * logJ * logJ;
    if (std::isfinite(energy) == false)
    {
        return MakeContinuumError(ContinuumStatus::DegenerateElement);
    }
    return energy;
}

ContinuumResult<math::DMat3> ComputeNeoHookeanStress(const NeoHookeanMaterial& material, const math::DMat3& deformationGradient)
{
    const auto kinematics = ComputeKinematics(deformationGradient);
    if (kinematics.HasValue() == false)
    {
        return ContinuumFailure{kinematics.GetError()};
    }
    const math::DMat3& inverseTransposed = kinematics->m_InverseTransposed;
    const math::DMat3 stress = (deformationGradient - inverseTransposed) * material.m_Mu + inverseTransposed * (material.m_Lambda * kinematics->m_LogJ);
    if (IsFinite(stress) == false)
    {
        return MakeContinuumError(ContinuumStatus::DegenerateElement);
    }
    return stress;
}

ContinuumResult<math::tensor::Tensor4<double>> ComputeNeoHookeanTangent(const NeoHookeanMaterial& material, const math::DMat3& deformationGradient)
{
    const auto kinematics = ComputeKinematics(deformationGradient);
    if (kinematics.HasValue() == false)
    {
        return ContinuumFailure{kinematics.GetError()};
    }
    // F⁻¹jk = F⁻ᵀkj です。
    const math::DMat3& inverseTransposed = kinematics->m_InverseTransposed;
    const double cross = material.m_Mu - material.m_Lambda * kinematics->m_LogJ;
    math::tensor::Tensor4<double> result;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            for (std::size_t k = 0; k < 3; ++k)
            {
                for (std::size_t l = 0; l < 3; ++l)
                {
                    // F⁻ᵀ 同士の積を先に作り、係数を後から掛けます。(ij) と (kl) を入れ替えても同じ丸めになり、
                    // major symmetry が厳密に成り立ちます（係数を先に掛けると積の順序が変わり、最下位桁で一致しません）。
                    const double value = material.m_Mu * KroneckerDelta(i, k) * KroneckerDelta(j, l)
                        + cross * (inverseTransposed[k][j] * inverseTransposed[i][l])
                        + material.m_Lambda * (inverseTransposed[i][j] * inverseTransposed[k][l]);
                    if (std::isfinite(value) == false)
                    {
                        return MakeContinuumError(ContinuumStatus::DegenerateElement);
                    }
                    result(i, j, k, l) = value;
                }
            }
        }
    }
    return result;
}
}
