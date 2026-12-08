#include "Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h"

#include <cmath>
#include <numbers>

namespace Raven::ph::conservation
{
namespace
{
using Validity = ConservationValidity;

Validity ValidateInput(MassInput input)
{
    if (std::isfinite(input.m_Value) == false)
    {
        return Validity::NonFinite;
    }
    if (input.m_Value <= 0.0 || (input.m_Kind != MassInputKind::Mass && input.m_Kind != MassInputKind::Density))
    {
        return Validity::InvalidInput;
    }
    return Validity::Valid;
}

double ResolveMass(double volume, MassInput input)
{
    return input.m_Kind == MassInputKind::Mass ? input.m_Value : input.m_Value * volume;
}

MassPropertiesResult MakeResult(double volume, double mass, const SymmetricInertiaTensor& inertia)
{
    // 正の量が0に丸められるunderflowも、表現不能として扱う。
    if (std::isfinite(volume) == false || std::isfinite(mass) == false || volume <= 0.0 || mass <= 0.0
        || std::isfinite(mass / volume) == false || mass / volume <= 0.0
        || ValidateInertiaTensor(inertia) != Validity::Valid)
    {
        return { Validity::ArithmeticOverflow, std::nullopt };
    }
    return { Validity::Valid, MassProperties{ volume, mass, {}, inertia } };
}

double SphereVolume(double radius)
{
    return (4.0 * std::numbers::pi / 3.0) * radius * radius * radius;
}
}

MassPropertiesResult ComputeBoxMassProperties(ConservationVector3 halfExtents, MassInput input)
{
    const double a = halfExtents.m_X;
    const double b = halfExtents.m_Y;
    const double c = halfExtents.m_Z;
    if (std::isfinite(a) == false || std::isfinite(b) == false || std::isfinite(c) == false)
    {
        return { Validity::NonFinite, std::nullopt };
    }
    if (a <= 0.0 || b <= 0.0 || c <= 0.0)
    {
        return { Validity::InvalidInput, std::nullopt };
    }
    const Validity validity = ValidateInput(input);
    if (validity != Validity::Valid)
    {
        return { validity, std::nullopt };
    }

    const double volume = 8.0 * a * b * c;
    const double mass = ResolveMass(volume, input);
    const double x = (mass * a / 3.0) * a;
    const double y = (mass * b / 3.0) * b;
    const double z = (mass * c / 3.0) * c;
    return MakeResult(volume, mass, { y + z, x + z, x + y });
}

MassPropertiesResult ComputeSphereMassProperties(double radius, MassInput input)
{
    if (std::isfinite(radius) == false)
    {
        return { Validity::NonFinite, std::nullopt };
    }
    if (radius <= 0.0)
    {
        return { Validity::InvalidInput, std::nullopt };
    }
    const Validity validity = ValidateInput(input);
    if (validity != Validity::Valid)
    {
        return { validity, std::nullopt };
    }

    const double volume = SphereVolume(radius);
    const double mass = ResolveMass(volume, input);
    const double inertia = (mass * radius) * (0.4 * radius);
    return MakeResult(volume, mass, { inertia, inertia, inertia });
}

MassPropertiesResult ComputeCapsuleMassProperties(double radius, double halfLength, MassInput input)
{
    if (std::isfinite(radius) == false || std::isfinite(halfLength) == false)
    {
        return { Validity::NonFinite, std::nullopt };
    }
    if (radius <= 0.0 || halfLength < 0.0)
    {
        return { Validity::InvalidInput, std::nullopt };
    }
    if (halfLength == 0.0)
    {
        return ComputeSphereMassProperties(radius, input);
    }
    const Validity validity = ValidateInput(input);
    if (validity != Validity::Valid)
    {
        return { validity, std::nullopt };
    }

    const double cylinderVolume = (2.0 * std::numbers::pi) * radius * radius * halfLength;
    const double capsVolume = SphereVolume(radius);
    const double volume = cylinderVolume + capsVolume;
    if (std::isfinite(volume) == false || cylinderVolume <= 0.0 || capsVolume <= 0.0)
    {
        return { Validity::ArithmeticOverflow, std::nullopt };
    }
    const double mass = ResolveMass(volume, input);
    const double cylinderMass = mass * (cylinderVolume / volume);
    const double capsMass = mass * (capsVolume / volume);
    if (cylinderMass <= 0.0 || capsMass <= 0.0)
    {
        return { Validity::ArithmeticOverflow, std::nullopt };
    }

    const double cylinderRadiusMoment = (cylinderMass * radius) * radius;
    const double capsRadiusMoment = (capsMass * radius) * radius;
    const double cylinderLengthMoment = (cylinderMass * halfLength) * halfLength;
    const double capsLengthMoment = (capsMass * halfLength) * halfLength;
    // 半球COMは球中心から3r/8。各半球を全体COMへ移すと横慣性に
    // h²と2h(3r/8)が残る。半球2個分をcapsMassでまとめて計算する。
    const double capsCrossMoment = (capsMass * halfLength) * radius;
    const double axial = 0.5 * cylinderRadiusMoment + 0.4 * capsRadiusMoment;
    const double transverse = 0.25 * cylinderRadiusMoment + cylinderLengthMoment / 3.0
        + 0.4 * capsRadiusMoment + capsLengthMoment + 0.75 * capsCrossMoment;
    return MakeResult(volume, mass, { transverse, axial, transverse });
}
}
