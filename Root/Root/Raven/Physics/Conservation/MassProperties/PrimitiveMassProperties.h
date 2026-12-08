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

// 呼び出し側が入力と結果の有効性を判断する、中心慣性の解析式。
// 質量特性全体を返す経路と、Solverの対角成分だけを求める経路で共有する。
inline SymmetricInertiaTensor ComputeBoxCenterInertia(ConservationVector3 halfExtents, double mass)
{
    const double a = halfExtents.m_X;
    const double b = halfExtents.m_Y;
    const double c = halfExtents.m_Z;
    const double x = (mass * a / 3.0) * a;
    const double y = (mass * b / 3.0) * b;
    const double z = (mass * c / 3.0) * c;
    return { y + z, x + z, x + y };
}

inline double ComputeSphereCenterInertia(double radius, double mass)
{
    return (mass * radius) * (0.4 * radius);
}

// 形状原点が重心。すべての寸法はm。
MassPropertiesResult ComputeBoxMassProperties(ConservationVector3 halfExtents, MassInput input);
MassPropertiesResult ComputeSphereMassProperties(double radius, MassInput input);
// Capsuleの軸はlocal Y。halfLengthは半球中心間の半距離。
MassPropertiesResult ComputeCapsuleMassProperties(double radius, double halfLength, MassInput input);
}
