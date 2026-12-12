#pragma once
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/InputNormalization.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace Raven::geometry
{
namespace detail
{
// QuickHull の作業用の三角形です。m_Neighbors[i] は辺 (m_Vertices[i], m_Vertices[(i + 1) % 3]) を共有する面です。
struct QuickHullFace
{
    std::array<std::uint32_t, 3> m_Vertices{};
    std::array<std::uint32_t, 3> m_Neighbors{};
    // この面から厳密に見える（Orient3D > 0）未処理の点です。各点は最初に見つかった 1 つの面にだけ属します。
    std::vector<std::uint32_t> m_Conflicts;
    bool m_IsAlive = true;
};

// QuickHull の地平線（可視面と不可視面の境界）の辺です。u → w は可視面での向きです。
struct QuickHullHorizonEdge
{
    std::uint32_t m_From;
    std::uint32_t m_To;
    std::uint32_t m_OutsideFace;
};

template<std::floating_point T>
std::vector<std::uint32_t> SortUniquePoints3D(std::span<const Raven::math::Vector<T, 3>> points)
{
    std::vector<std::uint32_t> order(points.size());
    std::iota(order.begin(), order.end(), 0u);
    std::sort(order.begin(), order.end(), [&points](std::uint32_t a, std::uint32_t b)
    {
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            if (points[a][axis] != points[b][axis])
            {
                return points[a][axis] < points[b][axis];
            }
        }
        return a < b;
    });
    std::vector<std::uint32_t> unique;
    unique.reserve(order.size());
    for (const std::uint32_t index : order)
    {
        if (unique.empty() == false && points[unique.back()] == points[index])
        {
            continue;
        }
        unique.push_back(index);
    }
    return unique;
}

// 近似の外積です（点の選択の目安にだけ使い、判定には使いません）。
template<std::floating_point T>
std::array<double, 3> ApproximateCross(const Raven::math::Vector<T, 3>& origin, const Raven::math::Vector<T, 3>& a, const Raven::math::Vector<T, 3>& b)
{
    const double ux = static_cast<double>(a[0]) - static_cast<double>(origin[0]);
    const double uy = static_cast<double>(a[1]) - static_cast<double>(origin[1]);
    const double uz = static_cast<double>(a[2]) - static_cast<double>(origin[2]);
    const double vx = static_cast<double>(b[0]) - static_cast<double>(origin[0]);
    const double vy = static_cast<double>(b[1]) - static_cast<double>(origin[1]);
    const double vz = static_cast<double>(b[2]) - static_cast<double>(origin[2]);
    return {uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
}

template<std::floating_point T>
double ApproximatePlaneDistance(const std::array<double, 3>& normal, const Raven::math::Vector<T, 3>& origin, const Raven::math::Vector<T, 3>& point)
{
    return normal[0] * (static_cast<double>(point[0]) - static_cast<double>(origin[0])) + normal[1] * (static_cast<double>(point[1]) - static_cast<double>(origin[1])) + normal[2] * (static_cast<double>(point[2]) - static_cast<double>(origin[2]));
}
}

template<std::floating_point T>
GeometryResult<ConvexHull3DResult> ComputeConvexHull3D(std::span<const Raven::math::Vector<T, 3>> points)
{
    const auto validation = ValidateFinitePoints<T, 3>(points);
    if (validation.HasValue() == false)
    {
        return MakeGeometryError(validation.GetError());
    }

    ConvexHull3DResult result;
    const std::vector<std::uint32_t> unique = detail::SortUniquePoints3D<T>(points);
    if (unique.empty() == true)
    {
        return result;
    }
    if (unique.size() == 1)
    {
        result.m_Dimension = HullDimension::Point;
        result.m_Vertices.push_back(unique.front());
        return result;
    }

    // 初期四面体: a, b は辞書式の最小点・最大点（必ず別の点）、c は直線 ab から近似的に最も遠い非共線点、
    // d は平面 abc から近似的に最も遠い非共面点です。非退化性は厳密述語で保証し、近似値は選択の優先度にだけ使います。
    const std::uint32_t a = unique.front();
    const std::uint32_t b = unique.back();
    std::uint32_t c = VertexIndex::InvalidValue;
    double bestArea = -1.0;
    for (const std::uint32_t index : unique)
    {
        if (AreCollinear3D<T>(points[a], points[b], points[index]) == true)
        {
            continue;
        }
        const auto cross = detail::ApproximateCross<T>(points[a], points[b], points[index]);
        const double area = cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2];
        if (area > bestArea)
        {
            bestArea = area;
            c = index;
        }
    }
    if (c == VertexIndex::InvalidValue)
    {
        result.m_Dimension = HullDimension::Segment;
        result.m_Vertices = {a, b};
        return result;
    }

    const auto normal = detail::ApproximateCross<T>(points[a], points[b], points[c]);
    std::uint32_t d = VertexIndex::InvalidValue;
    double bestDistance = -1.0;
    for (const std::uint32_t index : unique)
    {
        if (ExactOrient3D<T>(points[a], points[b], points[c], points[index]) == 0)
        {
            continue;
        }
        const double distance = std::abs(detail::ApproximatePlaneDistance<T>(normal, points[a], points[index]));
        if (distance > bestDistance)
        {
            bestDistance = distance;
            d = index;
        }
    }
    if (d == VertexIndex::InvalidValue)
    {
        // 全点共面: 平面の法線の成分が 0 でない座標軸を落として 2D へ射影します。射影は平面上で単射なので、
        // 2D 凸包の添字がそのまま平面内の凸包になります。落とす軸の候補は近似法線の大きい順に試し、
        // 射影した a, b, c が厳密に非共線であることで確定します。
        std::array<std::size_t, 3> axes{0, 1, 2};
        std::sort(axes.begin(), axes.end(), [&normal](std::size_t x, std::size_t y)
        {
            return std::abs(normal[x]) > std::abs(normal[y]);
        });
        for (const std::size_t drop : axes)
        {
            const std::size_t u = (drop + 1) % 3;
            const std::size_t v = (drop + 2) % 3;
            const auto project = [&](std::uint32_t index)
            {
                return Raven::math::Vector<T, 2>{points[index][u], points[index][v]};
            };
            if (ExactOrient2D<T>(project(a), project(b), project(c)) == 0)
            {
                continue;
            }
            std::vector<Raven::math::Vector<T, 2>> projected(points.size());
            for (std::uint32_t i = 0; i < points.size(); ++i)
            {
                projected[i] = project(i);
            }
            auto planar = ComputeConvexHull2D<T>(projected);
            result.m_Dimension = HullDimension::Polygon;
            result.m_Vertices = std::move(planar->m_Vertices);
            return result;
        }
        // a, b, c は厳密に非共線なので、いずれかの射影は非退化です。ここへは到達しません。
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }

    std::vector<detail::QuickHullFace> faces;
    const std::uint32_t simplex[4] = {a, b, c, d};
    // 四面体の各面を、残りの 1 頂点が内側（Orient3D < 0）になる向きにそろえます。
    const std::array<std::array<std::uint32_t, 4>, 4> simplexFaces{{{0, 1, 2, 3}, {0, 2, 3, 1}, {0, 3, 1, 2}, {1, 3, 2, 0}}};
    for (const auto& face : simplexFaces)
    {
        detail::QuickHullFace hullFace;
        hullFace.m_Vertices = {simplex[face[0]], simplex[face[1]], simplex[face[2]]};
        if (ExactOrient3D<T>(points[hullFace.m_Vertices[0]], points[hullFace.m_Vertices[1]], points[hullFace.m_Vertices[2]], points[simplex[face[3]]]) > 0)
        {
            std::swap(hullFace.m_Vertices[1], hullFace.m_Vertices[2]);
        }
        faces.push_back(std::move(hullFace));
    }
    // 四面体の隣接: 面 f の辺 (u, w) を逆向き (w, u) に持つ面が隣です。
    for (std::uint32_t f = 0; f < 4; ++f)
    {
        for (std::uint32_t edge = 0; edge < 3; ++edge)
        {
            const std::uint32_t u = faces[f].m_Vertices[edge];
            const std::uint32_t w = faces[f].m_Vertices[(edge + 1) % 3];
            for (std::uint32_t g = 0; g < 4; ++g)
            {
                for (std::uint32_t other = 0; other < 3 && g != f; ++other)
                {
                    if (faces[g].m_Vertices[other] == w && faces[g].m_Vertices[(other + 1) % 3] == u)
                    {
                        faces[f].m_Neighbors[edge] = g;
                    }
                }
            }
        }
    }

    const auto seesPoint = [&](const detail::QuickHullFace& face, std::uint32_t point)
    {
        return ExactOrient3D<T>(points[face.m_Vertices[0]], points[face.m_Vertices[1]], points[face.m_Vertices[2]], points[point]) > 0;
    };
    for (const std::uint32_t index : unique)
    {
        if (index == a || index == b || index == c || index == d)
        {
            continue;
        }
        for (auto& face : faces)
        {
            if (seesPoint(face, index) == true)
            {
                face.m_Conflicts.push_back(index);
                break;
            }
        }
    }

    // 面を番号順に走査し、conflict list が空でない生存面から最遠点（目の点）を 1 つずつ追加します。
    // 新しい面は末尾に追加されるので、走査位置より前の生存面に点が割り当てられることはありません。
    std::vector<std::uint32_t> visitStamp;
    std::vector<std::uint32_t> startFace(points.size(), VertexIndex::InvalidValue);
    std::vector<std::uint32_t> visible;
    std::vector<std::uint32_t> stack;
    std::vector<detail::QuickHullHorizonEdge> horizon;
    std::vector<std::uint32_t> orphans;
    std::uint32_t stamp = 0;
    for (std::size_t cursor = 0; cursor < faces.size(); ++cursor)
    {
        if (faces[cursor].m_IsAlive == false || faces[cursor].m_Conflicts.empty() == true)
        {
            continue;
        }
        // 目の点: 面の平面から近似的に最も遠い点（同じ距離なら conflict list で先の点）です。
        const auto& seed = faces[cursor];
        const auto seedNormal = detail::ApproximateCross<T>(points[seed.m_Vertices[0]], points[seed.m_Vertices[1]], points[seed.m_Vertices[2]]);
        std::uint32_t eye = seed.m_Conflicts.front();
        double eyeDistance = -1.0;
        for (const std::uint32_t candidate : seed.m_Conflicts)
        {
            const double distance = detail::ApproximatePlaneDistance<T>(seedNormal, points[seed.m_Vertices[0]], points[candidate]);
            if (distance > eyeDistance)
            {
                eyeDistance = distance;
                eye = candidate;
            }
        }

        // 可視面を深さ優先で集め、可視面と不可視面の境界の辺を地平線として記録します。
        // 凸多面体の外側の点から厳密に見える面の集合は円板状につながっているため、地平線は 1 本の単純閉路です。
        ++stamp;
        visitStamp.resize(faces.size(), 0);
        visible.clear();
        horizon.clear();
        stack.assign(1, static_cast<std::uint32_t>(cursor));
        visitStamp[cursor] = stamp;
        while (stack.empty() == false)
        {
            const std::uint32_t f = stack.back();
            stack.pop_back();
            visible.push_back(f);
            for (std::uint32_t edge = 0; edge < 3; ++edge)
            {
                const std::uint32_t neighbor = faces[f].m_Neighbors[edge];
                if (visitStamp[neighbor] == stamp)
                {
                    continue;
                }
                if (seesPoint(faces[neighbor], eye) == true)
                {
                    visitStamp[neighbor] = stamp;
                    stack.push_back(neighbor);
                }
                else
                {
                    horizon.push_back(detail::QuickHullHorizonEdge{faces[f].m_Vertices[edge], faces[f].m_Vertices[(edge + 1) % 3], neighbor});
                }
            }
        }

        // 地平線の辺ごとに、目の点との三角形を作ります。
        const std::uint32_t firstNew = static_cast<std::uint32_t>(faces.size());
        for (const auto& edge : horizon)
        {
            if (startFace[edge.m_From] != VertexIndex::InvalidValue)
            {
                // 地平線が単純閉路でない（前提が崩れた）場合です。厳密述語の下では起きないはずで、構造を壊さず失敗にします。
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, edge.m_From);
            }
            const std::uint32_t created = static_cast<std::uint32_t>(faces.size());
            detail::QuickHullFace face;
            face.m_Vertices = {edge.m_From, edge.m_To, eye};
            face.m_Neighbors[0] = edge.m_OutsideFace;
            // 不可視側の面の、可視面を指していた隣接を新しい面へ付け替えます。
            auto& outside = faces[edge.m_OutsideFace];
            for (std::uint32_t k = 0; k < 3; ++k)
            {
                if (outside.m_Vertices[k] == edge.m_To && outside.m_Vertices[(k + 1) % 3] == edge.m_From)
                {
                    outside.m_Neighbors[k] = created;
                }
            }
            startFace[edge.m_From] = created;
            faces.push_back(std::move(face));
        }
        // 新しい面同士の隣接: 面 (u, w, eye) の辺 (w, eye) は、w から始まる地平線の面 (w, y, eye) の辺 (eye, w) と共有です。
        for (std::uint32_t f = firstNew; f < faces.size(); ++f)
        {
            const std::uint32_t next = startFace[faces[f].m_Vertices[1]];
            faces[f].m_Neighbors[1] = next;
            faces[next].m_Neighbors[2] = f;
        }
        for (const auto& edge : horizon)
        {
            startFace[edge.m_From] = VertexIndex::InvalidValue;
        }

        // 可視面を削除し、その conflict list の点を新しい面へ割り当て直します（どの新しい面からも見えなければ内側）。
        orphans.clear();
        for (const std::uint32_t f : visible)
        {
            faces[f].m_IsAlive = false;
            for (const std::uint32_t point : faces[f].m_Conflicts)
            {
                if (point != eye)
                {
                    orphans.push_back(point);
                }
            }
            std::vector<std::uint32_t>().swap(faces[f].m_Conflicts);
        }
        for (const std::uint32_t point : orphans)
        {
            for (std::uint32_t f = firstNew; f < faces.size(); ++f)
            {
                if (seesPoint(faces[f], point) == true)
                {
                    faces[f].m_Conflicts.push_back(point);
                    break;
                }
            }
        }
    }

    result.m_Dimension = HullDimension::Polyhedron;
    for (const auto& face : faces)
    {
        if (face.m_IsAlive == true)
        {
            result.m_Triangles.AddFace(face.m_Vertices);
            result.m_Vertices.insert(result.m_Vertices.end(), face.m_Vertices.begin(), face.m_Vertices.end());
        }
    }
    std::sort(result.m_Vertices.begin(), result.m_Vertices.end());
    result.m_Vertices.erase(std::unique(result.m_Vertices.begin(), result.m_Vertices.end()), result.m_Vertices.end());
    return result;
}
}
