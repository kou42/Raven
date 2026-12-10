#pragma once
#include "Raven/Math/MathConstants.h"
#include "Raven/Math/Random/RandomDistribution.h"
#include <cmath>
#include <limits>
namespace Raven::math
{
template<std::floating_point T, RandomEngine E>
std::vector<DenseVector<T, 2>> PoissonDiskSample2D(E& engine, T width, T height, T minDistance, std::size_t attempts, std::size_t maxGridCells)
{
    std::vector<DenseVector<T, 2>> points;
    if (std::isfinite(width) == false || std::isfinite(height) == false || std::isfinite(minDistance) == false || width <= 0 || height <= 0 || minDistance <= 0)
    {
        return points;
    }
    // セルの対角線が minDistance になる幅にすると、1セルに点は高々1個になります。
    const T cellSize = minDistance / Sqrt2V<T>;
    const double columnsReal = std::ceil(static_cast<double>(width / cellSize));
    const double rowsReal = std::ceil(static_cast<double>(height / cellSize));
    if (columnsReal * rowsReal > static_cast<double>(maxGridCells))
    {
        return points;
    }
    const std::size_t columns = static_cast<std::size_t>(columnsReal);
    const std::size_t rows = static_cast<std::size_t>(rowsReal);
    constexpr std::size_t Empty = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> grid(columns * rows, Empty);
    std::vector<std::size_t> active;

    auto cellOf = [&](const DenseVector<T, 2>& point)
    {
        std::size_t column = static_cast<std::size_t>(point[0] / cellSize);
        std::size_t row = static_cast<std::size_t>(point[1] / cellSize);
        // 境界直下の点が丸めで範囲外のセルにならないよう丸め込みます。
        column = column < columns ? column : columns - 1;
        row = row < rows ? row : rows - 1;
        return row * columns + column;
    };
    auto addPoint = [&](const DenseVector<T, 2>& point)
    {
        grid[cellOf(point)] = points.size();
        active.push_back(points.size());
        points.push_back(point);
    };
    auto isFarEnough = [&](const DenseVector<T, 2>& point)
    {
        const std::size_t cell = cellOf(point);
        const std::size_t column = cell % columns;
        const std::size_t row = cell / columns;
        const T squaredDistance = minDistance * minDistance;
        // 半径 r は2セル幅（2·r/√2 > r）以内に収まるため、5×5 セルを調べれば十分です。
        const std::size_t rowBegin = row >= 2 ? row - 2 : 0;
        const std::size_t columnBegin = column >= 2 ? column - 2 : 0;
        for (std::size_t r = rowBegin; r <= row + 2 && r < rows; ++r)
        {
            for (std::size_t c = columnBegin; c <= column + 2 && c < columns; ++c)
            {
                const std::size_t index = grid[r * columns + c];
                if (index == Empty)
                {
                    continue;
                }
                const T dx = points[index][0] - point[0];
                const T dy = points[index][1] - point[1];
                if (dx * dx + dy * dy < squaredDistance)
                {
                    return false;
                }
            }
        }
        return true;
    };

    addPoint(DenseVector<T, 2>{RandomRange(engine, T(0), width), RandomRange(engine, T(0), height)});
    while (active.empty() == false)
    {
        const std::size_t activeSlot = RandomRangeInt<std::size_t>(engine, 0, active.size() - 1);
        const DenseVector<T, 2> center = points[active[activeSlot]];
        bool isPlaced = false;
        for (std::size_t attempt = 0; attempt < attempts; ++attempt)
        {
            // 円環 [r, 2r) 上で面積一様に候補を選びます（半径は r²..4r² の一様値の平方根）。
            const T radius = std::sqrt(RandomRange(engine, minDistance * minDistance, T(4) * minDistance * minDistance));
            const T angle = TwoPiV<T> * Random01<T>(engine);
            const DenseVector<T, 2> candidate{center[0] + radius * std::cos(angle), center[1] + radius * std::sin(angle)};
            if (candidate[0] < 0 || candidate[0] >= width || candidate[1] < 0 || candidate[1] >= height)
            {
                continue;
            }
            if (isFarEnough(candidate) == true)
            {
                addPoint(candidate);
                isPlaced = true;
                break;
            }
        }
        if (isPlaced == false)
        {
            // 末尾と入れ替えて削除します（順序は保持しませんが、選び方は決定的です）。
            active[activeSlot] = active.back();
            active.pop_back();
        }
    }
    return points;
}
}
