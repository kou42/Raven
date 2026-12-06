#include "Raven/Physics/Numerical/AMR/AMRTransfer.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace Raven::ph::numerical
{
namespace
{
bool IsTransferPair(std::span<const double> coarse, std::span<const double> fine)
{
    const auto patch = AMRPatch::Create(coarse, fine, 0);
    return patch.has_value() && patch->GetPastCoarseCell() == coarse.size();
}

bool IsFinite(std::span<const double> values)
{
    return std::all_of(values.begin(), values.end(), [](double value) { return std::isfinite(value); });
}
} // namespace

bool ProlongateAMR1D(std::span<const double> coarse, std::span<double> fine)
{
    if (IsTransferPair(coarse, fine) == false || IsFinite(coarse) == false)
    {
        return false;
    }
    std::vector<double> values(fine.size());
    for (std::size_t i = 0; i < coarse.size(); ++i)
    {
        // 片側／中央差分の傾きで線形場を再現し、左右の増減の平均をゼロにする。
        const auto left = i == 0 ? i : i - 1;
        const auto right = i + 1 == coarse.size() ? i : i + 1;
        const double quarterSlope = right == left ? 0.0 :
            (coarse[right] * 0.25 - coarse[left] * 0.25) / static_cast<double>(right - left);
        values[2 * i] = coarse[i] - quarterSlope;
        values[2 * i + 1] = coarse[i] + quarterSlope;
    }
    if (IsFinite(values) == false)
    {
        return false;
    }
    std::copy(values.begin(), values.end(), fine.begin());
    return true;
}

bool RestrictAMR1D(std::span<const double> fine, std::span<double> coarse)
{
    if (IsTransferPair(coarse, fine) == false || IsFinite(fine) == false)
    {
        return false;
    }

    // 先に全入力を検証する。有限値同士の midpoint は加算のオーバーフローを起こさない。
    for (std::size_t cell = 0; cell < coarse.size(); ++cell)
    {
        coarse[cell] = std::midpoint(fine[2 * cell], fine[2 * cell + 1]);
    }
    return true;
}

bool RestrictAMR2D(std::span<const double> fine, AMRIndex2D fineExtent, std::span<double> coarse,
    AMRIndex2D coarseExtent, AMRIndex2D firstCoarseCell)
{
    const auto patch = AMRPatch2D::Create(coarse, coarseExtent, fine, fineExtent, firstCoarseCell);
    if (patch.has_value() == false || IsFinite(fine) == false)
    {
        return false;
    }
    const auto past = patch->GetPastCoarseCell();
    for (std::size_t y = firstCoarseCell[1]; y < past[1]; ++y)
    {
        const auto fineRow = 2 * (y - firstCoarseCell[1]) * fineExtent[0];
        for (std::size_t x = firstCoarseCell[0]; x < past[0]; ++x)
        {
            const auto low = fineRow + 2 * (x - firstCoarseCell[0]);
            const auto high = low + fineExtent[0];
            const double lower = std::midpoint(fine[low], fine[low + 1]);
            const double upper = std::midpoint(fine[high], fine[high + 1]);
            coarse[x + y * coarseExtent[0]] = std::midpoint(lower, upper);
        }
    }
    return true;
}

bool RestrictAMR3D(std::span<const double> fine, AMRIndex3D fineExtent, std::span<double> coarse,
    AMRIndex3D coarseExtent, AMRIndex3D firstCoarseCell)
{
    const auto patch = AMRPatch3D::Create(coarse, coarseExtent, fine, fineExtent, firstCoarseCell);
    if (patch.has_value() == false || IsFinite(fine) == false)
    {
        return false;
    }

    const auto past = patch->GetPastCoarseCell();
    const auto finePlane = fineExtent[0] * fineExtent[1];
    const auto planeAverage = [&](std::size_t first)
    {
        const auto second = first + fineExtent[0];
        return std::midpoint(std::midpoint(fine[first], fine[first + 1]),
            std::midpoint(fine[second], fine[second + 1]));
    };
    for (std::size_t z = firstCoarseCell[2]; z < past[2]; ++z)
    {
        const auto fineSlice = 2 * (z - firstCoarseCell[2]) * finePlane;
        for (std::size_t y = firstCoarseCell[1]; y < past[1]; ++y)
        {
            const auto fineRow = fineSlice + 2 * (y - firstCoarseCell[1]) * fineExtent[0];
            for (std::size_t x = firstCoarseCell[0]; x < past[0]; ++x)
            {
                const auto low = fineRow + 2 * (x - firstCoarseCell[0]);
                const auto coarseOffset = x + coarseExtent[0] * (y + coarseExtent[1] * z);
                coarse[coarseOffset] = std::midpoint(planeAverage(low), planeAverage(low + finePlane));
            }
        }
    }
    return true;
}

} // namespace Raven::ph::numerical
