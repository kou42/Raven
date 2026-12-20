#include "Raven/Physics/Continuum/AveragedNodalPressure.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>
#include <vector>

namespace Raven::ph::continuum
{
ContinuumResult<math::SparseMatrix<double>> AssembleAveragedNodalPressureStiffness(std::span<const math::DVec3> restPositions,
                                                                                  std::span<const TetCell> cells,
                                                                                  const LinearElasticMaterial& material)
{
    using Entry = math::SparseMatrix<double>::Entry;
    if (restPositions.empty() == true || cells.empty() == true)
    {
        return MakeContinuumError(ContinuumStatus::EmptyInput);
    }
    const std::size_t nodeCount = restPositions.size();
    // 偏差部の材料: C_dev = 2μ (I_sym − I⊗I / 3) は、λ' = −2μ/3、μ' = μ の等方線形弾性の C と同じ形です。
    const LinearElasticMaterial deviatoric{-2.0 * material.m_Mu / 3.0, material.m_Mu};
    const double bulkModulus = material.m_Lambda + 2.0 * material.m_Mu / 3.0;

    std::vector<Entry> entries;
    entries.reserve(cells.size() * 144);
    std::vector<LinearTetElement> elements;
    elements.reserve(cells.size());
    std::vector<double> nodalVolumes(nodeCount, 0.0);
    // 節点 a に接するセルの一覧（CSR 風の配列）。
    std::vector<std::size_t> cellOffsets(nodeCount + 1, 0);
    for (std::size_t cellIndex = 0; cellIndex < cells.size(); ++cellIndex)
    {
        const TetCell& cell = cells[cellIndex];
        std::array<math::DVec3, 4> positions{};
        for (std::size_t corner = 0; corner < 4; ++corner)
        {
            if (cell[corner] >= nodeCount)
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
        elements.push_back(*element);
        // 偏差部の要素剛性（AssembleLinearElasticStiffness と同じ足し込み順。上三角から写すため厳密に対称）。
        const math::DenseMatrix<double, 12> stiffness = ComputeElementStiffness(*element, deviatoric);
        for (std::size_t row = 0; row < 12; ++row)
        {
            const std::size_t globalRow = 3 * static_cast<std::size_t>(cell[row / 3]) + row % 3;
            for (std::size_t column = 0; column < 12; ++column)
            {
                entries.push_back({globalRow, 3 * static_cast<std::size_t>(cell[column / 3]) + column % 3, stiffness[row][column]});
            }
        }
        for (const std::uint32_t node : cell)
        {
            nodalVolumes[node] += element->m_RestVolume / 4.0;
            ++cellOffsets[node + 1];
        }
    }
    for (std::size_t node = 0; node < nodeCount; ++node)
    {
        cellOffsets[node + 1] += cellOffsets[node];
    }
    std::vector<std::size_t> cellLists(cellOffsets[nodeCount], 0);
    std::vector<std::size_t> cursor(cellOffsets.begin(), cellOffsets.end() - 1);
    for (std::size_t cellIndex = 0; cellIndex < cells.size(); ++cellIndex)
    {
        for (const std::uint32_t node : cells[cellIndex])
        {
            cellLists[cursor[node]++] = cellIndex;
        }
    }

    // 体積部: 各節点 a で g_a（自由度 → 値）を作り、(κ / V_a) g_a g_aᵀ を足します。
    std::vector<std::pair<std::size_t, double>> gradient;
    for (std::size_t node = 0; node < nodeCount; ++node)
    {
        if (cellOffsets[node] == cellOffsets[node + 1])
        {
            // どのセルにも属さない節点は体積を持たず、寄与しません（CSR の行は 0 のままです）。
            continue;
        }
        gradient.clear();
        for (std::size_t position = cellOffsets[node]; position < cellOffsets[node + 1]; ++position)
        {
            const std::size_t cellIndex = cellLists[position];
            const LinearTetElement& element = elements[cellIndex];
            const double weight = element.m_RestVolume / 4.0;
            for (std::size_t corner = 0; corner < 4; ++corner)
            {
                const math::DVec3& shape = element.m_ShapeGradients[corner];
                const std::size_t base = 3 * static_cast<std::size_t>(cells[cellIndex][corner]);
                gradient.push_back({base, weight * shape.x});
                gradient.push_back({base + 1, weight * shape.y});
                gradient.push_back({base + 2, weight * shape.z});
            }
        }
        // 同じ自由度の寄与をまとめます（stable_sort で、まとめる順序をセルの順に固定します）。
        std::stable_sort(gradient.begin(), gradient.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::size_t unique = 0;
        for (std::size_t index = 0; index < gradient.size(); ++index)
        {
            if (unique > 0 && gradient[unique - 1].first == gradient[index].first)
            {
                gradient[unique - 1].second += gradient[index].second;
            }
            else
            {
                gradient[unique++] = gradient[index];
            }
        }
        gradient.resize(unique);
        const double scale = bulkModulus / nodalVolumes[node];
        for (const auto& [row, rowValue] : gradient)
        {
            for (const auto& [column, columnValue] : gradient)
            {
                // (row, column) と (column, row) が同じ値になるよう、g の積を先に作ってから係数を掛けます。
                entries.push_back({row, column, scale * (rowValue * columnValue)});
            }
        }
    }
    const std::size_t dofCount = 3 * nodeCount;
    auto matrix = math::SparseMatrix<double>::FromCOO(dofCount, dofCount, entries);
    if (matrix.has_value() == false)
    {
        return MakeContinuumError(ContinuumStatus::NonFiniteInput);
    }
    return std::move(*matrix);
}
}
