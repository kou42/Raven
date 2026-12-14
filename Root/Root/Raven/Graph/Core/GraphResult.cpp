#include "Raven/Graph/Core/GraphResult.h"

namespace Raven::graph
{
GraphFailure MakeGraphError(GraphStatus status, std::uint64_t element) noexcept
{
    return GraphFailure{GraphError{status, element}};
}

GraphFailure MakeGraphError(const GraphError& error) noexcept
{
    return GraphFailure{error};
}

std::string_view GetGraphStatusName(GraphStatus status) noexcept
{
    switch (status)
    {
    case GraphStatus::Success:
        return "Success";
    case GraphStatus::InvalidVertex:
        return "InvalidVertex";
    case GraphStatus::InvalidDirection:
        return "InvalidDirection";
    case GraphStatus::InvalidConnectivity:
        return "InvalidConnectivity";
    case GraphStatus::DuplicateVertexId:
        return "DuplicateVertexId";
    case GraphStatus::CapacityExceeded:
        return "CapacityExceeded";
    case GraphStatus::CycleDetected:
        return "CycleDetected";
    }
    return "Unknown";
}
}
