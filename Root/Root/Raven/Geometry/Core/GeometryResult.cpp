#include "Raven/Geometry/Core/GeometryResult.h"

namespace Raven::geometry
{
GeometryFailure MakeGeometryError(GeometryStatus status, std::uint64_t element)
{
    return GeometryFailure{GeometryError{status, element}};
}

GeometryFailure MakeGeometryError(const GeometryError& error)
{
    return GeometryFailure{error};
}

std::string_view GetGeometryStatusName(GeometryStatus status)
{
    switch (status)
    {
    case GeometryStatus::EmptyInput:
        return "EmptyInput";
    case GeometryStatus::NonFiniteInput:
        return "NonFiniteInput";
    case GeometryStatus::IndexOutOfRange:
        return "IndexOutOfRange";
    case GeometryStatus::DegenerateElement:
        return "DegenerateElement";
    case GeometryStatus::DuplicateElement:
        return "DuplicateElement";
    case GeometryStatus::NonManifoldEdge:
        return "NonManifoldEdge";
    case GeometryStatus::NonManifoldVertex:
        return "NonManifoldVertex";
    case GeometryStatus::InconsistentOrientation:
        return "InconsistentOrientation";
    case GeometryStatus::BrokenConnectivity:
        return "BrokenConnectivity";
    case GeometryStatus::InvalidHandle:
        return "InvalidHandle";
    case GeometryStatus::CapacityExceeded:
        return "CapacityExceeded";
    case GeometryStatus::InvalidArgument:
        return "InvalidArgument";
    }
    return "Unknown";
}
}
