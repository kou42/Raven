#include "Raven/Physics/Continuum/HyperelasticTetElement.h"
#include <cstddef>

namespace Raven::ph::continuum
{
math::DMat3 ComputeElementDeformationGradient(const LinearTetElement& element, const std::array<double, 12>& displacement)
{
    math::DMat3 result = math::DMat3::Identity();
    for (std::size_t node = 0; node < 4; ++node)
    {
        const math::DVec3& gradient = element.m_ShapeGradients[node];
        for (std::size_t i = 0; i < 3; ++i)
        {
            const double value = displacement[3 * node + i];
            result[i][0] += value * gradient.x;
            result[i][1] += value * gradient.y;
            result[i][2] += value * gradient.z;
        }
    }
    return result;
}

ContinuumResult<HyperelasticElementForce> ComputeHyperelasticElementForce(const LinearTetElement& element,
                                                                        const NeoHookeanMaterial& material,
                                                                        const std::array<double, 12>& displacement)
{
    const math::DMat3 deformation = ComputeElementDeformationGradient(element, displacement);
    const auto energy = ComputeNeoHookeanEnergyDensity(material, deformation);
    if (energy.HasValue() == false)
    {
        return ContinuumFailure{energy.GetError()};
    }
    const auto stress = ComputeNeoHookeanStress(material, deformation);
    if (stress.HasValue() == false)
    {
        return ContinuumFailure{stress.GetError()};
    }
    HyperelasticElementForce result;
    result.m_Energy = element.m_RestVolume * *energy;
    for (std::size_t node = 0; node < 4; ++node)
    {
        const math::DVec3& gradient = element.m_ShapeGradients[node];
        for (std::size_t i = 0; i < 3; ++i)
        {
            result.m_Force[3 * node + i] = element.m_RestVolume * ((*stress)[i][0] * gradient.x + (*stress)[i][1] * gradient.y + (*stress)[i][2] * gradient.z);
        }
    }
    return result;
}

ContinuumResult<math::DenseMatrix<double, 12>> ComputeHyperelasticElementStiffness(const LinearTetElement& element,
                                                                                 const NeoHookeanMaterial& material,
                                                                                 const std::array<double, 12>& displacement)
{
    const auto tangent = ComputeNeoHookeanTangent(material, ComputeElementDeformationGradient(element, displacement));
    if (tangent.HasValue() == false)
    {
        return ContinuumFailure{tangent.GetError()};
    }
    std::array<std::array<double, 3>, 4> gradients{};
    for (std::size_t node = 0; node < 4; ++node)
    {
        gradients[node] = {element.m_ShapeGradients[node].x, element.m_ShapeGradients[node].y, element.m_ShapeGradients[node].z};
    }
    math::DenseMatrix<double, 12> result{};
    for (std::size_t row = 0; row < 12; ++row)
    {
        const std::size_t a = row / 3;
        const std::size_t i = row % 3;
        for (std::size_t column = row; column < 12; ++column)
        {
            const std::size_t b = column / 3;
            const std::size_t k = column % 3;
            double sum = 0.0;
            for (std::size_t j = 0; j < 3; ++j)
            {
                for (std::size_t l = 0; l < 3; ++l)
                {
                    sum += (*tangent)(i, j, k, l) * gradients[a][j] * gradients[b][l];
                }
            }
            result[row][column] = element.m_RestVolume * sum;
            result[column][row] = result[row][column];
        }
    }
    return result;
}
}
