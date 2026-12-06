#include "Raven/Physics/Numerical/AMR/AMRFluxRegister.h"

#include <cmath>

namespace Raven::ph::numerical
{

bool AMRFluxRegister::Accumulate(std::size_t coarseCell, AMRInterfaceSide side, double fineFlux, double coarseFlux)
{
    if ((side != AMRInterfaceSide::Lower && side != AMRInterfaceSide::Upper) ||
        std::isfinite(fineFlux) == false || std::isfinite(coarseFlux) == false)
    {
        return false;
    }

    // 細側の下側面に接する粗セルは正軸流出、上側面に接する粗セルは正軸流入。
    const double difference = side == AMRInterfaceSide::Lower ? coarseFlux - fineFlux : fineFlux - coarseFlux;
    const auto found = m_Corrections.find(coarseCell);
    const double previous = found != m_Corrections.end() ? found->second : 0.0;
    const double correction = previous + difference;
    if (std::isfinite(correction) == false)
    {
        return false;
    }
    m_Corrections.insert_or_assign(coarseCell, correction);
    return true;
}

bool AMRFluxRegister::Reflux(std::span<double> coarse, double coarseVolume)
{
    if (std::isfinite(coarseVolume) == false || coarseVolume <= 0.0)
    {
        return false;
    }

    // 最後のセルで補正できない場合も、先に並ぶセルへ補正を適用しない。
    for (const auto& [cell, correction] : m_Corrections)
    {
        if (cell >= coarse.size() || std::isfinite(coarse[cell] + correction / coarseVolume) == false)
        {
            return false;
        }
    }
    for (const auto& [cell, correction] : m_Corrections)
    {
        coarse[cell] += correction / coarseVolume;
    }
    m_Corrections.clear();
    return true;
}

} // namespace Raven::ph::numerical
