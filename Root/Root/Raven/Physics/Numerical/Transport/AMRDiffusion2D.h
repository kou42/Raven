#pragma once

#include "Raven/Physics/Numerical/AMR/AMRPatch.h"

namespace Raven::ph::numerical
{

struct AMRAxisFluxIntegral2D
{
    double m_Lower = 0.0;
    double m_Upper = 0.0;
};

struct AMRFluxIntegral2D
{
    // X、Y の順。各辺の値は正軸方向の積分流束。
    std::array<AMRAxisFluxIntegral2D, 2> m_Axes{};
};

// 閉領域の固定 2:1 矩形パッチ。粗・細配列は X 最速。失敗時は両配列を保持する。
std::optional<AMRFluxIntegral2D> AdvanceAMRDiffusion2D(std::span<double> coarse, AMRIndex2D coarseExtent,
    std::span<double> fine, AMRIndex2D fineExtent, AMRIndex2D firstCoarseCell,
    std::array<double, 2> coarseWidth, double diffusivity, double dt);

} // namespace Raven::ph::numerical
