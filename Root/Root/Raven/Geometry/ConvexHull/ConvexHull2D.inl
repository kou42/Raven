#pragma once
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Core/InputNormalization.h"
#include <algorithm>
#include <numeric>

namespace Raven::geometry
{
namespace detail
{
// 辞書式（x, y）に並べ、座標が一致する点は添字最小の 1 点だけを残した添字列を返します。
template<std::floating_point T>
std::vector<std::uint32_t> SortUniquePoints2D(std::span<const Raven::math::Vector<T, 2>> points)
{
    std::vector<std::uint32_t> order(points.size());
    std::iota(order.begin(), order.end(), 0u);
    const auto less = [&points](std::uint32_t a, std::uint32_t b)
    {
        if (points[a][0] != points[b][0])
        {
            return points[a][0] < points[b][0];
        }
        if (points[a][1] != points[b][1])
        {
            return points[a][1] < points[b][1];
        }
        return a < b;
    };
    std::sort(order.begin(), order.end(), less);
    std::vector<std::uint32_t> unique;
    unique.reserve(order.size());
    for (const std::uint32_t index : order)
    {
        // 同じ座標の中では添字の昇順に並んでいるので、最初の 1 点が添字最小の代表です。
        if (unique.empty() == false && points[unique.back()] == points[index])
        {
            continue;
        }
        unique.push_back(index);
    }
    return unique;
}
}

template<std::floating_point T>
GeometryResult<ConvexHull2DResult> ComputeConvexHull2D(std::span<const Raven::math::Vector<T, 2>> points, const ConvexHull2DOptions& options)
{
    const auto validation = ValidateFinitePoints<T, 2>(points);
    if (validation.HasValue() == false)
    {
        return MakeGeometryError(validation.GetError());
    }

    ConvexHull2DResult result;
    const std::vector<std::uint32_t> sorted = detail::SortUniquePoints2D<T>(points);
    if (sorted.empty() == true)
    {
        return result;
    }
    if (sorted.size() == 1)
    {
        result.m_Dimension = HullDimension::Point;
        result.m_Vertices.push_back(sorted.front());
        return result;
    }

    // 全点共線かを、辞書式の最小点・最大点を通る直線に対して厳密に判定します。
    const auto& first = points[sorted.front()];
    const auto& last = points[sorted.back()];
    bool isCollinear = true;
    for (const std::uint32_t index : sorted)
    {
        if (ExactOrient2D<T>(first, last, points[index]) != 0)
        {
            isCollinear = false;
            break;
        }
    }
    if (isCollinear == true)
    {
        // 共線点は辞書式順がそのまま直線上の順です。
        result.m_Dimension = HullDimension::Segment;
        if (options.m_IncludeCollinearBoundaryPoints == true)
        {
            result.m_Vertices = sorted;
        }
        else
        {
            result.m_Vertices = {sorted.front(), sorted.back()};
        }
        return result;
    }

    // Monotone Chain: 下側の鎖を左から右へ、上側の鎖を右から左へ作ります。右折（< 0）は常に取り除き、
    // 共線（== 0）は角だけを返す設定では取り除き、境界の共線点を含める設定では残します。
    // 全点共線の場合は上で処理済みなので、ここでは下側・上側の鎖がそれぞれ両端以外の点を正しく選びます。
    const bool shouldKeepCollinear = options.m_IncludeCollinearBoundaryPoints;
    const auto shouldPop = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c)
    {
        const int orientation = ExactOrient2D<T>(points[a], points[b], points[c]);
        return shouldKeepCollinear == true ? orientation < 0 : orientation <= 0;
    };
    std::vector<std::uint32_t> hull;
    hull.reserve(sorted.size() * 2);
    for (const std::uint32_t index : sorted)
    {
        while (hull.size() >= 2 && shouldPop(hull[hull.size() - 2], hull.back(), index) == true)
        {
            hull.pop_back();
        }
        hull.push_back(index);
    }
    const std::size_t lowerSize = hull.size();
    // 下側の鎖に入った点（始点を除く）は上側の鎖では辿りません。x が最大の縦の辺上の点は辞書式順で下側の鎖の末尾に
    // 下から順に入っており、上側で逆向きに辿り直すと同じ点を一時的にもう一度積むことになるためです
    // （その点はより左の点を処理する時点で取り除かれますが、同じ点が 2 回現れる中間状態を作らないようにしています）。
    std::vector<bool> isInLower(points.size(), false);
    for (std::size_t i = 1; i < lowerSize; ++i)
    {
        isInLower[hull[i]] = true;
    }
    for (std::size_t i = sorted.size() - 1; i-- > 0;)
    {
        const std::uint32_t index = sorted[i];
        if (isInLower[index] == true)
        {
            continue;
        }
        while (hull.size() > lowerSize && shouldPop(hull[hull.size() - 2], hull.back(), index) == true)
        {
            hull.pop_back();
        }
        hull.push_back(index);
    }
    // 最後に追加した点は始点（辞書式最小）と同じなので取り除きます。
    hull.pop_back();
    result.m_Dimension = HullDimension::Polygon;
    result.m_Vertices = std::move(hull);
    return result;
}
}
