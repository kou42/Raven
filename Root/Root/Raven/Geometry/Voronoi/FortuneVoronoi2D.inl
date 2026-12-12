#pragma once
#include "Raven/Geometry/Core/InputNormalization.h"

namespace Raven::geometry
{
template<std::floating_point T>
GeometryResult<FortuneVoronoiResult> ComputeFortuneVoronoi2D(std::span<const Raven::math::Vector<T, 2>> sites)
{
    auto normalized = NormalizePoints<T, 2>(sites);
    if (normalized.HasValue() == false)
    {
        return MakeGeometryError(normalized.GetError());
    }
    std::vector<Raven::math::DVec2> unique(normalized->m_Points.size());
    for (std::size_t i = 0; i < unique.size(); ++i)
    {
        unique[i] = Raven::math::DVec2{static_cast<double>(normalized->m_Points[i][0]), static_cast<double>(normalized->m_Points[i][1])};
    }
    FortuneVoronoiResult result = ComputeFortuneVoronoiFromUniqueSites2D(unique);
    result.m_Sites = std::move(unique);
    result.m_InputToSite = std::move(normalized->m_InputToUnique);
    result.m_SiteToInput = std::move(normalized->m_UniqueToInput);
    result.m_DuplicateCount = normalized->m_DuplicateCount;
    result.m_Completeness = normalized->m_Completeness;
    return result;
}
}
