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

bool LabRegion::Contains(const math::DVec2& position) const
{
    return position.x >= m_Minimum.x && position.y >= m_Minimum.y
        && position.x <= m_Maximum.x && position.y <= m_Maximum.y;
}

const char* ToString(LabTeam team)
{
    switch (team)
    {
    case LabTeam::None:
        return "None";
    case LabTeam::A:
        return "A";
    case LabTeam::B:
        return "B";
    }
    return "Unknown";
}

const char* ToString(LabGeometryMethod method)
{
    switch (method)
    {
    case LabGeometryMethod::BowyerWatson:
        return "Bowyer-Watson";
    case LabGeometryMethod::LawsonFlip:
        return "Lawson flip";
    case LabGeometryMethod::DivideConquer:
        return "Divide and conquer";
    case LabGeometryMethod::BruteForceVoronoi:
        return "Brute force Voronoi";
    case LabGeometryMethod::FortuneVoronoi:
        return "Fortune (approximate)";
    }
    return "Unknown";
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
    case LabCommandType::SetTeam:
        return "Set team";
    case LabCommandType::SetRegion:
        return "Set region";
    case LabCommandType::SetMethod:
        return "Set method";
    case LabCommandType::LoadExample:
        return "Load example";
    case LabCommandType::Reset:
        return "Reset";
    case LabCommandType::ReplaceInput:
        return "Replace input";
    }
    return "Unknown";
}

}
