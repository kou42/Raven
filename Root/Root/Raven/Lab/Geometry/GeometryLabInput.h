#pragma once

#include "Raven/Lab/Core/LabCommand.h"

#include <cstdint>
#include <vector>

namespace Raven::lab
{

// 幾何計算へ渡す入力です。Sessionから独立した写しなので、計算中にSessionが変わっても影響を受けません。
struct GeometryLabInput
{
    LabInput m_Input;
    // 入力を写した時点のRevisionです。結果と現在の入力を対応させます。
    std::uint64_t m_Revision = 0u;
};

// 領域の頂点を反時計回りに返します。
std::vector<math::DVec2> GetLabRegionPolygon(const LabRegion& region);

}
