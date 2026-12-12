#pragma once
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Core/InputNormalization.h"
#include <algorithm>
#include <array>
#include <map>
#include <utility>

namespace Raven::geometry
{
namespace detail
{
// 線分 from → to 上で、近似の符号付き距離 fromDistance, toDistance（異符号）から交点を求めます。
// t は [0, 1] に収め、丸め誤差で線分の外へ出ないようにします。
template<std::floating_point T, std::size_t N>
Raven::math::Vector<T, N> InterpolateCrossing(const Raven::math::Vector<T, N>& from, const Raven::math::Vector<T, N>& to, double fromDistance, double toDistance)
{
    double t = fromDistance / (fromDistance - toDistance);
    t = std::clamp(t, 0.0, 1.0);
    Raven::math::Vector<T, N> point{};
    for (std::size_t axis = 0; axis < N; ++axis)
    {
        const double start = static_cast<double>(from[axis]);
        const double end = static_cast<double>(to[axis]);
        point[axis] = static_cast<T>(start + (end - start) * t);
    }
    return point;
}

template<std::floating_point T>
double ApproximateLineDistance(const Raven::math::Vector<T, 2>& start, const Raven::math::Vector<T, 2>& end, const Raven::math::Vector<T, 2>& point)
{
    const double ux = static_cast<double>(end[0]) - static_cast<double>(start[0]);
    const double uy = static_cast<double>(end[1]) - static_cast<double>(start[1]);
    const double vx = static_cast<double>(point[0]) - static_cast<double>(start[0]);
    const double vy = static_cast<double>(point[1]) - static_cast<double>(start[1]);
    return ux * vy - uy * vx;
}

// 半平面クリッピングの本体です（入力の検証は呼び出し側で済ませます）。
template<std::floating_point T>
std::vector<Raven::math::Vector<T, 2>> ClipConvexPolygonUnchecked(std::span<const Raven::math::Vector<T, 2>> polygon, const Raven::math::Vector<T, 2>& lineStart, const Raven::math::Vector<T, 2>& lineEnd)
{
    using Point = Raven::math::Vector<T, 2>;
    const std::size_t count = polygon.size();
    std::vector<int> sides(count);
    bool hasPositive = false;
    bool hasNegative = false;
    for (std::size_t i = 0; i < count; ++i)
    {
        sides[i] = ExactOrient2D<T>(lineStart, lineEnd, polygon[i]);
        hasPositive = hasPositive || sides[i] > 0;
        hasNegative = hasNegative || sides[i] < 0;
    }
    // 残る側（左側）に厳密に入る頂点がなければ面積は 0 なので空です。
    if (hasPositive == false)
    {
        return {};
    }
    if (hasNegative == false)
    {
        return std::vector<Point>(polygon.begin(), polygon.end());
    }

    std::vector<Point> clipped;
    clipped.reserve(count + 1);
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::size_t next = (i + 1) % count;
        if (sides[i] >= 0)
        {
            clipped.push_back(polygon[i]);
        }
        // 両端が厳密に反対側にあるときだけ交点を作ります。片方が直線上なら、その頂点自体が境界の点です。
        if (sides[i] * sides[next] < 0)
        {
            const double fromDistance = ApproximateLineDistance<T>(lineStart, lineEnd, polygon[i]);
            const double toDistance = ApproximateLineDistance<T>(lineStart, lineEnd, polygon[next]);
            clipped.push_back(InterpolateCrossing<T, 2>(polygon[i], polygon[next], fromDistance, toDistance));
        }
    }
    // 交点の丸めで隣の頂点と完全一致した場合の重複を除きます（巡回の末尾と先頭も比べます）。
    std::vector<Point> result;
    result.reserve(clipped.size());
    for (const Point& point : clipped)
    {
        if (result.empty() == false && result.back() == point)
        {
            continue;
        }
        result.push_back(point);
    }
    while (result.size() > 1 && result.back() == result.front())
    {
        result.pop_back();
    }
    if (result.size() < 3)
    {
        return {};
    }
    return result;
}

template<std::floating_point T>
double ApproximatePlaneValue(const std::array<double, 3>& normal, const Raven::math::Vector<T, 3>& origin, const Raven::math::Vector<T, 3>& point)
{
    return normal[0] * (static_cast<double>(point[0]) - static_cast<double>(origin[0])) + normal[1] * (static_cast<double>(point[1]) - static_cast<double>(origin[1])) + normal[2] * (static_cast<double>(point[2]) - static_cast<double>(origin[2]));
}
}

