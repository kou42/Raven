#include "Raven/Physics/Numerical/AMR/AMRTransfer.h"

#include "Raven/Physics/Numerical/AMR/AMRPatch.h"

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

} // namespace Raven::ph::numerical
