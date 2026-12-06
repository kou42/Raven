#include "Raven/Physics/Numerical/Transport/AMRDiffusion3D.h"

#include "Raven/Physics/Numerical/AMR/AMRFluxRegister.h"
#include "Raven/Physics/Numerical/AMR/AMRTransfer.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Raven::ph::numerical
{
namespace
{
bool IsFinite(std::span<const double> values)
{
    return std::ranges::all_of(values, [](double value) { return std::isfinite(value); });
}

std::size_t Offset(AMRIndex3D cell, AMRIndex3D extent)
{
    return cell[0] + extent[0] * (cell[1] + extent[1] * cell[2]);
}

void AccumulateInterior(std::span<const double> current, std::span<double> next, AMRIndex3D extent,
    const std::array<double, 3>& weight, const AMRPatch3D* pPatch)
{
    for (std::size_t z = 0; z < extent[2]; ++z)
    {
        for (std::size_t y = 0; y < extent[1]; ++y)
        {
            for (std::size_t x = 0; x < extent[0]; ++x)
            {
                const AMRIndex3D cell{ x, y, z };
                if (pPatch != nullptr && pPatch->Contains(cell))
                {
                    continue;
                }
                const auto lower = Offset(cell, extent);
                for (std::size_t axis = 0; axis < extent.size(); ++axis)
                {
                    auto adjacent = cell;
                    ++adjacent[axis];
                    if (adjacent[axis] >= extent[axis] || (pPatch != nullptr && pPatch->Contains(adjacent)))
                    {
                        continue;
                    }
                    const auto upper = Offset(adjacent, extent);
                    const double change = weight[axis] * (current[lower] - current[upper]);
                    next[lower] -= change;
                    next[upper] += change;
                }
            }
        }
    }
}
} // namespace

std::optional<AMRFluxIntegral3D> AdvanceAMRDiffusion3D(std::span<double> coarse, AMRIndex3D coarseExtent,
    std::span<double> fine, AMRIndex3D fineExtent, AMRIndex3D firstCoarseCell,
    std::array<double, 3> coarseWidth, double diffusivity, double dt)
{
    const auto patch = AMRPatch3D::Create(coarse, coarseExtent, fine, fineExtent, firstCoarseCell);
    if (patch.has_value() == false || std::isfinite(dt) == false || dt <= 0.0 ||
        std::isfinite(diffusivity) == false || diffusivity < 0.0 || IsFinite(fine) == false)
    {
        return std::nullopt;
    }

    std::array<double, 3> coarseWeight{};
    std::array<double, 3> fineWeight{};
    for (std::size_t axis = 0; axis < coarseWidth.size(); ++axis)
    {
        const double width = coarseWidth[axis];
        if (std::isfinite(width) == false || width <= 0.0 || width * 0.5 == 0.0)
        {
            return std::nullopt;
        }
        coarseWeight[axis] = ((dt * diffusivity) / width) / width;
        fineWeight[axis] = 2.0 * coarseWeight[axis];
    }
    const double fineVolume = (coarseWidth[0] * 0.5) * (coarseWidth[1] * 0.5) * (coarseWidth[2] * 0.5);
    // 細幅と時間刻みがそれぞれ半分なので細格子の差分係数は粗格子の2倍になる。
    if (std::isfinite(fineVolume) == false || fineVolume <= 0.0 ||
        IsFinite(fineWeight) == false || 2.0 * (fineWeight[0] + fineWeight[1] + fineWeight[2]) > 1.0)
    {
        return std::nullopt;
    }

    const auto past = patch->GetPastCoarseCell();
    AMRFluxIntegral3D integrated;
    AMRFluxRegister fluxRegister;
    std::vector<double> nextCoarse(coarse.begin(), coarse.end());
    std::vector<double> currentFine(fine.begin(), fine.end());
    std::vector<double> nextFine(fine.size());
    AccumulateInterior(coarse, nextCoarse, coarseExtent, coarseWeight, &*patch);
    for (int substep = 0; substep < 2; ++substep)
    {
        nextFine = currentFine;
        AccumulateInterior(currentFine, nextFine, fineExtent, fineWeight, nullptr);
        for (std::size_t axis = 0; axis < coarseExtent.size(); ++axis)
        {
            const auto firstTangent = (axis + 1) % 3;
            const auto secondTangent = (axis + 2) % 3;
            // セル中心間は粗幅の3/4。界面の差分係数は細格子内部の2/3になる。
            const double interfaceWeight = fineWeight[axis] * (2.0 / 3.0);
            for (const bool isUpper : { false, true })
            {
                if (isUpper ? past[axis] == coarseExtent[axis] : firstCoarseCell[axis] == 0)
                {
                    continue;
                }
                auto& integral = isUpper ? integrated.m_Axes[axis].m_Upper : integrated.m_Axes[axis].m_Lower;
                AMRIndex3D coarseCell{};
                AMRIndex3D fineCell{};
                coarseCell[axis] = isUpper ? past[axis] : firstCoarseCell[axis] - 1;
                fineCell[axis] = isUpper ? fineExtent[axis] - 1 : 0;
                for (std::size_t j = 0; j < fineExtent[secondTangent]; ++j)
                {
                    coarseCell[secondTangent] = firstCoarseCell[secondTangent] + j / 2;
                    fineCell[secondTangent] = j;
                    for (std::size_t i = 0; i < fineExtent[firstTangent]; ++i)
                    {
                        coarseCell[firstTangent] = firstCoarseCell[firstTangent] + i / 2;
                        fineCell[firstTangent] = i;
                        const auto coarseOffset = Offset(coarseCell, coarseExtent);
                        const auto fineOffset = Offset(fineCell, fineExtent);
                        const double fineChange = interfaceWeight * (coarse[coarseOffset] - currentFine[fineOffset]);
                        nextFine[fineOffset] += fineChange;
                        // 細面4枚を粗面1枚へ集約する。体積比で正規化し、実体積との乗除を省く。
                        const double signedChange = isUpper ? -fineChange : fineChange;
                        const auto side = isUpper ? AMRInterfaceSide::Upper : AMRInterfaceSide::Lower;
                        if (fluxRegister.Accumulate(coarseOffset, side, signedChange * 0.125) == false)
                        {
                            return std::nullopt;
                        }
                        integral += signedChange * fineVolume;
                    }
                }
            }
        }
        currentFine.swap(nextFine);
    }

    if (fluxRegister.Reflux(nextCoarse, 1.0) == false ||
        RestrictAMR3D(currentFine, fineExtent, nextCoarse, coarseExtent, firstCoarseCell) == false ||
        IsFinite(nextCoarse) == false ||
        std::ranges::any_of(integrated.m_Axes, [](const AMRAxisFluxIntegral3D& flux)
        {
            return std::isfinite(flux.m_Lower) == false || std::isfinite(flux.m_Upper) == false;
        }))
    {
        return std::nullopt;
    }
    std::ranges::copy(nextCoarse, coarse.begin());
    std::ranges::copy(currentFine, fine.begin());
    return integrated;
}

} // namespace Raven::ph::numerical
