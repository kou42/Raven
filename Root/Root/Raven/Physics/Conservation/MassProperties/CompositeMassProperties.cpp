#include "Raven/Physics/Conservation/MassProperties/CompositeMassProperties.h"

#include <cmath>

namespace Raven::ph::conservation
{
namespace
{
using Validity = ConservationValidity;

bool IsFinite(ConservationVector3 value)
{
    return std::isfinite(value.m_X) && std::isfinite(value.m_Y) && std::isfinite(value.m_Z);
}

ConservationVector3 Add(ConservationVector3 a, ConservationVector3 b)
{
    return { a.m_X + b.m_X, a.m_Y + b.m_Y, a.m_Z + b.m_Z };
}

ConservationVector3 Subtract(ConservationVector3 a, ConservationVector3 b)
{
    return { a.m_X - b.m_X, a.m_Y - b.m_Y, a.m_Z - b.m_Z };
}

ConservationVector3 Scale(ConservationVector3 value, double factor)
{
    return { value.m_X * factor, value.m_Y * factor, value.m_Z * factor };
}

ConservationVector3 CenterRelativeTo(const CompositePart& part, ConservationVector3 reference)
{
    const auto& r = part.m_Rotation.m_Rows;
    const auto& center = part.m_Properties.m_CenterOfMass;
    const auto component = [&center](const std::array<double, 3>& row)
    {
        return row[0] * center.m_X + row[1] * center.m_Y + row[2] * center.m_Z;
    };
    const ConservationVector3 rotated{ component(r[0]), component(r[1]), component(r[2]) };
    return Add(Subtract(part.m_Translation, reference), rotated);
}

Validity ValidatePart(const CompositePart& part, double tolerance)
{
    const auto& properties = part.m_Properties;
    if (std::isfinite(properties.m_Mass) == false || std::isfinite(properties.m_Volume) == false
        || IsFinite(properties.m_CenterOfMass) == false || IsFinite(part.m_Translation) == false)
    {
        return Validity::NonFinite;
    }
    if (properties.m_Mass <= 0.0 || properties.m_Volume <= 0.0)
    {
        return Validity::InvalidInput;
    }
    const double density = properties.m_Mass / properties.m_Volume;
    if (std::isfinite(density) == false || density <= 0.0)
    {
        return Validity::ArithmeticOverflow;
    }
    return ValidateRotation(part.m_Rotation, tolerance);
}
}

MassPropertiesResult ComputeCompositeMassProperties(std::span<const CompositePart> parts, double rotationTolerance)
{
    if (parts.empty())
    {
        return { Validity::InvalidInput, std::nullopt };
    }

    const ConservationVector3 reference = parts.front().m_Translation;
    ConservationVector3 center{};
    double mass = 0.0;
    double volume = 0.0;
    // 親座標の大きな共通平行移動を先に引き、部品間の距離と局所重心を維持する。
    // 逐次の重み付き平均で mass * center の大きな中間値を避ける。
    for (const CompositePart& part : parts)
    {
        const Validity validity = ValidatePart(part, rotationTolerance);
        if (validity != Validity::Valid)
        {
            return { validity, std::nullopt };
        }
        const double nextMass = mass + part.m_Properties.m_Mass;
        volume += part.m_Properties.m_Volume;
        if (std::isfinite(nextMass) == false || std::isfinite(volume) == false)
        {
            return { Validity::ArithmeticOverflow, std::nullopt };
        }
        const ConservationVector3 localCenter = CenterRelativeTo(part, reference);
        center = Add(Scale(center, mass / nextMass), Scale(localCenter, part.m_Properties.m_Mass / nextMass));
        if (IsFinite(center) == false)
        {
            return { Validity::ArithmeticOverflow, std::nullopt };
        }
        mass = nextMass;
    }

    SymmetricInertiaTensor inertia{};
    for (const CompositePart& part : parts)
    {
        const auto rotated = RotateInertia(part.m_Properties.m_InertiaAtCenter, part.m_Rotation, rotationTolerance);
        if (rotated.m_Validity != Validity::Valid)
        {
            return { rotated.m_Validity, std::nullopt };
        }
        const ConservationVector3 displacement = Subtract(CenterRelativeTo(part, reference), center);
        if (IsFinite(displacement) == false)
        {
            return { Validity::ArithmeticOverflow, std::nullopt };
        }
        const auto shifted = ShiftInertiaFromCenter(*rotated.m_Value, part.m_Properties.m_Mass, displacement);
        if (shifted.m_Validity != Validity::Valid)
        {
            return { shifted.m_Validity, std::nullopt };
        }
        inertia.m_XX += shifted.m_Value->m_XX;
        inertia.m_YY += shifted.m_Value->m_YY;
        inertia.m_ZZ += shifted.m_Value->m_ZZ;
        inertia.m_XY += shifted.m_Value->m_XY;
        inertia.m_XZ += shifted.m_Value->m_XZ;
        inertia.m_YZ += shifted.m_Value->m_YZ;
    }

    const ConservationVector3 parentCenter = Add(reference, center);
    const double density = mass / volume;
    if (IsFinite(parentCenter) == false || std::isfinite(density) == false || density <= 0.0
        || ValidateInertiaTensor(inertia) != Validity::Valid)
    {
        return { Validity::ArithmeticOverflow, std::nullopt };
    }
    return { Validity::Valid, MassProperties{ volume, mass, parentCenter, inertia } };
}
}
