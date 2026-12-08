#pragma once

#include "Raven/Physics/Conservation/MassProperties/MassProperties.h"

#include <span>

namespace Raven::ph::conservation
{
struct CompositePart
{
    MassProperties m_Properties;
    Rotation3 m_Rotation;
    ConservationVector3 m_Translation; // 親座標系のローカル原点 [m]。
};

// 全部品は同じ親座標系に置く。体積は部品の和で、重複領域の検出や差し引きは行わない。
MassPropertiesResult ComputeCompositeMassProperties(std::span<const CompositePart> parts, double rotationTolerance);
}
