#include "Raven/Physics/Numerical/Transport/AMRDiffusion1D.h"

#include "Raven/Physics/Numerical/AMR/AMRFluxRegister.h"
#include "Raven/Physics/Numerical/AMR/AMRPatch.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Raven::ph::numerical
{
namespace
{
bool IsFinite(std::span<const double> values)
{
    return std::all_of(values.begin(), values.end(), [](double value) { return std::isfinite(value); });
}
}

std::optional<AMRFluxIntegral1D> AdvanceAMRDiffusion1D(std::span<double> coarse, std::span<double> fine,
    std::size_t first, double coarseWidth, double diffusivity, double dt)
{
    const auto patch = AMRPatch::Create(coarse, fine, first);
    if (patch.has_value() == false ||
        std::isfinite(coarseWidth) == false || coarseWidth <= 0.0 || std::isfinite(diffusivity) == false ||
        diffusivity < 0.0 || std::isfinite(dt) == false || dt <= 0.0 || IsFinite(fine) == false)
    {
        return std::nullopt;
    }
    const auto firstCoarseCell = patch->GetFirstCoarseCell();
    const auto past = patch->GetPastCoarseCell();
    if (IsFinite(coarse.first(firstCoarseCell)) == false || IsFinite(coarse.subspan(past)) == false)
    {
        return std::nullopt;
    }
    const double fineWidth = coarseWidth * 0.5;
    // 細格子では時間刻みとセル幅を両方半分にするため、内部面の積分流束係数は共通。
    const double internalFlow = (dt * diffusivity) / coarseWidth;
    // 粗細セル中心の間隔は 3/4 h。線形補間の共通勾配から片方の面流束を求める。
    const double interfaceFlow = (dt * diffusivity * 0.5) / (0.75 * coarseWidth);
    if (fineWidth == 0.0 || std::isfinite(internalFlow) == false || 2.0 * (internalFlow / fineWidth) > 1.0)
    {
        return std::nullopt;
    }

    std::vector<double> nextCoarse(coarse.begin(), coarse.end());
    std::vector<double> currentFine(fine.begin(), fine.end());
    std::vector<double> nextFine(fine.size());
    for (std::size_t i = 0; i + 1 < coarse.size(); ++i)
    {
        if (i + 1 < firstCoarseCell || i >= past)
        {
            const double flux = (internalFlow / coarseWidth) * (coarse[i] - coarse[i + 1]);
            nextCoarse[i] -= flux;
            nextCoarse[i + 1] += flux;
        }
    }
    AMRFluxIntegral1D integral;
    AMRFluxRegister fluxRegister;
    for (int substep = 0; substep < 2; ++substep)
    {
        nextFine = currentFine;
        for (std::size_t i = 0; i + 1 < currentFine.size(); ++i)
        {
            const double flux = (internalFlow / fineWidth) * (currentFine[i] - currentFine[i + 1]);
            nextFine[i] -= flux;
            nextFine[i + 1] += flux;
        }
        if (firstCoarseCell > 0)
        {
            const double flux = interfaceFlow * (coarse[firstCoarseCell - 1] - currentFine.front());
            integral.m_Left += flux;
            if (fluxRegister.Accumulate(firstCoarseCell - 1, AMRInterfaceSide::Lower, flux) == false)
            {
                return std::nullopt;
            }
            nextFine.front() += flux / fineWidth;
        }
        if (past < coarse.size())
        {
            const double flux = interfaceFlow * (currentFine.back() - coarse[past]);
            integral.m_Right += flux;
            if (fluxRegister.Accumulate(past, AMRInterfaceSide::Upper, flux) == false)
            {
                return std::nullopt;
            }
            nextFine.back() -= flux / fineWidth;
        }
        currentFine.swap(nextFine);
    }
    // 粗格子側に別の界面近似を足さず、細格子が使った積分流束を逆符号で適用する。
    if (fluxRegister.Reflux(nextCoarse, coarseWidth) == false)
    {
        return std::nullopt;
    }
    const auto covered = std::span(nextCoarse).subspan(firstCoarseCell, past - firstCoarseCell);
    if (RestrictAMR1D(currentFine, covered) == false || IsFinite(nextCoarse) == false)
    {
        return std::nullopt;
    }
    std::copy(nextCoarse.begin(), nextCoarse.end(), coarse.begin());
    std::copy(currentFine.begin(), currentFine.end(), fine.begin());
    return integral;
}

} // namespace Raven::ph::numerical
