#include "Raven/Geometry/Voronoi/VoronoiQueries2D.h"
#include <algorithm>

namespace Raven::geometry
{
std::vector<std::uint32_t> GetVoronoiNeighbors2D(const VoronoiDiagram2D& diagram, std::uint32_t site)
{
    std::vector<std::uint32_t> result;
    if (site >= diagram.m_Cells.size() || diagram.m_Cells[site].m_IsAlive == false)
    {
        return result;
    }
    for (const std::uint32_t edgeIndex : diagram.m_Cells[site].m_Edges)
    {
        const VoronoiEdge2D& edge = diagram.m_Edges[edgeIndex];
        result.push_back(edge.m_SiteA == site ? edge.m_SiteB : edge.m_SiteA);
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

GeometryResult<double> InterpolateNaturalNeighbor2D(const NaturalNeighborCoordinates& coordinates, std::span<const double> values)
{
    double sum = 0.0;
    for (const NaturalNeighborWeight& weight : coordinates.m_Weights)
    {
        if (weight.m_Site.IsValid() == false || weight.m_Site.m_Value >= values.size())
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, weight.m_Site.m_Value);
        }
        sum += weight.m_Weight * values[weight.m_Site.m_Value];
    }
    return sum;
}
}
