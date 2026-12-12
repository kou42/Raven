#pragma once
#include "Raven/Geometry/Core/InputNormalization.h"
#include <algorithm>
#include <numeric>

namespace Raven::geometry
{
template<std::floating_point T, std::size_t N>
    requires(N == 2 || N == 3)
GeometryResult<std::vector<FaceCandidatePair>> FindSelfIntersectionCandidates(
    std::span<const Raven::math::Vector<T, N>> positions, const PolygonList& polygons, const SelfIntersectionCandidateOptions& options)
{
    const auto finite = ValidateFinitePoints<T, N>(positions);
    if (finite.HasValue() == false)
    {
        return MakeGeometryError(finite.GetError());
    }
    const auto validation = ValidatePolygonList(polygons, static_cast<std::uint32_t>(positions.size()));
    if (validation.HasValue() == false)
    {
        return MakeGeometryError(validation.GetError());
    }

    const std::uint32_t faceCount = polygons.GetFaceCount();
    std::vector<AxisAlignedBounds<T, N>> bounds(faceCount);
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        const auto vertices = polygons.GetFace(face);
        AxisAlignedBounds<T, N> box{positions[vertices[0]], positions[vertices[0]]};
        for (const std::uint32_t vertex : vertices)
        {
            for (std::size_t axis = 0; axis < N; ++axis)
            {
                box.m_Min[axis] = std::min(box.m_Min[axis], positions[vertex][axis]);
                box.m_Max[axis] = std::max(box.m_Max[axis], positions[vertex][axis]);
            }
        }
        bounds[face] = box;
    }

    // x の最小値で並べ、x 区間が重なる範囲だけを残りの軸で比較します（sort-and-sweep）。
    std::vector<std::uint32_t> order(faceCount);
    std::iota(order.begin(), order.end(), 0u);
    std::sort(order.begin(), order.end(), [&bounds](std::uint32_t a, std::uint32_t b)
    {
        if (bounds[a].m_Min[0] != bounds[b].m_Min[0])
        {
            return bounds[a].m_Min[0] < bounds[b].m_Min[0];
        }
        return a < b;
    });

    std::vector<FaceCandidatePair> pairs;
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        const std::uint32_t a = order[i];
        for (std::size_t j = i + 1; j < order.size(); ++j)
        {
            const std::uint32_t b = order[j];
            if (bounds[b].m_Min[0] > bounds[a].m_Max[0])
            {
                break;
            }
            bool isOverlapping = true;
            for (std::size_t axis = 1; axis < N; ++axis)
            {
                if (bounds[a].m_Max[axis] < bounds[b].m_Min[axis] || bounds[b].m_Max[axis] < bounds[a].m_Min[axis])
                {
                    isOverlapping = false;
                    break;
                }
            }
            if (isOverlapping == false)
            {
                continue;
            }
            std::uint32_t shared = 0;
            for (const std::uint32_t va : polygons.GetFace(a))
            {
                for (const std::uint32_t vb : polygons.GetFace(b))
                {
                    if (va == vb)
                    {
                        ++shared;
                    }
                }
            }
            if (shared != 0 && options.m_IncludeFacesSharingVertex == false)
            {
                continue;
            }
            pairs.push_back(FaceCandidatePair{FaceIndex{std::min(a, b)}, FaceIndex{std::max(a, b)}, shared});
        }
    }
    std::sort(pairs.begin(), pairs.end(), [](const FaceCandidatePair& x, const FaceCandidatePair& y)
    {
        if (x.m_First != y.m_First)
        {
            return x.m_First < y.m_First;
        }
        return x.m_Second < y.m_Second;
    });
    return pairs;
}
}
