#include "Raven/Physics/Continuum/LinearTetElement.h"
#include "Raven/Math/Geometry/BarycentricCoordinates.h"
#include <cmath>
#include <cstddef>

namespace Raven::ph::continuum
{
namespace
{
using MathDVec3 = math::DVec3;
}

ContinuumResult<LinearTetElement> BuildLinearTetElement(const std::array<math::DVec3, 4>& restPositions)
{
    for (const MathDVec3& position : restPositions)
    {
        if (std::isfinite(position.x) == false || std::isfinite(position.y) == false || std::isfinite(position.z) == false)
        {
            return MakeContinuumError(ContinuumStatus::NonFiniteInput);
        }
    }
    const MathDVec3 e1 = restPositions[1] - restPositions[0];
    const MathDVec3 e2 = restPositions[2] - restPositions[0];
    const MathDVec3 e3 = restPositions[3] - restPositions[0];
    const double determinant = MathDVec3::Dot(e1, MathDVec3::Cross(e2, e3));
    // 退化の判定を向きの判定より先に行います。ほぼ平らな要素は丸め誤差で符号が決まるため、反転と区別せず退化として扱います。
    const double tolerance = math::geometry::DefaultRelativeTolerance<double>() * e1.Length() * e2.Length() * e3.Length();
    if (std::isfinite(determinant) == false || std::abs(determinant) <= tolerance)
    {
        return MakeContinuumError(ContinuumStatus::DegenerateElement);
    }
    if (determinant < 0.0)
    {
        return MakeContinuumError(ContinuumStatus::InvertedElement);
    }
    const auto gradients = math::geometry::TetrahedronShapeFunctionGradients(restPositions[0], restPositions[1], restPositions[2], restPositions[3]);
    if (gradients.has_value() == false)
    {
        // 上の判定と同じ式なので通常は到達しません。逆行列の成分が溢れた場合の防御です。
        return MakeContinuumError(ContinuumStatus::DegenerateElement);
    }
    LinearTetElement element;
    element.m_RestVolume = determinant / 6.0;
    element.m_ShapeGradients = *gradients;
    return element;
}

math::DenseMatrixRect<double, 6, 12> ComputeStrainDisplacementMatrix(const LinearTetElement& element)
{
    math::DenseMatrixRect<double, 6, 12> b{};
    for (std::size_t node = 0; node < 4; ++node)
    {
        const MathDVec3& gradient = element.m_ShapeGradients[node];
        const std::size_t column = 3 * node;
        // εxx = ∂ux/∂x、εyy = ∂uy/∂y、εzz = ∂uz/∂z、γyz = ∂uy/∂z + ∂uz/∂y、γxz = ∂ux/∂z + ∂uz/∂x、γxy = ∂ux/∂y + ∂uy/∂x。
        b[0][column] = gradient.x;
        b[1][column + 1] = gradient.y;
        b[2][column + 2] = gradient.z;
        b[3][column + 1] = gradient.z;
        b[3][column + 2] = gradient.y;
        b[4][column] = gradient.z;
        b[4][column + 2] = gradient.x;
        b[5][column] = gradient.y;
        b[5][column + 1] = gradient.x;
    }
    return b;
}

math::DMat3 ComputeElementStrain(const LinearTetElement& element, const std::array<double, 12>& displacement)
{
    // 変位勾配 G = Σa u_a ⊗ ∇N_a（Gij = ∂ui/∂xj）を作り、その対称部分を返します。
    math::DMat3 gradient;
    for (std::size_t node = 0; node < 4; ++node)
    {
        const MathDVec3& shape = element.m_ShapeGradients[node];
        for (std::size_t i = 0; i < 3; ++i)
        {
            const double value = displacement[3 * node + i];
            gradient[i][0] += value * shape.x;
            gradient[i][1] += value * shape.y;
            gradient[i][2] += value * shape.z;
        }
    }
    math::DMat3 strain;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            strain[i][j] = 0.5 * (gradient[i][j] + gradient[j][i]);
        }
    }
    return strain;
}

math::DenseMatrix<double, 12> ComputeElementStiffness(const LinearTetElement& element, const LinearElasticMaterial& material)
{
    const math::DenseMatrixRect<double, 6, 12> b = ComputeStrainDisplacementMatrix(element);
    const math::DenseMatrix<double, 6> d = ComputeVoigtStiffness(material);
    // DB = D · B（6 × 12）を先に作り、Ke = V Bᵀ (DB) の上三角だけを計算します。
    math::DenseMatrixRect<double, 6, 12> db{};
    for (std::size_t i = 0; i < 6; ++i)
    {
        for (std::size_t j = 0; j < 12; ++j)
        {
            double sum = 0.0;
            for (std::size_t k = 0; k < 6; ++k)
            {
                sum += d[i][k] * b[k][j];
            }
            db[i][j] = sum;
        }
    }
    math::DenseMatrix<double, 12> stiffness{};
    for (std::size_t i = 0; i < 12; ++i)
    {
        for (std::size_t j = i; j < 12; ++j)
        {
            double sum = 0.0;
            for (std::size_t k = 0; k < 6; ++k)
            {
                sum += b[k][i] * db[k][j];
            }
            // 加算順の違いで Ke と Keᵀ が丸め誤差だけずれないよう、下三角は上三角の値を写します。
            stiffness[i][j] = element.m_RestVolume * sum;
            stiffness[j][i] = stiffness[i][j];
        }
    }
    return stiffness;
}

std::array<double, 12> ComputeElementInternalForce(const LinearTetElement& element, const LinearElasticMaterial& material, const std::array<double, 12>& displacement)
{
    const math::DMat3 stress = ComputeStress(material, ComputeElementStrain(element, displacement));
    std::array<double, 12> force{};
    for (std::size_t node = 0; node < 4; ++node)
    {
        const MathDVec3& shape = element.m_ShapeGradients[node];
        for (std::size_t i = 0; i < 3; ++i)
        {
            force[3 * node + i] = element.m_RestVolume * (stress[i][0] * shape.x + stress[i][1] * shape.y + stress[i][2] * shape.z);
        }
    }
    return force;
}
}
