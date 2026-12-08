#pragma once

#include "Raven/Physics/Conservation/MassProperties/InertiaTensor.h"

namespace Raven::ph::conservation
{
struct MassProperties
{
    double m_Volume = 0.0; // m³
    double m_Mass = 0.0; // kg。Solverの可動性と独立した物理質量。
    ConservationVector3 m_CenterOfMass; // m
    SymmetricInertiaTensor m_InertiaAtCenter; // kg·m²
};

struct MassPropertiesResult
{
    ConservationValidity m_Validity = ConservationValidity::Missing;
    std::optional<MassProperties> m_Value;
};
}
