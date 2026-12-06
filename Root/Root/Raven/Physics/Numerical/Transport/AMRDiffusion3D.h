#pragma once

#include "Raven/Physics/Numerical/AMR/AMRPatch.h"

namespace Raven::ph::numerical
{

struct AMRAxisFluxIntegral3D
{
    double m_Lower = 0.0;
    double m_Upper = 0.0;
};

struct AMRFluxIntegral3D
{
    // X、Y、Z の順。各辺の値は正軸方向の積分流束。
    std::array<AMRAxisFluxIntegral3D, 3> m_Axes{};
};

// 閉領域の固定 2:1 直方体パッチ。粗・細配列は X 最速。失敗時は両配列を保持する。
std::optional<AMRFluxIntegral3D> AdvanceAMRDiffusion3D(std::span<double> coarse, AMRIndex3D coarseExtent,
    std::span<double> fine, AMRIndex3D fineExtent, AMRIndex3D firstCoarseCell,
    std::array<double, 3> coarseWidth, double diffusivity, double dt);

} // namespace Raven::ph::numerical
