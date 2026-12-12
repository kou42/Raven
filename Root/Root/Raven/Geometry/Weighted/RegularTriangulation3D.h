#pragma once
#include "Raven/Geometry/Tetrahedral/Tetrahedral3D.h"

namespace Raven::geometry
{
struct RegularVolume
{
    // セルの添字は元の入力番号。重複位置では最大重み、同重みなら先頭の点を優先する。
    TetMesh m_Mesh;
    std::vector<bool> m_IsHidden;
};

[[nodiscard]] GeometryResult<RegularVolume> BuildRegular3D(std::span<const math::DVec3> sites, std::span<const double> weights);
}
