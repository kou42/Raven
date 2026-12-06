#include "Raven/Physics/Numerical/Linear/PoissonOperator.h"

#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>

namespace Raven::ph::numerical
{

PoissonOperator::PoissonOperator(const GridLayout& cells, std::optional<double> referenceValue)
    : m_Cells(cells), m_ReferenceValue(referenceValue), m_PositiveWeights(cells.GetSampleCount()),
      m_DirichletDiagonal(cells.GetSampleCount()), m_Diagonal(cells.GetSampleCount()),
      m_BoundaryRhs(cells.GetSampleCount())
{
}

std::size_t PoissonOperator::PositiveNeighbor(std::size_t cell, std::size_t axis) const
{
    const auto stride = m_Cells.GetContiguousStrides()[axis];
    const auto extent = m_Cells.GetExtent()[axis];
    const auto coordinate = (cell / stride) % extent;
    return coordinate + 1 == extent ? cell - (extent - 1) * stride : cell + stride;
}

std::optional<PoissonOperator> PoissonOperator::Create(const GridGeometry& geometry,
    const VectorGridView& faceCoefficients, const GridBoundary& boundary, std::optional<double> referenceValue)
{
    const auto cells = GridLayout::Create(geometry, GridPlacement::CellCentered);
    if (cells.has_value() == false || (referenceValue.has_value() && std::isfinite(*referenceValue) == false))
    {
        return std::nullopt;
    }
    bool hasDirichlet = false;
    for (std::size_t axis = 0; axis < boundary.size(); ++axis)
    {
        const auto layout = GridLayout::Create(geometry, GridPlacement::FaceCentered, static_cast<GridAxis>(axis));
        const auto& view = faceCoefficients[axis].GetLayout();
        if (layout.has_value() == false || layout->GetExtent() != view.GetExtent() ||
            layout->GetSampleOffset() != view.GetSampleOffset())
        {
            return std::nullopt;
        }
        const auto& [lower, upper] = boundary[axis];
        if ((lower.m_Type == GridBoundaryType::Periodic) != (upper.m_Type == GridBoundaryType::Periodic))
        {
            return std::nullopt;
        }
        for (const auto condition : { lower, upper })
        {
            switch (condition.m_Type)
            {
            case GridBoundaryType::Periodic:
                continue;
            case GridBoundaryType::Dirichlet:
                hasDirichlet = true;
                break;
            case GridBoundaryType::Neumann:
            case GridBoundaryType::Flux:
                break;
            default:
                return std::nullopt;
            }
            if (std::isfinite(condition.m_Value) == false)
            {
                return std::nullopt;
            }
        }
    }
    if (hasDirichlet == referenceValue.has_value())
    {
        return std::nullopt;
    }

    PoissonOperator result(*cells, referenceValue);
    const auto& extent = cells->GetExtent();
    const auto& stride = cells->GetContiguousStrides();
    for (std::size_t cell = 0; cell < cells->GetSampleCount(); ++cell)
    {
        const GridIndex index{ static_cast<std::uint32_t>(cell % extent[0]),
            static_cast<std::uint32_t>((cell / stride[1]) % extent[1]), static_cast<std::uint32_t>(cell / stride[2]) };
        for (std::size_t axis = 0; axis < index.size(); ++axis)
        {
            auto upper = index;
            ++upper[axis];
            const double high = *faceCoefficients[axis].TryGet(upper);
            const double spacing = geometry.GetSpacing()[axis];
            if (std::isfinite(high) == false || high <= 0.0)
            {
                return std::nullopt;
            }
            const auto addBoundary = [&](const GridBoundaryCondition& condition, double coefficient)
            {
                if (condition.m_Type == GridBoundaryType::Dirichlet)
                {
                    const double weight = (2.0 * (coefficient / spacing)) / spacing;
                    if (std::isfinite(weight) == false || weight <= 0.0)
                    {
                        return false;
                    }
                    result.m_DirichletDiagonal[cell] += weight;
                    result.m_Diagonal[cell] += weight;
                    result.m_BoundaryRhs[cell] += weight * condition.m_Value;
                }
                if (condition.m_Type == GridBoundaryType::Neumann)
                {
                    result.m_BoundaryRhs[cell] += coefficient * condition.m_Value / spacing;
                }
                if (condition.m_Type == GridBoundaryType::Flux)
                {
                    result.m_BoundaryRhs[cell] += condition.m_Value / spacing;
                }
                return true;
            };
            const auto& [lowerBoundary, upperBoundary] = boundary[axis];
            const bool isUpper = upper[axis] == extent[axis];
            const bool isPeriodic = upperBoundary.m_Type == GridBoundaryType::Periodic;
            if (index[axis] == 0)
            {
                const double low = *faceCoefficients[axis].TryGet(index);
                if (std::isfinite(low) == false || low <= 0.0)
                {
                    return std::nullopt;
                }
                if (isPeriodic)
                {
                    auto seam = index;
                    seam[axis] = extent[axis];
                    if (low != *faceCoefficients[axis].TryGet(seam))
                    {
                        return std::nullopt;
                    }
                }
                if (addBoundary(lowerBoundary, low) == false)
                {
                    return std::nullopt;
                }
            }
            if (isUpper && addBoundary(upperBoundary, high) == false)
            {
                return std::nullopt;
            }
            if (isUpper == false || (isPeriodic && extent[axis] > 1))
            {
                const double weight = (high / spacing) / spacing;
                if (std::isfinite(weight) == false || weight <= 0.0)
                {
                    return std::nullopt;
                }
                // 同じ面係数を両セルに反対符号で配り、対称性と保存性を保証する。
                const auto neighbor = result.PositiveNeighbor(cell, axis);
                result.m_PositiveWeights[cell][axis] = weight;
                result.m_Diagonal[cell] += weight;
                result.m_Diagonal[neighbor] += weight;
            }
        }
    }
    if (referenceValue.has_value())
    {
        result.m_Diagonal[0] = 1.0;
    }
    for (std::size_t cell = 0; cell < cells->GetSampleCount(); ++cell)
    {
        if (std::isfinite(result.m_Diagonal[cell]) == false || result.m_Diagonal[cell] <= 0.0 ||
            std::isfinite(result.m_BoundaryRhs[cell]) == false)
        {
            return std::nullopt;
        }
    }
    return result;
}

std::size_t PoissonOperator::GetSize() const { return m_Cells.GetSampleCount(); }
bool PoissonOperator::IsSymmetricPositiveDefinite() const { return true; }

bool PoissonOperator::GetDiagonal(std::span<double> output) const
{
    if (output.size() != GetSize())
    {
        return false;
    }
    std::copy(m_Diagonal.begin(), m_Diagonal.end(), output.begin());
    return true;
}

bool PoissonOperator::Apply(std::span<const double> input, std::span<double> output) const
{
    const std::less<const double*> before;
    if (input.size() != GetSize() || output.size() != GetSize() ||
        (before(input.data(), output.data() + output.size()) && before(output.data(), input.data() + input.size())))
    {
        return false;
    }
    const bool hasReference = m_ReferenceValue.has_value();
    for (std::size_t cell = 0; cell < GetSize(); ++cell)
    {
        output[cell] = m_DirichletDiagonal[cell] * input[cell];
    }
    for (std::size_t cell = 0; cell < GetSize(); ++cell)
    {
        for (std::size_t axis = 0; axis < m_Cells.GetExtent().size(); ++axis)
        {
            const double weight = m_PositiveWeights[cell][axis];
            if (weight == 0.0)
            {
                continue;
            }
            const auto neighbor = PositiveNeighbor(cell, axis);
            const double low = hasReference && cell == 0 ? 0.0 : input[cell];
            const double high = hasReference && neighbor == 0 ? 0.0 : input[neighbor];
            const double flux = weight * (low - high);
            output[cell] += flux;
            output[neighbor] -= flux;
        }
    }
    if (hasReference)
    {
        output[0] = input[0];
    }
    return true;
}

std::optional<std::vector<double>> PoissonOperator::PrepareRhs(std::span<const double> source,
    double compatibilityTolerance) const
{
    if (source.size() != GetSize() || std::isfinite(compatibilityTolerance) == false ||
        compatibilityTolerance < 0.0 || compatibilityTolerance >= 1.0)
    {
        return std::nullopt;
    }
    std::vector<double> rhs(GetSize());
    double scale = 0.0;
    for (std::size_t cell = 0; cell < GetSize(); ++cell)
    {
        rhs[cell] = source[cell] + m_BoundaryRhs[cell];
        if (std::isfinite(rhs[cell]) == false)
        {
            return std::nullopt;
        }
        scale = std::max(scale, std::abs(rhs[cell]));
    }
    if (m_ReferenceValue.has_value() == false)
    {
        return rhs;
    }
    if (scale > 0.0)
    {
        double normalizedMean = 0.0;
        for (const double value : rhs)
        {
            normalizedMean += (value / scale) / static_cast<double>(GetSize());
        }
        if (std::abs(normalizedMean) > compatibilityTolerance)
        {
            return std::nullopt;
        }
        for (auto& value : rhs)
        {
            value -= normalizedMean * scale;
        }
    }
    // 基準セルの行と列を除去する。隣接行では既知の値を右辺へ移し、
    // 基準セルそのものは単位対角にして SPD のまま Solve に渡す。
    for (std::size_t cell = 0; cell < GetSize(); ++cell)
    {
        for (std::size_t axis = 0; axis < m_Cells.GetExtent().size(); ++axis)
        {
            const double weight = m_PositiveWeights[cell][axis];
            if (weight == 0.0)
            {
                continue;
            }
            const auto neighbor = PositiveNeighbor(cell, axis);
            if (cell == 0)
            {
                rhs[neighbor] += weight * *m_ReferenceValue;
            }
            else if (neighbor == 0)
            {
                rhs[cell] += weight * *m_ReferenceValue;
            }
        }
    }
    rhs[0] = *m_ReferenceValue;
    return std::all_of(rhs.begin(), rhs.end(), [](double value) { return std::isfinite(value); })
        ? std::optional(std::move(rhs)) : std::nullopt;
}

std::optional<SparsePoissonOperator> SparsePoissonOperator::Create(const SparseTileGrid& grid, const GridPosition& spacing)
{
    const auto active = grid.GetActiveTiles();
    constexpr auto cellsPerTile = SparseTileGrid::SamplesPerTile;
    if (active.empty() || active.size() > std::numeric_limits<std::size_t>::max() / cellsPerTile)
    {
        return std::nullopt;
    }

    SparsePoissonOperator result;
    for (std::size_t axis = 0; axis < spacing.size(); ++axis)
    {
        if (spacing[axis] <= 0.0 || std::isfinite(spacing[axis]) == false)
        {
            return std::nullopt;
        }
        const double weight = (1.0 / spacing[axis]) / spacing[axis];
        if (weight <= 0.0 || std::isfinite(weight) == false)
        {
            return std::nullopt;
        }
        result.m_Weights[axis] = weight;
        result.m_Diagonal += 2.0 * weight;
    }
    if (std::isfinite(result.m_Diagonal) == false)
    {
        return std::nullopt;
    }

    result.m_ActiveTiles.assign(active.begin(), active.end());
    result.m_NeighborOffsets.resize(active.size());

    // 探索だけを座標順にし、ベクトルの並びは元のアクティブ順を保つ。
    std::vector<std::size_t> sorted(active.size());
    std::iota(sorted.begin(), sorted.end(), std::size_t{ 0 });
    const auto coordinate = [active](std::size_t index) -> const GridIndex& { return active[index]; };
    std::ranges::sort(sorted, std::ranges::less{}, coordinate);
    const auto findOffset = [&](const GridIndex& tile)
    {
        const auto found = std::ranges::lower_bound(sorted, tile, std::ranges::less{}, coordinate);
        return found != sorted.end() && active[*found] == tile ? *found * cellsPerTile : result.GetSize();
    };

    for (std::size_t tile = 0; tile < active.size(); ++tile)
    {
        for (std::size_t axis = 0; axis < spacing.size(); ++axis)
        {
            auto lower = active[tile];
            auto upper = active[tile];
            ++upper[axis];
            auto& neighbors = result.m_NeighborOffsets[tile][axis];
            neighbors[0] = result.GetSize();
            if (lower[axis] > 0)
            {
                --lower[axis];
                neighbors[0] = findOffset(lower);
            }
            neighbors[1] = findOffset(upper);
        }
    }
    return result;
}

std::span<const GridIndex> SparsePoissonOperator::GetActiveTiles() const { return m_ActiveTiles; }
std::size_t SparsePoissonOperator::GetSize() const { return m_ActiveTiles.size() * SparseTileGrid::SamplesPerTile; }

bool SparsePoissonOperator::IsSymmetricPositiveDefinite() const
{
    // 共有面は対称な正の重みを持ち、有限な各連結成分はゼロ背景に接する。
    return m_ActiveTiles.empty() == false;
}

bool SparsePoissonOperator::GetDiagonal(std::span<double> output) const
{
    if (output.size() != GetSize())
    {
        return false;
    }
    std::ranges::fill(output, m_Diagonal);
    return true;
}

bool SparsePoissonOperator::Apply(std::span<const double> input, std::span<double> output) const
{
    const auto size = GetSize();
    const std::less<const double*> before;
    if (size == 0 || input.size() != size || output.size() != size ||
        (before(input.data(), output.data() + output.size()) && before(output.data(), input.data() + input.size())))
    {
        return false;
    }

    constexpr std::size_t width = SparseTileGrid::TileWidth;
    constexpr std::array<std::size_t, 3> strides{ 1, width, width * width };
    constexpr auto cellsPerTile = SparseTileGrid::SamplesPerTile;
    for (std::size_t tile = 0; tile < m_ActiveTiles.size(); ++tile)
    {
        const auto offset = tile * cellsPerTile;
        const auto& neighbors = m_NeighborOffsets[tile];
        for (std::size_t local = 0; local < cellsPerTile; ++local)
        {
            const auto cell = offset + local;
            const double center = input[cell];
            double result = 0.0;
            for (std::size_t axis = 0; axis < strides.size(); ++axis)
            {
                const auto stride = strides[axis];
                const auto coordinate = (local / stride) % width;
                const auto wrap = (width - 1) * stride;
                double lower = 0.0;
                double upper = 0.0;
                if (coordinate > 0)
                {
                    lower = input[cell - stride];
                }
                else if (neighbors[axis][0] != size)
                {
                    lower = input[neighbors[axis][0] + local + wrap];
                }
                if (coordinate + 1 < width)
                {
                    upper = input[cell + stride];
                }
                else if (neighbors[axis][1] != size)
                {
                    upper = input[neighbors[axis][1] + local - wrap];
                }
                // halo と同じゼロ背景を使い、反復中のタイル検索とバッファ更新を省く。
                result += m_Weights[axis] * ((center - lower) + (center - upper));
            }
            output[cell] = result;
        }
    }
    return true;
}

} // namespace Raven::ph::numerical
