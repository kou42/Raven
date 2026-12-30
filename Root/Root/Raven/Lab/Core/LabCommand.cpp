#include "Raven/Lab/Core/LabCommand.h"

#include <algorithm>

namespace Raven::lab
{

const LabPoint* LabInput::Find(LabPointId id) const
{
    const auto point = std::find_if(m_Points.begin(), m_Points.end(),
        [id](const LabPoint& candidate) { return candidate.m_Id == id; });
    return point != m_Points.end() ? &*point : nullptr;
}

const char* ToString(LabCommandType type)
{
    switch (type)
    {
    case LabCommandType::AddPoint:
        return "Add point";
    case LabCommandType::MovePoint:
        return "Move point";
    case LabCommandType::RemovePoint:
        return "Remove point";
    case LabCommandType::Reset:
        return "Reset";
    case LabCommandType::ReplaceInput:
        return "Replace input";
    }
    return "Unknown";
}

}
