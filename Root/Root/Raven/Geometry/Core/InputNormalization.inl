#pragma once
#include <algorithm>
#include <cmath>
#include <numeric>

namespace Raven::geometry
{
template<std::floating_point T, std::size_t N>
GeometryResult<void> ValidateFinitePoints(std::span<const Raven::math::Vector<T, N>> points)
{
    if (points.size() >= VertexIndex::InvalidValue)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        for (std::size_t axis = 0; axis < N; ++axis)
        {
            if (std::isfinite(points[i][axis]) == false)
            {
                return MakeGeometryError(GeometryStatus::NonFiniteInput, i);
            }
        }
    }
    return {};
}

template<std::floating_point T, std::size_t N>
GeometryResult<AxisAlignedBounds<T, N>> ComputeBounds(std::span<const Raven::math::Vector<T, N>> points)
{
    if (points.empty() == true)
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    const auto validation = ValidateFinitePoints<T, N>(points);
    if (validation.HasValue() == false)
    {
        return MakeGeometryError(validation.GetError());
    }
    AxisAlignedBounds<T, N> bounds{points[0], points[0]};
    for (const auto& point : points)
    {
        for (std::size_t axis = 0; axis < N; ++axis)
        {
            bounds.m_Min[axis] = std::min(bounds.m_Min[axis], point[axis]);
            bounds.m_Max[axis] = std::max(bounds.m_Max[axis], point[axis]);
        }
    }
    return bounds;
}

template<std::floating_point T, std::size_t N>
GeometryResult<NormalizedPointSet<T, N>> NormalizePoints(std::span<const Raven::math::Vector<T, N>> points)
{
    const auto validation = ValidateFinitePoints<T, N>(points);
    if (validation.HasValue() == false)
    {
        return MakeGeometryError(validation.GetError());
    }

    NormalizedPointSet<T, N> result;
    if (points.empty() == true)
    {
        return result;
    }
    result.m_Bounds = *ComputeBounds<T, N>(points);

    // 座標の辞書式順で並べ、等しい点を隣接させます。同じ座標の中では入力順（添字の小さい方が先）に並ぶよう
    // stable_sort を使い、各グループの先頭を初出の点とします。-0 と +0 は < でも == でも等しく扱われます。
    const std::size_t count = points.size();
    std::vector<std::uint32_t> order(count);
    std::iota(order.begin(), order.end(), 0u);
    const auto lexicographicLess = [&points](std::uint32_t a, std::uint32_t b)
    {
        for (std::size_t axis = 0; axis < N; ++axis)
        {
            if (points[a][axis] < points[b][axis])
            {
                return true;
            }
            if (points[b][axis] < points[a][axis])
            {
                return false;
            }
        }
        return false;
    };
    std::stable_sort(order.begin(), order.end(), lexicographicLess);

    // 各入力点に「同じ座標の初出位置」を割り当てます。
    std::vector<std::uint32_t> firstOccurrence(count);
    std::size_t groupBegin = 0;
    for (std::size_t i = 1; i <= count; ++i)
    {
        if (i == count || lexicographicLess(order[groupBegin], order[i]) == true)
        {
            for (std::size_t j = groupBegin; j < i; ++j)
            {
                firstOccurrence[order[j]] = order[groupBegin];
            }
            groupBegin = i;
        }
    }

    // 入力順に走査して、初出の点にだけ新しい番号を与えます。これで一意な点の並びが初出順になり、ソート方式に依存しません。
    result.m_InputToUnique.resize(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (firstOccurrence[i] == i)
        {
            result.m_InputToUnique[i] = VertexIndex{static_cast<std::uint32_t>(result.m_Points.size())};
            result.m_Points.push_back(points[i]);
            result.m_UniqueToInput.push_back(i);
        }
        else
        {
            result.m_InputToUnique[i] = result.m_InputToUnique[firstOccurrence[i]];
        }
    }
    result.m_DuplicateCount = static_cast<std::uint32_t>(count - result.m_Points.size());
    result.m_Completeness = result.m_DuplicateCount == 0 ? Completeness::Complete : Completeness::Partial;
    return result;
}
}
