#pragma once

#include <optional>
#include <string_view>

namespace Raven::ph::conservation
{
enum class ConservedQuantity
{
    Mass,
    LinearMomentum,
    AngularMomentum,
    Energy,
    ElectricCharge
};

enum class ConservationValueKind
{
    Scalar,
    Vector
};

struct ConservedQuantityInfo
{
    std::string_view m_SIUnit;
    ConservationValueKind m_Kind;
};

std::optional<ConservedQuantityInfo> GetConservedQuantityInfo(ConservedQuantity quantity);
}
