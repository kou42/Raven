#pragma once

#include "Raven/Physics/Conservation/MassProperties/MassProperties.h"

namespace Raven::ph::conservation
{
enum class MassInputKind
{
    Mass,
    Density
};

struct MassInput
{
    MassInputKind m_Kind;
    double m_Value; // Mass: kg、Density: kg/m³。
};

// 形状原点が重心。すべての寸法はm。
MassPropertiesResult ComputeBoxMassProperties(ConservationVector3 halfExtents, MassInput input);
MassPropertiesResult ComputeSphereMassProperties(double radius, MassInput input);
// Capsuleの軸はlocal Y。halfLengthは半球中心間の半距離。
MassPropertiesResult ComputeCapsuleMassProperties(double radius, double halfLength, MassInput input);
}
