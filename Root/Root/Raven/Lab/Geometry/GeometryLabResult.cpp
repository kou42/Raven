#include "Raven/Lab/Geometry/GeometryLabResult.h"

#include <algorithm>

namespace Raven::lab
{

bool GeometryLabResult::HasGeometry() const
{
    return m_Summary.m_Status == LabStatus::Succeeded || m_Summary.m_Status == LabStatus::Partial;
}

const GeometryLabCell* GeometryLabResult::FindCell(LabPointId id) const
{
    const GeometryLabPointLink* pLink = FindLink(id);
    if (pLink == nullptr)
    {
        return nullptr;
    }
    const auto cell = std::find_if(m_Cells.begin(), m_Cells.end(),
        [pLink](const GeometryLabCell& candidate) { return candidate.m_PointId == pLink->m_RepresentativeId; });
    return cell != m_Cells.end() ? &*cell : nullptr;
}

const GeometryLabPointLink* GeometryLabResult::FindLink(LabPointId id) const
{
    const auto link = std::find_if(m_PointLinks.begin(), m_PointLinks.end(),
        [id](const GeometryLabPointLink& candidate) { return candidate.m_PointId == id; });
    return link != m_PointLinks.end() ? &*link : nullptr;
}

}
