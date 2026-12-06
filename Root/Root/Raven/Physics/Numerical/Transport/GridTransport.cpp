#include "Raven/Physics/Numerical/Transport/GridTransport.h"

#include "Raven/Physics/Numerical/Boundary/InactiveTilePolicy.h"
#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"
#include "Raven/Physics/Numerical/Interpolation/Interpolation.h"
#include "Raven/Physics/Numerical/Transport/Scheme/TransportSchemes.h"

#include <algorithm>

#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

namespace Raven::ph::numerical
{

namespace
{
double SampleSparseDeparture(const SparseTileGrid& grid, const GridIndex& extent, const GridPosition& departure)
{
    std::array<std::int64_t, 3> lower{};
    GridPosition fraction{};
    constexpr double background = ZeroSparseTileBackground::s_Value;
    for (std::size_t axis = 0; axis < departure.size(); ++axis)
    {
        // 整数座標をセル中心とする。全サンプルが領域外なら、整数化せず背景を返す。
        if (departure[axis] <= -1.0 || departure[axis] >= extent[axis])
        {
            return background;
        }
        const double floor = std::floor(departure[axis]);
        lower[axis] = static_cast<std::int64_t>(floor);
        fraction[axis] = departure[axis] - floor;
    }
    if (fraction == GridPosition{})
    {
        return grid.Sample({ static_cast<std::uint32_t>(lower[0]), static_cast<std::uint32_t>(lower[1]),
            static_cast<std::uint32_t>(lower[2]) });
    }

    // 面 halo には辺・角がない。8点を座標で解決し、斜め隣接や離れたタイルも同じ規則で読む。
    std::array<double, 8> values{};
    values.fill(background);
    for (std::size_t corner = 0; corner < values.size(); ++corner)
    {
        const auto x = lower[0] + static_cast<std::int64_t>(corner & 1);
        const auto y = lower[1] + static_cast<std::int64_t>((corner >> 1) & 1);
        const auto z = lower[2] + static_cast<std::int64_t>((corner >> 2) & 1);
        if (x >= 0 && y >= 0 && z >= 0)
        {
            values[corner] = grid.Sample({ static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                static_cast<std::uint32_t>(z) });
        }
    }
    return InterpolateTrilinear(values, fraction[0], fraction[1], fraction[2]);
}
}

bool SparseTileGrid::AdvectScalar(const GridPosition& spacing, double dt, std::span<const FaceTileValues> velocity,
    std::span<TileValues> output) const
{
    if (velocity.size() != m_ActiveTiles.size() || output.size() != velocity.size() || std::isfinite(dt) == false || dt < 0.0)
    {
        return false;
    }
    GridIndex extent{};
    for (std::size_t axis = 0; axis < spacing.size(); ++axis)
    {
        if (std::isfinite(spacing[axis]) == false || spacing[axis] <= 0.0)
        {
            return false;
        }
        extent[axis] = m_TileExtent[axis] * TileWidth;
    }

    // 後半のセルで速度や出発点が不正でも、一部だけ更新した結果を公開しない。
    std::vector<TileValues> result(output.size());
    constexpr std::size_t width = TileWidth;
    constexpr std::size_t faceWidth = width + 1;
    for (std::size_t tile = 0; tile < result.size(); ++tile)
    {
        const auto& position = m_ActiveTiles[tile];
        const auto& faces = velocity[tile];
        std::size_t cell = 0;
        for (std::size_t z = 0; z < width; ++z)
        {
            for (std::size_t y = 0; y < width; ++y)
            {
                for (std::size_t x = 0; x < width; ++x)
                {
                    const auto xFace = x + faceWidth * (y + width * z);
                    const auto yFace = x + width * (y + faceWidth * z);
                    const auto zFace = x + width * (y + width * z);
                    const GridPosition speed{
                        std::midpoint(faces[0][xFace], faces[0][xFace + 1]),
                        std::midpoint(faces[1][yFace], faces[1][yFace + width]),
                        std::midpoint(faces[2][zFace], faces[2][zFace + width * width])
                    };
                    const GridPosition center{ static_cast<double>(position[0] * TileWidth + x),
                        static_cast<double>(position[1] * TileWidth + y), static_cast<double>(position[2] * TileWidth + z) };
                    const auto departure = TraceSemiLagrangianDeparture(center, speed, spacing, dt);
                    if (departure.has_value() == false)
                    {
                        return false;
                    }
                    result[tile][cell++] = SampleSparseDeparture(*this, extent, *departure);
                }
            }
        }
    }
    std::ranges::copy(result, output.begin());
    return true;
}

GridTransportResult ComputeClosedGridTransport(GridIndex extent, GridPosition spacing, double dt,
    GridPosition diffusion, std::span<const double> values, std::span<const math::Vec3> positiveFaceVelocity)
{
    std::array<std::size_t, 3> stride{};
    std::size_t count = 1;
    for (std::size_t axis = 0; axis < extent.size(); ++axis)
    {
        if (extent[axis] == 0 || count > std::numeric_limits<std::size_t>::max() / extent[axis] ||
            std::isfinite(spacing[axis]) == false || spacing[axis] <= 0.0 ||
            (extent[axis] > 1 && (std::isfinite(diffusion[axis]) == false || diffusion[axis] < 0.0)))
        {
            return {};
        }
        stride[axis] = count;
        count *= extent[axis];
    }
    if (values.size() != count || std::isfinite(dt) == false || dt <= 0.0 ||
        (positiveFaceVelocity.empty() == false && positiveFaceVelocity.size() != count))
    {
        return {};
    }

    std::vector<double> change(count);
    std::vector<double> outgoing(count);
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        if (std::isfinite(values[cell]) == false)
        {
            return {};
        }
        for (std::size_t axis = 0; axis < extent.size(); ++axis)
        {
            if ((cell / stride[axis]) % extent[axis] + 1 == extent[axis])
            {
                continue;
            }
            const auto neighbor = cell + stride[axis];
            const double speed = positiveFaceVelocity.empty() ? 0.0 : positiveFaceVelocity[cell][static_cast<int>(axis)];
            if (std::isfinite(speed) == false)
            {
                return {};
            }
            const double flow = dt * speed / spacing[axis];
            if (std::isfinite(flow) == false)
            {
                return { GridTransportStatus::UnstableStep, {} };
            }
            const auto weights = ComputeUpwindWeights(flow, diffusion[axis]);
            outgoing[cell] += weights.m_FromCell;
            outgoing[neighbor] += weights.m_FromNeighbor;
            // 一つの面で計算した移動量を両セルへ逆符号で適用し、閉領域の総量を保存する。
            AccumulateConservativeFlux(weights, values[cell], values[neighbor], change[cell], change[neighbor]);
        }
    }

    for (std::size_t cell = 0; cell < count; ++cell)
    {
        // 上流移流と拡散を合わせたセルからの流出が、元の量を超えない条件。
        if (outgoing[cell] > 1.0)
        {
            return { GridTransportStatus::UnstableStep, {} };
        }
        if (std::isfinite(change[cell]) == false)
        {
            return {};
        }
    }
    return { GridTransportStatus::Advanced, std::move(change) };
}

} // namespace Raven::ph::numerical
