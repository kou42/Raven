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
}

ContinuumResult<LinearElasticMaterial> MakeLinearElasticMaterial(double youngsModulus, double poissonRatio)
{
    // 比較だけでは NaN を弾けないため、先に有限性を確かめます。
    if (std::isfinite(youngsModulus) == false || std::isfinite(poissonRatio) == false)
    {
        return MakeContinuumError(ContinuumStatus::InvalidMaterial);
    }
    // E > 0 と ν > −1 から μ > 0、ν < 0.5 から λ の分母 (1 + ν)(1 − 2ν) > 0 になります。
    if (youngsModulus <= 0.0 || poissonRatio <= -1.0 || poissonRatio >= 0.5)
    {
        return MakeContinuumError(ContinuumStatus::InvalidMaterial);
    }
    LinearElasticMaterial material;
    material.m_Lambda = youngsModulus * poissonRatio / ((1.0 + poissonRatio) * (1.0 - 2.0 * poissonRatio));
    material.m_Mu = youngsModulus / (2.0 * (1.0 + poissonRatio));
    // ν が 0.5 に極めて近い、または E が極端に大きいと λ が溢れるため、換算後の値も検査します。
    if (std::isfinite(material.m_Lambda) == false || std::isfinite(material.m_Mu) == false || material.m_Mu <= 0.0)
    {
        return MakeContinuumError(ContinuumStatus::InvalidMaterial);
    }
    return material;
}

math::DMat3 ComputeStress(const LinearElasticMaterial& material, const math::DMat3& strain)
{
    const double volumetric = material.m_Lambda * strain.Trace();
    math::DMat3 stress = strain * (2.0 * material.m_Mu);
    for (std::size_t i = 0; i < 3; ++i)
    {
        stress[i][i] += volumetric;
    }
    return stress;
}

double ComputeEnergyDensity(const LinearElasticMaterial& material, const math::DMat3& strain)
{
    double inner = 0.0;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            inner += strain[i][j] * strain[i][j];
        }
    }
    const double trace = strain.Trace();
    return material.m_Mu * inner + 0.5 * material.m_Lambda * trace * trace;
}

math::tensor::Tensor4<double> ComputeElasticityTensor(const LinearElasticMaterial& material)
{
    math::tensor::Tensor4<double> result;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            for (std::size_t k = 0; k < 3; ++k)
            {
                for (std::size_t l = 0; l < 3; ++l)
                {
                    result(i, j, k, l) = material.m_Lambda * KroneckerDelta(i, j) * KroneckerDelta(k, l)
                        + material.m_Mu * (KroneckerDelta(i, k) * KroneckerDelta(j, l) + KroneckerDelta(i, l) * KroneckerDelta(j, k));
                }
            }
        }
    }
    return result;
}

math::DenseMatrix<double, 6> ComputeVoigtStiffness(const LinearElasticMaterial& material)
{
    // 工学せん断ひずみ γ = 2ε を使う表記では、σyz = 2μ εyz = μ γyz なので、せん断の対角は μ です。
    math::DenseMatrix<double, 6> result{};
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            result[i][j] = material.m_Lambda;
        }
        result[i][i] = material.m_Lambda + 2.0 * material.m_Mu;
        result[i + 3][i + 3] = material.m_Mu;
    }
    return result;
}
}
