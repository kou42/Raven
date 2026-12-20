#include "Raven/Physics/Continuum/LinearElasticMatrixFree.h"
#include <algorithm>
#include <array>

namespace Raven::ph::continuum
{
ContinuumResult<LinearElasticStiffnessOperator> LinearElasticStiffnessOperator::Build(std::span<const math::DVec3> restPositions,
                                                                                    std::span<const TetCell> cells,
                                                                                    const LinearElasticMaterial& material)
{
    if (restPositions.empty() == true || cells.empty() == true)
    {
        return MakeContinuumError(ContinuumStatus::EmptyInput);
    }
    LinearElasticStiffnessOperator result;
    result.m_DofCount = 3 * restPositions.size();
    result.m_Material = material;
    result.m_Cells.assign(cells.begin(), cells.end());
    result.m_Elements.reserve(cells.size());
    result.m_Diagonal.assign(result.m_DofCount, 0.0);
    for (std::size_t cellIndex = 0; cellIndex < cells.size(); ++cellIndex)
    {
        const TetCell& cell = cells[cellIndex];
        std::array<math::DVec3, 4> positions{};
        for (std::size_t corner = 0; corner < 4; ++corner)
        {
            if (cell[corner] >= restPositions.size())
            {
                return MakeContinuumError(ContinuumStatus::IndexOutOfRange, cellIndex);
            }
            positions[corner] = restPositions[cell[corner]];
        }
        const auto element = BuildLinearTetElement(positions);
        if (element.HasValue() == false)
        {
            return MakeContinuumError(element.GetError().m_Status, cellIndex);
        }
        result.m_Elements.push_back(*element);
        // 対角は CSR と同じく要素剛性の対角の和です（FromCOO と同じセル順に足します）。
        const math::DenseMatrix<double, 12> stiffness = ComputeElementStiffness(*element, material);
        for (std::size_t local = 0; local < 12; ++local)
        {
            result.m_Diagonal[3 * static_cast<std::size_t>(cell[local / 3]) + local % 3] += stiffness[local][local];
        }
    }
    return result;
}

std::size_t LinearElasticStiffnessOperator::GetSize() const
{
    return m_DofCount;
}

bool LinearElasticStiffnessOperator::Apply(std::span<const double> input, std::span<double> output) const
{
    if (input.size() != m_DofCount || output.size() != m_DofCount || (m_DofCount > 0 && input.data() == output.data()))
    {
        return false;
    }
    std::fill(output.begin(), output.end(), 0.0);
    for (std::size_t cellIndex = 0; cellIndex < m_Cells.size(); ++cellIndex)
    {
        const TetCell& cell = m_Cells[cellIndex];
        std::array<double, 12> displacement{};
        for (std::size_t local = 0; local < 12; ++local)
        {
            displacement[local] = input[3 * static_cast<std::size_t>(cell[local / 3]) + local % 3];
        }
        const std::array<double, 12> force = ComputeElementInternalForce(m_Elements[cellIndex], m_Material, displacement);
        for (std::size_t local = 0; local < 12; ++local)
        {
            output[3 * static_cast<std::size_t>(cell[local / 3]) + local % 3] += force[local];
        }
    }
    return true;
}

bool LinearElasticStiffnessOperator::GetDiagonal(std::span<double> diagonal) const
{
    if (diagonal.size() != m_DofCount)
    {
        return false;
    }
    std::copy(m_Diagonal.begin(), m_Diagonal.end(), diagonal.begin());
    return true;
}

std::size_t LinearElasticStiffnessOperator::GetStorageBytes() const
{
    return m_Cells.capacity() * sizeof(TetCell) + m_Elements.capacity() * sizeof(LinearTetElement) + m_Diagonal.capacity() * sizeof(double);
}
}