template<std::floating_point T>
GeometryResult<std::vector<Raven::math::Vector<T, 2>>> ClipConvexPolygonByHalfPlane(
    std::span<const Raven::math::Vector<T, 2>> polygon, const Raven::math::Vector<T, 2>& lineStart, const Raven::math::Vector<T, 2>& lineEnd)
{
    const auto validation = ValidateFinitePoints<T, 2>(polygon);
    if (validation.HasValue() == false)
    {
        return MakeGeometryError(validation.GetError());
    }
    const std::array<Raven::math::Vector<T, 2>, 2> line{lineStart, lineEnd};
    if (ValidateFinitePoints<T, 2>(line).HasValue() == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    if (polygon.size() < 3)
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    if (lineStart == lineEnd)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    return detail::ClipConvexPolygonUnchecked<T>(polygon, lineStart, lineEnd);
}

template<std::floating_point T>
GeometryResult<std::vector<Raven::math::Vector<T, 2>>> ClipConvexPolygonByConvexPolygon(
    std::span<const Raven::math::Vector<T, 2>> polygon, std::span<const Raven::math::Vector<T, 2>> clipper)
{
    const auto validation = ValidateFinitePoints<T, 2>(polygon);
    if (validation.HasValue() == false)
    {
        return MakeGeometryError(validation.GetError());
    }
    if (ValidateFinitePoints<T, 2>(clipper).HasValue() == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    if (polygon.size() < 3 || clipper.size() < 3)
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    // clipper が正の面積（反時計回り）を持つことを、扇形分割のいずれかの三角形が厳密に左回りであることで確認します。
    // 凸な反時計回りの多角形なら扇形の三角形はすべて 0 以上で、少なくとも 1 つは正です。
    bool hasArea = false;
    for (std::size_t i = 1; i + 1 < clipper.size(); ++i)
    {
        hasArea = hasArea || ExactOrient2D<T>(clipper[0], clipper[i], clipper[i + 1]) > 0;
    }
    if (hasArea == false)
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    std::vector<Raven::math::Vector<T, 2>> current(polygon.begin(), polygon.end());
    for (std::size_t i = 0; i < clipper.size() && current.empty() == false; ++i)
    {
        const auto& start = clipper[i];
        const auto& end = clipper[(i + 1) % clipper.size()];
        // clipper に連続する重複頂点があれば、その辺は半平面を定めないので飛ばします。
        if (start == end)
        {
            continue;
        }
        current = detail::ClipConvexPolygonUnchecked<T>(current, start, end);
    }
    return current;
}

template<std::floating_point T>
GeometryResult<ConvexPolyhedronClipResult<T>> ClipConvexPolyhedron(
    const ConvexPolyhedron<T>& polyhedron, const Raven::math::Vector<T, 3>& a, const Raven::math::Vector<T, 3>& b, const Raven::math::Vector<T, 3>& c)
{
    using Point = Raven::math::Vector<T, 3>;
    const auto validation = ValidateFinitePoints<T, 3>(polyhedron.m_Vertices);
    if (validation.HasValue() == false)
    {
        return MakeGeometryError(validation.GetError());
    }
    const std::array<Point, 3> plane{a, b, c};
    if (ValidateFinitePoints<T, 3>(plane).HasValue() == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    const std::uint32_t vertexCount = static_cast<std::uint32_t>(polyhedron.m_Vertices.size());
    const auto faceValidation = ValidatePolygonList(polyhedron.m_Faces, vertexCount);
    if (faceValidation.HasValue() == false)
    {
        return MakeGeometryError(faceValidation.GetError());
    }
    if (AreCollinear3D<T>(a, b, c) == true)
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }

    ConvexPolyhedronClipResult<T> result;
    std::vector<int> sides(vertexCount);
    bool hasPositive = false;
    bool hasNegative = false;
    // どの面にも使われない頂点は形状に影響しないので、切断の要否の判定から除きます（出力からも除かれます）。
    std::vector<bool> isReferenced(vertexCount, false);
    for (const std::uint32_t vertex : polyhedron.m_Faces.m_Indices)
    {
        isReferenced[vertex] = true;
    }
    for (std::uint32_t v = 0; v < vertexCount; ++v)
    {
        sides[v] = ExactOrient3D<T>(a, b, c, polyhedron.m_Vertices[v]);
        if (isReferenced[v] == true)
        {
            hasPositive = hasPositive || sides[v] > 0;
            hasNegative = hasNegative || sides[v] < 0;
        }
    }
    const std::uint32_t faceCount = polyhedron.m_Faces.GetFaceCount();
    if (hasPositive == false)
    {
        // 切り落とす側に頂点がないので、入力をそのまま返します。
        result.m_Polyhedron = polyhedron;
        result.m_FaceSource.resize(faceCount);
        result.m_VertexSource.resize(vertexCount);
        for (std::uint32_t f = 0; f < faceCount; ++f)
        {
            result.m_FaceSource[f] = f;
        }
        for (std::uint32_t v = 0; v < vertexCount; ++v)
        {
            result.m_VertexSource[v] = v;
        }
        return result;
    }
    if (hasNegative == false)
    {
        // 残る側に厳密に入る頂点がなければ体積 0（平面に接するだけ、または全体が切り落とされる）なので空です。
        return result;
    }

    // 頂点の作業用の番号: 入力の頂点 v はそのまま v、辺の交点は vertexCount 以降に作成順で割り当てます。
    const std::array<double, 3> normal = [&]()
    {
        const double ux = static_cast<double>(b[0]) - static_cast<double>(a[0]);
        const double uy = static_cast<double>(b[1]) - static_cast<double>(a[1]);
        const double uz = static_cast<double>(b[2]) - static_cast<double>(a[2]);
        const double vx = static_cast<double>(c[0]) - static_cast<double>(a[0]);
        const double vy = static_cast<double>(c[1]) - static_cast<double>(a[1]);
        const double vz = static_cast<double>(c[2]) - static_cast<double>(a[2]);
        return std::array<double, 3>{uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
    }();
    std::vector<Point> workPositions(polyhedron.m_Vertices.begin(), polyhedron.m_Vertices.end());
    std::vector<bool> isOnPlane(vertexCount);
    for (std::uint32_t v = 0; v < vertexCount; ++v)
    {
        isOnPlane[v] = sides[v] == 0;
    }
    // 同じ辺の交点を両側の面で共有するため、辺（頂点の組）から交点の番号を引ける表を持ちます。std::map は順序が決定的です。
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t> crossings;
    const auto crossingVertex = [&](std::uint32_t from, std::uint32_t to)
    {
        const auto key = std::make_pair(std::min(from, to), std::max(from, to));
        const auto found = crossings.find(key);
        if (found != crossings.end())
        {
            return found->second;
        }
        // 交点は辺の向きによらず同じ座標になるよう、常に番号の小さい頂点から計算します。
        const Point& low = polyhedron.m_Vertices[key.first];
        const Point& high = polyhedron.m_Vertices[key.second];
        const double lowDistance = detail::ApproximatePlaneValue<T>(normal, a, low);
        const double highDistance = detail::ApproximatePlaneValue<T>(normal, a, high);
        const std::uint32_t created = static_cast<std::uint32_t>(workPositions.size());
        workPositions.push_back(detail::InterpolateCrossing<T, 3>(low, high, lowDistance, highDistance));
        isOnPlane.push_back(true);
        crossings.emplace(key, created);
        return created;
    };

    PolygonList workFaces;
    std::vector<std::uint32_t> clippedFace;
    for (std::uint32_t f = 0; f < faceCount; ++f)
    {
        const auto face = polyhedron.m_Faces.GetFace(f);
        clippedFace.clear();
        bool hadPositive = false;
        bool hasOffPlane = false;
        for (std::size_t i = 0; i < face.size(); ++i)
        {
            const std::uint32_t current = face[i];
            const std::uint32_t next = face[(i + 1) % face.size()];
            hadPositive = hadPositive || sides[current] > 0;
            if (sides[current] <= 0)
            {
                clippedFace.push_back(current);
                hasOffPlane = hasOffPlane || sides[current] < 0;
            }
            if (sides[current] * sides[next] < 0)
            {
                clippedFace.push_back(crossingVertex(current, next));
            }
        }
        // 頂点数 3 未満、または切断された面の残りがすべて平面上（面積 0）なら、その面は消えます。
        if (clippedFace.size() < 3 || (hadPositive == true && hasOffPlane == false))
        {
            continue;
        }
        workFaces.AddFace(clippedFace);
        result.m_FaceSource.push_back(f);
    }

    // cap 辺: 残った面の辺 P → Q の両端が平面上で、逆向きの辺 Q → P を持つ面が残っていなければ、cap はその辺を Q → P の向きに持ちます。
    // （両側の面が残る平面上の辺は多面体の内部の境界ではないため cap に含めません。）
    std::vector<std::pair<std::uint32_t, std::uint32_t>> directedEdges;
    for (std::uint32_t f = 0; f < workFaces.GetFaceCount(); ++f)
    {
        const auto face = workFaces.GetFace(f);
        for (std::size_t i = 0; i < face.size(); ++i)
        {
            directedEdges.emplace_back(face[i], face[(i + 1) % face.size()]);
        }
    }
    std::sort(directedEdges.begin(), directedEdges.end());
    std::map<std::uint32_t, std::uint32_t> capNext;
    for (const auto& [from, to] : directedEdges)
    {
        if (isOnPlane[from] == false || isOnPlane[to] == false)
        {
            continue;
        }
        if (std::binary_search(directedEdges.begin(), directedEdges.end(), std::make_pair(to, from)) == true)
        {
            continue;
        }
        if (capNext.contains(to) == true)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, to);
        }
        capNext.emplace(to, from);
    }
    if (capNext.size() < 3)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    std::vector<std::uint32_t> cap;
    const std::uint32_t capStart = capNext.begin()->first;
    std::uint32_t capCurrent = capStart;
    do
    {
        cap.push_back(capCurrent);
        const auto found = capNext.find(capCurrent);
        if (found == capNext.end() || cap.size() > capNext.size())
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, capCurrent);
        }
        capCurrent = found->second;
    } while (capCurrent != capStart);
    if (cap.size() != capNext.size())
    {
        // cap 辺が複数の輪に分かれています（凸でない入力）。
        return MakeGeometryError(GeometryStatus::BrokenConnectivity, capStart);
    }
    workFaces.AddFace(cap);
    result.m_FaceSource.push_back(CapFaceSource);
    result.m_HasCap = true;

    // 使われている頂点だけを、作業用の番号順（入力の頂点 → 交点の作成順）に詰めて出力します。
    std::vector<std::uint32_t> remap(workPositions.size(), VertexIndex::InvalidValue);
    for (const std::uint32_t vertex : workFaces.m_Indices)
    {
        remap[vertex] = 0;
    }
    for (std::uint32_t v = 0; v < workPositions.size(); ++v)
    {
        if (remap[v] == VertexIndex::InvalidValue)
        {
            continue;
        }
        remap[v] = static_cast<std::uint32_t>(result.m_Polyhedron.m_Vertices.size());
        result.m_Polyhedron.m_Vertices.push_back(workPositions[v]);
        result.m_VertexSource.push_back(v < vertexCount ? v : VertexIndex::InvalidValue);
    }
    for (std::uint32_t& vertex : workFaces.m_Indices)
    {
        vertex = remap[vertex];
    }
    result.m_Polyhedron.m_Faces = std::move(workFaces);
    return result;
}
}
