#include "Raven/Physics/Continuum/ContinuumTypes.h"

namespace Raven::ph::continuum
{
ContinuumFailure MakeContinuumError(ContinuumStatus status, std::uint64_t element)
{
    return ContinuumFailure{ContinuumError{status, element}};
}

std::string_view GetContinuumStatusName(ContinuumStatus status)
{
    switch (status)
    {
    case ContinuumStatus::EmptyInput:
        return "EmptyInput";
    case ContinuumStatus::NonFiniteInput:
        return "NonFiniteInput";
    case ContinuumStatus::IndexOutOfRange:
        return "IndexOutOfRange";
    case ContinuumStatus::InvalidMaterial:
        return "InvalidMaterial";
    case ContinuumStatus::DegenerateElement:
        return "DegenerateElement";
    case ContinuumStatus::InvertedElement:
        return "InvertedElement";
    case ContinuumStatus::Unconstrained:
        return "Unconstrained";
    case ContinuumStatus::SolveFailed:
        return "SolveFailed";
    case ContinuumStatus::InvalidArgument:
        return "InvalidArgument";
    }
    return "Unknown";
}
}
