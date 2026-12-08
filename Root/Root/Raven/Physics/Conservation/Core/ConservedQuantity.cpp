#include "Raven/Physics/Conservation/Core/ConservedQuantity.h"

namespace Raven::ph::conservation
{
std::optional<ConservedQuantityInfo> GetConservedQuantityInfo(ConservedQuantity quantity)
{
    using Kind = ConservationValueKind;
    switch (quantity)
    {
    case ConservedQuantity::Mass:
        return ConservedQuantityInfo{ "kg", Kind::Scalar };
    case ConservedQuantity::LinearMomentum:
        return ConservedQuantityInfo{ "kg*m/s", Kind::Vector };
    case ConservedQuantity::AngularMomentum:
        return ConservedQuantityInfo{ "kg*m^2/s", Kind::Vector };
    case ConservedQuantity::Energy:
        return ConservedQuantityInfo{ "J", Kind::Scalar };
    case ConservedQuantity::ElectricCharge:
        return ConservedQuantityInfo{ "C", Kind::Scalar };
    }
    return std::nullopt;
}
}
