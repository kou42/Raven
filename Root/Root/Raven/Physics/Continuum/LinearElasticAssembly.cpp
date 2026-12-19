#include "Raven/Physics/Continuum/LinearElasticAssembly.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include <cmath>
#include <cstddef>

namespace Raven::ph::continuum
{
namespace
{
// セルの節点番号を検査して要素を作ります。失敗の m_Element をセルの添字に置き換えます。
ContinuumResult<LinearTetElement> BuildCellElement(std::span<const math::DVec3> restPositions, const TetCell& cell, std::size_t cellIndex)
{
    std::array<math::DVec3, 4> positions{};
    for (std::size_t corner = 0; corner < 4; ++corner)
    {
        if (cell[corner] >= restPositions.size())
        {
            return MakeContinuumError(ContinuumStatus::IndexOutOfRange, cellIndex);
        }
        positions[corner] = restPositions[cell[corner]];
    }
    auto element = BuildLinearTetElement(positions);
    if (element.HasValue() == false)
    {
        return MakeContinuumError(element.GetError().m_Status, cellIndex);
    }
    return element;
}
}

ContinuumResult<math::SparseMatrix<double>> AssembleLinearElasticStiffness(std::span<const math::DVec3> restPositions,
                                                                         std::span<const TetCell> cells,
                                                                         const LinearElasticMaterial& material)
{
    using Entry = math::SparseMatrix<double>::Entry;
    if (restPositions.empty() == true || cells.empty() == true)
    {
        return MakeContinuumError(ContinuumStatus::EmptyInput);
    }
    std::vector<Entry> entries;
    entries.reserve(cells.size() * 144);
    for (std::size_t cellIndex = 0; cellIndex < cells.size(); ++cellIndex)
    {
        const TetCell& cell = cells[cellIndex];
        auto element = BuildCellElement(restPositions, cell, cellIndex);
        if (element.HasValue() == false)
        {
            return MakeContinuumError(element.GetError().m_Status, element.GetError().m_Element);
        }
        const math::DenseMatrix<double, 12> stiffness = ComputeElementStiffness(*element, material);
        // 局所自由度 3a + i を全体自由度 3·cell[a] + i へ写します。FromCOO は重複を入力順に加算するので、
        // K の (p, q) と (q, p) には同じ値が同じ順序で足され、全体でも厳密に対称になります。
        for (std::size_t a = 0; a < 4; ++a)
        {
            for (std::size_t i = 0; i < 3; ++i)
            {
                const std::size_t row = 3 * static_cast<std::size_t>(cell[a]) + i;
                for (std::size_t b = 0; b < 4; ++b)
                {
                    for (std::size_t j = 0; j < 3; ++j)
                    {
                        const std::size_t column = 3 * static_cast<std::size_t>(cell[b]) + j;
                        entries.push_back({row, column, stiffness[3 * a + i][3 * b + j]});
                    }
                }
            }
        }
    }
    const std::size_t dofCount = 3 * restPositions.size();
    auto matrix = math::SparseMatrix<double>::FromCOO(dofCount, dofCount, entries);
    if (matrix.has_value() == false)
    {
        return MakeContinuumError(ContinuumStatus::NonFiniteInput);
    }
    return std::move(*matrix);
}

ContinuumResult<std::vector<double>> AssembleBodyForceLoad(std::span<const math::DVec3> restPositions,
                                                         std::span<const TetCell> cells,
                                                         std::span<const math::DVec3> cellBodyForces)
{
    if (restPositions.empty() == true || cells.empty() == true)
    {
        return MakeContinuumError(ContinuumStatus::EmptyInput);
    }
    if (cellBodyForces.size() != cells.size())
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    std::vector<double> load(3 * restPositions.size(), 0.0);
    for (std::size_t cellIndex = 0; cellIndex < cells.size(); ++cellIndex)
    {
        const math::DVec3& force = cellBodyForces[cellIndex];
        if (std::isfinite(force.x) == false || std::isfinite(force.y) == false || std::isfinite(force.z) == false)
        {
            return MakeContinuumError(ContinuumStatus::NonFiniteInput, cellIndex);
        }
        auto element = BuildCellElement(restPositions, cells[cellIndex], cellIndex);
        if (element.HasValue() == false)
        {
            return MakeContinuumError(element.GetError().m_Status, element.GetError().m_Element);
        }
        const double share = element->m_RestVolume / 4.0;
        for (const std::uint32_t node : cells[cellIndex])
        {
            load[3 * static_cast<std::size_t>(node)] += share * force.x;
            load[3 * static_cast<std::size_t>(node) + 1] += share * force.y;
            load[3 * static_cast<std::size_t>(node) + 2] += share * force.z;
        }
    }
    return load;
}
}
