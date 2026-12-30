#include "Raven/Lab/Geometry/GeometryLabInput.h"

namespace Raven::lab
{

std::vector<math::DVec2> GetLabRegionPolygon(const LabRegion& region)
{
    return
    {
        region.m_Minimum,
        math::DVec2(region.m_Maximum.x, region.m_Minimum.y),
        region.m_Maximum,
        math::DVec2(region.m_Minimum.x, region.m_Maximum.y)
    };
}

}
