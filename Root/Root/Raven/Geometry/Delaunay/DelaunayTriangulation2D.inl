#pragma once
#include "Raven/Geometry/Core/InputNormalization.h"
#include "Raven/Math/MathBit.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include "Raven/Math/Random/RandomEngine.h"
#include "Raven/Math/Random/Shuffle.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace Raven::geometry
{
namespace detail
{
constexpr int DelaunayNextIndex(int i)
{
    return (i + 1) % 3;
}

constexpr int DelaunayPreviousIndex(int i)
{
    return (i + 2) % 3;
}

template<std::floating_point T>
Raven::math::DenseVector<double, 2> ToPredicatePoint(const Raven::math::Vector<T, 2>& point)
{
    return Raven::math::DenseVector<double, 2>{static_cast<double>(point[0]), static_cast<double>(point[1])};
}

// 辞書式（x, 次に y）の順序です。同一直線上の点を直線に沿って並べるのにも使います（直線が縦なら y の順になります）。
template<std::floating_point T>
bool IsLexicographicallyLess(const Raven::math::Vector<T, 2>& lhs, const Raven::math::Vector<T, 2>& rhs)
{
    if (lhs[0] != rhs[0])
    {
        return lhs[0] < rhs[0];
    }
    return lhs[1] < rhs[1];
}

template<std::floating_point T>
bool AreSamePoint(const Raven::math::Vector<T, 2>& lhs, const Raven::math::Vector<T, 2>& rhs)
{
    return lhs[0] == rhs[0] && lhs[1] == rhs[1];
}

// 統計を取らない述語です（const な検査関数用）。入力は有限値が前提です。
template<std::floating_point T>
int PlainOrient(const Raven::math::Vector<T, 2>& a, const Raven::math::Vector<T, 2>& b, const Raven::math::Vector<T, 2>& c)
{
    return Raven::math::Orient2DSign(ToPredicatePoint(a), ToPredicatePoint(b), ToPredicatePoint(c));
}

template<std::floating_point T>
int PlainInCircle(const Raven::math::Vector<T, 2>& a, const Raven::math::Vector<T, 2>& b, const Raven::math::Vector<T, 2>& c, const Raven::math::Vector<T, 2>& d)
{
    return Raven::math::InCircleSign(ToPredicatePoint(a), ToPredicatePoint(b), ToPredicatePoint(c), ToPredicatePoint(d));
}

template<std::floating_point T>
bool IsFinitePoint(const Raven::math::Vector<T, 2>& point)
{
    return std::isfinite(point[0]) == true && std::isfinite(point[1]) == true;
}
}

template<std::floating_point T>
DelaunayTriangulation2D<T>::DelaunayTriangulation2D(DelaunayInsertionMethod method) : m_Method(method)
{
}

template<std::floating_point T>
int DelaunayTriangulation2D<T>::Orient(VertexIndex a, VertexIndex b, const Point& c)
{
    const auto evaluation = Raven::math::EvaluateOrient2D(detail::ToPredicatePoint(m_Points[a.m_Value]), detail::ToPredicatePoint(m_Points[b.m_Value]), detail::ToPredicatePoint(c));
    ++m_Statistics.m_Orient2DTests;
    if (evaluation.has_value() == false)
    {
        return 0;
    }
    if (evaluation->m_Stage != Raven::math::PredicateStage::StaticFilter)
    {
        ++m_Statistics.m_Orient2DFallbacks;
    }
    return static_cast<int>(evaluation->m_Sign);
}

template<std::floating_point T>
int DelaunayTriangulation2D<T>::Orient(VertexIndex a, VertexIndex b, VertexIndex c)
{
    return Orient(a, b, m_Points[c.m_Value]);
}

template<std::floating_point T>
int DelaunayTriangulation2D<T>::InCircle(VertexIndex a, VertexIndex b, VertexIndex c, const Point& d)
{
    const auto evaluation = Raven::math::EvaluateInCircle(detail::ToPredicatePoint(m_Points[a.m_Value]), detail::ToPredicatePoint(m_Points[b.m_Value]), detail::ToPredicatePoint(m_Points[c.m_Value]), detail::ToPredicatePoint(d));
    ++m_Statistics.m_InCircleTests;
    if (evaluation.has_value() == false)
    {
        return 0;
    }
    if (evaluation->m_Stage != Raven::math::PredicateStage::StaticFilter)
    {
        ++m_Statistics.m_InCircleFallbacks;
    }
    return static_cast<int>(evaluation->m_Sign);
}

template<std::floating_point T>
bool DelaunayTriangulation2D<T>::IsInConflict(TriangleIndex t, const Point& point)
{
    const int k = m_Connectivity.FindVertex(t, TriangleConnectivity2D::InfiniteVertex);
    if (k < 0)
    {
        return InCircle(m_Connectivity.GetVertex(t, 0), m_Connectivity.GetVertex(t, 1), m_Connectivity.GetVertex(t, 2), point) > 0;
    }
    // ゴースト (a, b, ∞) の「外接円」は、直線 ab の外側（凸包の外）の開半平面と開線分 ab の和です。
    const VertexIndex a = m_Connectivity.GetVertex(t, detail::DelaunayNextIndex(k));
    const VertexIndex b = m_Connectivity.GetVertex(t, detail::DelaunayPreviousIndex(k));
    const int orientation = Orient(a, b, point);
    if (orientation != 0)
    {
        return orientation > 0;
    }
    const Point& pointA = m_Points[a.m_Value];
    const Point& pointB = m_Points[b.m_Value];
    if (detail::IsLexicographicallyLess(pointA, pointB) == true)
    {
        return detail::IsLexicographicallyLess(pointA, point) == true && detail::IsLexicographicallyLess(point, pointB) == true;
    }
    return detail::IsLexicographicallyLess(pointB, point) == true && detail::IsLexicographicallyLess(point, pointA) == true;
}

template<std::floating_point T>
TriangleIndex DelaunayTriangulation2D<T>::Locate(const Point& point)
{
    TriangleIndex t = m_LastTriangle;
    if (m_Connectivity.IsAlive(t) == false)
    {
        t = m_Connectivity.GetVertexTriangle(TriangleConnectivity2D::InfiniteVertex);
    }
    if (m_Connectivity.IsAlive(t) == false)
    {
        ++m_Statistics.m_LinearScanFallbacks;
        return LocateByScan(point);
    }
    if (m_Connectivity.IsGhost(t) == true)
    {
        t = m_Connectivity.GetNeighbor(t, m_Connectivity.FindVertex(t, TriangleConnectivity2D::InfiniteVertex));
    }
    // 可視性歩行（visibility walk）: 点が辺の外側に厳密にある辺を越えて進みます。Delaunay 三角形分割では各三角形を
    // 高々 1 回しか通らずに停止することが知られています（H. Edelsbrunner, "An acyclicity theorem for cell complexes in d
    // dimensions", Combinatorica 10(3), 1990）。調べる辺の開始位置を毎回ずらし、特定の方向への偏りを避けます。
    // 制約辺があると Delaunay でなくなり循環し得るため、上限を超えたら全走査に切り替えます。
    const std::uint32_t limit = m_Connectivity.GetLiveTriangleCount() + 2u;
    for (std::uint32_t step = 0; step <= limit; ++step)
    {
        if (m_Connectivity.IsGhost(t) == true)
        {
            // 凸包の辺を外側へ越えて入ったゴーストです（点はその辺の厳密に外側）。
            return t;
        }
        const int offset = static_cast<int>(m_WalkCounter % 3u);
        ++m_WalkCounter;
        bool hasMoved = false;
        for (int k = 0; k < 3; ++k)
        {
            const int i = (offset + k) % 3;
            const VertexIndex a = m_Connectivity.GetVertex(t, detail::DelaunayNextIndex(i));
            const VertexIndex b = m_Connectivity.GetVertex(t, detail::DelaunayPreviousIndex(i));
            if (Orient(a, b, point) < 0)
            {
                t = m_Connectivity.GetNeighbor(t, i);
                ++m_Statistics.m_WalkSteps;
                hasMoved = true;
                break;
            }
        }
        if (hasMoved == false)
        {
            return t;
        }
    }
    ++m_Statistics.m_LinearScanFallbacks;
    return LocateByScan(point);
}

template<std::floating_point T>
TriangleIndex DelaunayTriangulation2D<T>::LocateByScan(const Point& point)
{
    const std::uint32_t slotCount = m_Connectivity.GetSlotCount();
    for (std::uint32_t slot = 0; slot < slotCount; ++slot)
    {
        const TriangleIndex t{slot};
        if (m_Connectivity.IsAlive(t) == false || m_Connectivity.IsGhost(t) == true)
        {
            continue;
        }
        bool isInside = true;
        for (int i = 0; i < 3 && isInside == true; ++i)
        {
            isInside = Orient(m_Connectivity.GetVertex(t, detail::DelaunayNextIndex(i)), m_Connectivity.GetVertex(t, detail::DelaunayPreviousIndex(i)), point) >= 0;
        }
        if (isInside == true)
        {
            return t;
        }
    }
    for (std::uint32_t slot = 0; slot < slotCount; ++slot)
    {
        const TriangleIndex t{slot};
        if (m_Connectivity.IsAlive(t) == false || m_Connectivity.IsGhost(t) == false)
        {
            continue;
        }
        const int k = m_Connectivity.FindVertex(t, TriangleConnectivity2D::InfiniteVertex);
        if (Orient(m_Connectivity.GetVertex(t, detail::DelaunayNextIndex(k)), m_Connectivity.GetVertex(t, detail::DelaunayPreviousIndex(k)), point) > 0)
        {
            return t;
        }
    }
    return TriangleIndex::Invalid();
}

template<std::floating_point T>
VertexIndex DelaunayTriangulation2D<T>::FindCoincidentVertex(TriangleIndex t, const Point& point) const
{
    for (int i = 0; i < 3; ++i)
    {
        const VertexIndex v = m_Connectivity.GetVertex(t, i);
        if (v != TriangleConnectivity2D::InfiniteVertex && detail::AreSamePoint(m_Points[v.m_Value], point) == true)
        {
            return v;
        }
    }
    return VertexIndex::Invalid();
}

template<std::floating_point T>
std::uint32_t DelaunayTriangulation2D<T>::NextVisitStamp()
{
    if (m_VisitStamps.size() < m_Connectivity.GetSlotCount())
    {
        m_VisitStamps.resize(m_Connectivity.GetSlotCount(), 0u);
    }
    ++m_VisitStamp;
    if (m_VisitStamp == 0)
    {
        std::fill(m_VisitStamps.begin(), m_VisitStamps.end(), 0u);
        m_VisitStamp = 1;
    }
    return m_VisitStamp;
}

template<std::floating_point T>
std::uint64_t DelaunayTriangulation2D<T>::MakeEdgeKey(VertexIndex a, VertexIndex b)
{
    const std::uint32_t low = std::min(a.m_Value, b.m_Value);
    const std::uint32_t high = std::max(a.m_Value, b.m_Value);
    return (static_cast<std::uint64_t>(low) << 32) | static_cast<std::uint64_t>(high);
}

template<std::floating_point T>
GeometryResult<VertexIndex> DelaunayTriangulation2D<T>::ReserveVertex(const Point& point)
{
    if (detail::IsFinitePoint(point) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    if (m_Points.size() >= TriangleConnectivity2D::InfiniteVertex.m_Value)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    const VertexIndex vertex{static_cast<std::uint32_t>(m_Points.size())};
    m_Points.push_back(point);
    m_IsVertexAlive.push_back(0u);
    return vertex;
}

template<std::floating_point T>
GeometryResult<VertexIndex> DelaunayTriangulation2D<T>::InsertPoint(const Point& point)
{
    const auto reserved = ReserveVertex(point);
    if (reserved.HasValue() == false)
    {
        return reserved;
    }
    const auto inserted = InsertReservedVertex(*reserved);
    if (inserted.HasValue() == false)
    {
        // 予約した頂点番号を取り消し、呼び出し前の状態に戻します。
        m_Points.pop_back();
        m_IsVertexAlive.pop_back();
        return MakeGeometryError(inserted.GetError());
    }
    return *reserved;
}

template<std::floating_point T>
GeometryResult<void> DelaunayTriangulation2D<T>::InsertReservedVertex(VertexIndex vertex)
{
    if (vertex.IsValid() == false || vertex.m_Value >= m_Points.size() || m_IsVertexAlive[vertex.m_Value] != 0u)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle, vertex.m_Value);
    }
    GeometryResult<void> inserted = m_Dimension == DelaunayDimension::Triangulated ? InsertIntoTriangulation(vertex) : InsertDegenerate(vertex);
    if (inserted.HasValue() == false)
    {
        return inserted;
    }
    m_IsVertexAlive[vertex.m_Value] = 1u;
    ++m_LiveVertexCount;
    ++m_Statistics.m_Insertions;
    return {};
}

template<std::floating_point T>
GeometryResult<void> DelaunayTriangulation2D<T>::InsertDegenerate(VertexIndex vertex)
{
    const Point& point = m_Points[vertex.m_Value];
    const auto position = std::lower_bound(m_DegenerateVertices.begin(), m_DegenerateVertices.end(), point, [this](VertexIndex lhs, const Point& rhs)
    {
        return detail::IsLexicographicallyLess(m_Points[lhs.m_Value], rhs);
    });
    if (position != m_DegenerateVertices.end() && detail::AreSamePoint(m_Points[position->m_Value], point) == true)
    {
        return MakeGeometryError(GeometryStatus::DuplicateElement, position->m_Value);
    }
    const int orientation = m_DegenerateVertices.size() < 2u ? 0 : Orient(m_DegenerateVertices.front(), m_DegenerateVertices.back(), point);
    if (orientation == 0)
    {
        m_DegenerateVertices.insert(position, vertex);
        m_Dimension = m_DegenerateVertices.size() == 1u ? DelaunayDimension::Point : DelaunayDimension::Collinear;
        return {};
    }
    // 同一直線上の点 p0, ..., pk（直線に沿った順）と直線外の点 c を結ぶ扇形は Delaunay です。三角形 (p_i, p_i+1, c) の外接円と
    // 直線の交点は p_i と p_i+1 だけで、直線上の他の点は弦の外側（円の外）にあるためです。
    std::vector<TriangleVertices> triangles;
    triangles.reserve(m_DegenerateVertices.size() - 1u);
    for (std::size_t i = 0; i + 1u < m_DegenerateVertices.size(); ++i)
    {
        const std::uint32_t a = m_DegenerateVertices[i].m_Value;
        const std::uint32_t b = m_DegenerateVertices[i + 1u].m_Value;
        if (orientation > 0)
        {
            triangles.push_back(TriangleVertices{a, b, vertex.m_Value});
        }
        else
        {
            triangles.push_back(TriangleVertices{b, a, vertex.m_Value});
        }
    }
    auto built = TriangleConnectivity2D::Build(static_cast<std::uint32_t>(m_Points.size()), triangles);
    if (built.HasValue() == false)
    {
        return MakeGeometryError(built.GetError());
    }
    m_Connectivity = std::move(*built);
    m_DegenerateVertices.clear();
    m_Dimension = DelaunayDimension::Triangulated;
    m_LastTriangle = m_Connectivity.GetVertexTriangle(vertex);
    return {};
}

template<std::floating_point T>
GeometryResult<void> DelaunayTriangulation2D<T>::InsertIntoTriangulation(VertexIndex vertex)
{
    const Point& point = m_Points[vertex.m_Value];
    const TriangleIndex start = Locate(point);
    if (m_Connectivity.IsAlive(start) == false)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    const VertexIndex coincident = FindCoincidentVertex(start, point);
    if (coincident.IsValid() == true)
    {
        return MakeGeometryError(GeometryStatus::DuplicateElement, coincident.m_Value);
    }
    m_Connectivity.ReserveVertices(static_cast<std::uint32_t>(m_Points.size()));
    if (m_Method == DelaunayInsertionMethod::LawsonFlip || m_ConstrainedEdges.empty() == false)
    {
        return InsertLawson(vertex, start);
    }
    return InsertBowyerWatson(vertex, start);
}

template<std::floating_point T>
GeometryResult<void> DelaunayTriangulation2D<T>::InsertBowyerWatson(VertexIndex vertex, TriangleIndex start)
{
    const Point& point = m_Points[vertex.m_Value];
    // 衝突する三角形は互いに隣接して連結な集合になり、その和集合は新しい点から見て星形です（厳密な InCircle > 0 の場合）。
    // そのため点を含む三角形から幅優先で隣接をたどれば、全キャビティを集められます。
    const std::uint32_t stamp = NextVisitStamp();
    m_Cavity.clear();
    m_Stack.clear();
    m_Stack.push_back(start);
    m_VisitStamps[start.m_Value] = stamp;
    while (m_Stack.empty() == false)
    {
        const TriangleIndex t = m_Stack.back();
        m_Stack.pop_back();
        m_Cavity.push_back(t);
        for (int i = 0; i < 3; ++i)
        {
            const TriangleIndex n = m_Connectivity.GetNeighbor(t, i);
            if (m_VisitStamps[n.m_Value] == stamp)
            {
                continue;
            }
            m_VisitStamps[n.m_Value] = stamp;
            if (IsInConflict(n, point) == true)
            {
                m_Stack.push_back(n);
            }
        }
    }
    const auto created = m_Connectivity.ReplaceCavity(m_Cavity, vertex);
    if (created.HasValue() == false)
    {
        return MakeGeometryError(created.GetError());
    }
    m_Statistics.m_CavityTriangles += m_Cavity.size();
    m_Statistics.m_MaxCavityTriangles = std::max<std::uint64_t>(m_Statistics.m_MaxCavityTriangles, m_Cavity.size());
    m_LastTriangle = created->front();
    return {};
}

template<std::floating_point T>
GeometryResult<void> DelaunayTriangulation2D<T>::InsertLawson(VertexIndex vertex, TriangleIndex start)
{
    const Point& point = m_Points[vertex.m_Value];
    m_Cavity.clear();
    bool isSplittingConstrainedEdge = false;
    VertexIndex splitA;
    VertexIndex splitB;
    if (m_Connectivity.IsGhost(start) == true)
    {
        // 凸包の外: 点から厳密に見える凸包の辺（のゴースト）は連続した列です。それらを点と結びます。
        const std::uint32_t stamp = NextVisitStamp();
        m_Stack.clear();
        m_Stack.push_back(start);
        m_VisitStamps[start.m_Value] = stamp;
        while (m_Stack.empty() == false)
        {
            const TriangleIndex t = m_Stack.back();
            m_Stack.pop_back();
            m_Cavity.push_back(t);
            for (int i = 0; i < 3; ++i)
            {
                const TriangleIndex n = m_Connectivity.GetNeighbor(t, i);
                if (m_VisitStamps[n.m_Value] == stamp || m_Connectivity.IsGhost(n) == false)
                {
                    continue;
                }
                m_VisitStamps[n.m_Value] = stamp;
                const int k = m_Connectivity.FindVertex(n, TriangleConnectivity2D::InfiniteVertex);
                if (Orient(m_Connectivity.GetVertex(n, detail::DelaunayNextIndex(k)), m_Connectivity.GetVertex(n, detail::DelaunayPreviousIndex(k)), point) > 0)
                {
                    m_Stack.push_back(n);
                }
            }
        }
    }
    else
    {
        // 三角形の内部なら 3 分割、辺の内部なら隣接三角形（凸包の辺ならゴースト）と合わせて 4 分割します。
        m_Cavity.push_back(start);
        for (int i = 0; i < 3; ++i)
        {
            const VertexIndex a = m_Connectivity.GetVertex(start, detail::DelaunayNextIndex(i));
            const VertexIndex b = m_Connectivity.GetVertex(start, detail::DelaunayPreviousIndex(i));
            if (Orient(a, b, point) == 0)
            {
                m_Cavity.push_back(m_Connectivity.GetNeighbor(start, i));
                if (m_ConstrainedEdges.contains(MakeEdgeKey(a, b)) == true)
                {
                    isSplittingConstrainedEdge = true;
                    splitA = a;
                    splitB = b;
                }
                break;
            }
        }
    }
    const auto created = m_Connectivity.ReplaceCavity(m_Cavity, vertex);
    if (created.HasValue() == false)
    {
        return MakeGeometryError(created.GetError());
    }
    if (isSplittingConstrainedEdge == true)
    {
        m_ConstrainedEdges.erase(MakeEdgeKey(splitA, splitB));
        m_ConstrainedEdges.insert(MakeEdgeKey(splitA, vertex));
        m_ConstrainedEdges.insert(MakeEdgeKey(vertex, splitB));
    }
    m_LastTriangle = created->front();
    m_Stack.clear();
    for (const TriangleIndex t : *created)
    {
        if (m_Connectivity.IsGhost(t) == false)
        {
            m_Stack.push_back(t);
        }
    }
    Legalize(m_Stack, vertex);
    return {};
}

template<std::floating_point T>
void DelaunayTriangulation2D<T>::Legalize(std::vector<TriangleIndex>& stack, VertexIndex vertex)
{
    // 新しい点 v を含む三角形の、v の対辺だけを調べれば十分です（挿入による Lawson flip の標準的な性質）。
    // 反転後の 2 三角形はどちらも v を含み、その対辺を再び調べます。
    while (stack.empty() == false)
    {
        const TriangleIndex t = stack.back();
        stack.pop_back();
        if (m_Connectivity.IsAlive(t) == false || m_Connectivity.IsGhost(t) == true)
        {
            continue;
        }
        const int k = m_Connectivity.FindVertex(t, vertex);
        if (k < 0)
        {
            continue;
        }
        const TriangleIndex n = m_Connectivity.GetNeighbor(t, k);
        if (m_Connectivity.IsGhost(n) == true)
        {
            continue;
        }
        const VertexIndex a = m_Connectivity.GetVertex(t, detail::DelaunayNextIndex(k));
        const VertexIndex b = m_Connectivity.GetVertex(t, detail::DelaunayPreviousIndex(k));
        if (m_ConstrainedEdges.empty() == false && m_ConstrainedEdges.contains(MakeEdgeKey(a, b)) == true)
        {
            continue;
        }
        const int j = m_Connectivity.FindNeighbor(n, t);
        const VertexIndex q = m_Connectivity.GetVertex(n, j);
        if (InCircle(vertex, a, b, m_Points[q.m_Value]) > 0)
        {
            if (m_Connectivity.Flip(t, k).HasValue() == true)
            {
                ++m_Statistics.m_Flips;
                stack.push_back(t);
                stack.push_back(n);
            }
        }
    }
}

template<std::floating_point T>
void DelaunayTriangulation2D<T>::LegalizeTriangles(std::vector<TriangleIndex>& stack)
{
    // 一般の Lawson flip です。局所 Delaunay でない内部辺（InCircle > 0）を反転し、変化した 2 三角形を再び調べます。
    // 反転ごとに三角形分割が辞書式に改善されるため停止し、全辺が局所 Delaunay になれば Delaunay 三角形分割です
    // （局所 Delaunay 性で十分という Delaunay の補題）。InCircle > 0 の辺の四辺形は必ず凸なので、反転は常に有効です。
    while (stack.empty() == false)
    {
        const TriangleIndex t = stack.back();
        stack.pop_back();
        if (m_Connectivity.IsAlive(t) == false || m_Connectivity.IsGhost(t) == true)
        {
            continue;
        }
        for (int i = 0; i < 3; ++i)
        {
            const TriangleIndex n = m_Connectivity.GetNeighbor(t, i);
            if (m_Connectivity.IsGhost(n) == true)
            {
                continue;
            }
            const VertexIndex a = m_Connectivity.GetVertex(t, detail::DelaunayNextIndex(i));
            const VertexIndex b = m_Connectivity.GetVertex(t, detail::DelaunayPreviousIndex(i));
            if (m_ConstrainedEdges.empty() == false && m_ConstrainedEdges.contains(MakeEdgeKey(a, b)) == true)
            {
                continue;
            }
            const int j = m_Connectivity.FindNeighbor(n, t);
            const VertexIndex q = m_Connectivity.GetVertex(n, j);
            if (InCircle(m_Connectivity.GetVertex(t, 0), m_Connectivity.GetVertex(t, 1), m_Connectivity.GetVertex(t, 2), m_Points[q.m_Value]) > 0)
            {
                if (m_Connectivity.Flip(t, i).HasValue() == true)
                {
                    ++m_Statistics.m_Flips;
                    stack.push_back(t);
                    stack.push_back(n);
                    break;
                }
            }
        }
    }
}

template<std::floating_point T>
bool DelaunayTriangulation2D<T>::TriangulatePolygonByEars(std::vector<VertexIndex> polygon, std::vector<TriangleVertices>& triangles)
{
    // 反時計回りの単純多角形を耳の切り取りで三角形分割します。耳は「厳密に左折し、他の頂点を閉三角形内に含まない」頂点です。
    // 結果が Delaunay である必要はなく、呼び出し側が Lawson flip で回復します。計算量は最悪 O(k^3)（k は多角形の頂点数）で、
    // 頂点削除の穴（頂点の次数程度、平均 6）に使う前提です。耳が見つからない場合は false を返し、呼び出し側が再構築します。
    if (polygon.size() < 3u)
    {
        return false;
    }
    std::size_t searchStart = 0;
    while (polygon.size() > 3u)
    {
        const std::size_t count = polygon.size();
        bool hasClipped = false;
        for (std::size_t step = 0; step < count; ++step)
        {
            const std::size_t i = (searchStart + step) % count;
            const VertexIndex a = polygon[(i + count - 1u) % count];
            const VertexIndex b = polygon[i];
            const VertexIndex c = polygon[(i + 1u) % count];
            if (Orient(a, b, c) <= 0)
            {
                continue;
            }
            bool isBlocked = false;
            for (std::size_t w = 0; w < count && isBlocked == false; ++w)
            {
                const VertexIndex other = polygon[w];
                if (other == a || other == b || other == c)
                {
                    continue;
                }
                const Point& point = m_Points[other.m_Value];
                isBlocked = Orient(a, b, point) >= 0 && Orient(b, c, point) >= 0 && Orient(c, a, point) >= 0;
            }
            if (isBlocked == true)
            {
                continue;
            }
            triangles.push_back(TriangleVertices{a.m_Value, b.m_Value, c.m_Value});
            polygon.erase(polygon.begin() + static_cast<std::ptrdiff_t>(i));
            // 切り取った耳の両隣が次の耳の候補になりやすいため、その手前から探します。
            searchStart = i == 0 ? 0 : i - 1u;
            hasClipped = true;
            break;
        }
        if (hasClipped == false)
        {
            return false;
        }
    }
    if (Orient(polygon[0], polygon[1], polygon[2]) <= 0)
    {
        return false;
    }
    triangles.push_back(TriangleVertices{polygon[0].m_Value, polygon[1].m_Value, polygon[2].m_Value});
    return true;
}

template<std::floating_point T>
GeometryResult<void> DelaunayTriangulation2D<T>::RemoveFromTriangulation(VertexIndex vertex)
{
    const auto starResult = m_Connectivity.CollectVertexStar(vertex);
    if (starResult.HasValue() == false)
    {
        return MakeGeometryError(starResult.GetError());
    }
    const std::vector<TriangleIndex>& star = *starResult;
    const std::size_t starSize = star.size();

    // 星の境界（リンク）: 星の三角形 t_i = (v, l_i, l_i+1) の v の対辺 (l_i, l_i+1) と、その外側の三角形です。
    struct StarBoundaryEdge
    {
        VertexIndex m_Origin;
        VertexIndex m_Destination;
        TriangleIndex m_Outside;
        int m_OutsideEdge = -1;
    };
    std::vector<StarBoundaryEdge> boundary(starSize);
    std::vector<VertexIndex> link(starSize);
    std::size_t infinitePosition = starSize;
    for (std::size_t i = 0; i < starSize; ++i)
    {
        const TriangleIndex t = star[i];
        const int k = m_Connectivity.FindVertex(t, vertex);
        StarBoundaryEdge& edge = boundary[i];
        edge.m_Origin = m_Connectivity.GetVertex(t, detail::DelaunayNextIndex(k));
        edge.m_Destination = m_Connectivity.GetVertex(t, detail::DelaunayPreviousIndex(k));
        edge.m_Outside = m_Connectivity.GetNeighbor(t, k);
        edge.m_OutsideEdge = m_Connectivity.FindNeighbor(edge.m_Outside, t);
        link[i] = edge.m_Origin;
        if (edge.m_Origin == TriangleConnectivity2D::InfiniteVertex)
        {
            infinitePosition = i;
        }
    }

    // 穴を埋める三角形（実三角形とゴースト）を頂点の組で作ります。構造の変更は、全部そろってからまとめて行います。
    std::vector<TriangleVertices> created;
    bool isLocalRepairPossible = true;
    if (infinitePosition == starSize)
    {
        // 内部の頂点: 穴はリンクの多角形（反時計回り、v から見て星形）です。
        isLocalRepairPossible = TriangulatePolygonByEars(link, created);
    }
    else
    {
        // 凸包上の頂点: リンクを ∞ が最後になるよう回すと、実頂点の鎖 l_0, ..., l_m（v の周りの反時計回り）になります。
        // 削除後の凸包は、この鎖の l_m から l_0 へ向かう凸な部分鎖です。鎖は v から見て角度順に並ぶため、
        // 逆順にたどる Graham 走査で求まります（凸包上の共線点を残すため、厳密に右折する点だけを取り除きます）。
        std::vector<VertexIndex> reversedChain;
        reversedChain.reserve(starSize - 1u);
        for (std::size_t offset = 1; offset < starSize; ++offset)
        {
            reversedChain.push_back(link[(infinitePosition + starSize - offset) % starSize]);
        }
        std::vector<std::size_t> hull;
        for (std::size_t i = 0; i < reversedChain.size(); ++i)
        {
            while (hull.size() >= 2u && Orient(reversedChain[hull[hull.size() - 2u]], reversedChain[hull.back()], reversedChain[i]) < 0)
            {
                hull.pop_back();
            }
            hull.push_back(i);
        }
        for (std::size_t h = 0; h + 1u < hull.size() && isLocalRepairPossible == true; ++h)
        {
            const std::size_t from = hull[h];
            const std::size_t to = hull[h + 1u];
            const VertexIndex hullFrom = reversedChain[from];
            const VertexIndex hullTo = reversedChain[to];
            // 新しい凸包の辺 hullFrom → hullTo（内側が左）の外側にゴースト (hullTo, hullFrom, ∞) を置きます。
            created.push_back(TriangleVertices{hullTo.m_Value, hullFrom.m_Value, TriangleConnectivity2D::InfiniteVertex.m_Value});
            if (to > from + 1u)
            {
                // 凸包の辺とリンクの鎖に挟まれたポケットです。リンクの順（反時計回り）の多角形になります。
                std::vector<VertexIndex> pocket;
                for (std::size_t i = to + 1u; i-- > from;)
                {
                    pocket.push_back(reversedChain[i]);
                }
                isLocalRepairPossible = TriangulatePolygonByEars(std::move(pocket), created);
            }
        }
    }

    // 新しい三角形の向き付き辺を照合します。新しい三角形どうしで逆向きの辺があれば内部辺、なければ星の境界の
    // 同じ向きの辺と一致しなければなりません（星の三角形が持っていた辺を引き継ぐため）。
    struct CreatedEdge
    {
        std::uint32_t m_Origin = 0;
        std::uint32_t m_Destination = 0;
        std::size_t m_Triangle = 0;
        int m_Edge = 0;
    };
    std::vector<CreatedEdge> createdEdges;
    std::vector<std::array<std::size_t, 3>> boundaryMatch;
    const auto lessByEndpoints = [](const CreatedEdge& lhs, const CreatedEdge& rhs)
    {
        if (lhs.m_Origin != rhs.m_Origin)
        {
            return lhs.m_Origin < rhs.m_Origin;
        }
        return lhs.m_Destination < rhs.m_Destination;
    };
    const auto findCreated = [&createdEdges, &lessByEndpoints](std::uint32_t origin, std::uint32_t destination) -> const CreatedEdge*
    {
        CreatedEdge key;
        key.m_Origin = origin;
        key.m_Destination = destination;
        const auto it = std::lower_bound(createdEdges.begin(), createdEdges.end(), key, lessByEndpoints);
        if (it == createdEdges.end() || it->m_Origin != origin || it->m_Destination != destination)
        {
            return nullptr;
        }
        return &*it;
    };
    if (isLocalRepairPossible == true)
    {
        for (std::size_t t = 0; t < created.size(); ++t)
        {
            for (int i = 0; i < 3; ++i)
            {
                CreatedEdge edge;
                edge.m_Origin = created[t][static_cast<std::size_t>(detail::DelaunayNextIndex(i))];
                edge.m_Destination = created[t][static_cast<std::size_t>(detail::DelaunayPreviousIndex(i))];
                edge.m_Triangle = t;
                edge.m_Edge = i;
                createdEdges.push_back(edge);
            }
        }
        std::sort(createdEdges.begin(), createdEdges.end(), lessByEndpoints);
        boundaryMatch.assign(created.size(), std::array<std::size_t, 3>{starSize, starSize, starSize});
        std::size_t matchedCount = 0;
        for (std::size_t e = 0; e < createdEdges.size() && isLocalRepairPossible == true; ++e)
        {
            const CreatedEdge& edge = createdEdges[e];
            if (e > 0 && edge.m_Origin == createdEdges[e - 1u].m_Origin && edge.m_Destination == createdEdges[e - 1u].m_Destination)
            {
                isLocalRepairPossible = false;
                break;
            }
            if (findCreated(edge.m_Destination, edge.m_Origin) != nullptr)
            {
                continue;
            }
            std::size_t found = starSize;
            for (std::size_t b = 0; b < starSize; ++b)
            {
                if (boundary[b].m_Origin.m_Value == edge.m_Origin && boundary[b].m_Destination.m_Value == edge.m_Destination)
                {
                    found = b;
                    break;
                }
            }
            if (found == starSize)
            {
                isLocalRepairPossible = false;
                break;
            }
            boundaryMatch[edge.m_Triangle][static_cast<std::size_t>(edge.m_Edge)] = found;
            ++matchedCount;
        }
        if (matchedCount != starSize)
        {
            isLocalRepairPossible = false;
        }
    }
    if (isLocalRepairPossible == false)
    {
        // 局所的な穴埋めに失敗した場合（耳が見つからない退化配置など）は、残りの頂点から全体を作り直します。
        // 遅いが常に正しい結果になるため、安全側の fallback として残します（回数は統計に記録します）。
        ++m_Statistics.m_RebuildFallbacks;
        RebuildFromLiveVertices();
        return {};
    }

    // 変更: 星を取り除き、新しい三角形を作って隣接をつなぎます。
    for (const TriangleIndex t : star)
    {
        (void)m_Connectivity.DestroyTriangle(t);
    }
    std::vector<TriangleIndex> createdIndices(created.size());
    for (std::size_t t = 0; t < created.size(); ++t)
    {
        const auto made = m_Connectivity.CreateTriangle(VertexIndex{created[t][0]}, VertexIndex{created[t][1]}, VertexIndex{created[t][2]});
        if (made.HasValue() == false)
        {
            // 容量不足（三角形数の上限）は星の三角形数以下の再利用で通常起きませんが、起きた場合も全体を作り直します。
            ++m_Statistics.m_RebuildFallbacks;
            RebuildFromLiveVertices();
            return {};
        }
        createdIndices[t] = *made;
    }
    for (std::size_t t = 0; t < created.size(); ++t)
    {
        const TriangleIndex triangle = createdIndices[t];
        for (int i = 0; i < 3; ++i)
        {
            const std::size_t match = boundaryMatch[t][static_cast<std::size_t>(i)];
            if (match != starSize)
            {
                const StarBoundaryEdge& edge = boundary[match];
                m_Connectivity.SetNeighbor(triangle, i, edge.m_Outside);
                m_Connectivity.SetNeighbor(edge.m_Outside, edge.m_OutsideEdge, triangle);
                continue;
            }
            const std::uint32_t origin = created[t][static_cast<std::size_t>(detail::DelaunayNextIndex(i))];
            const std::uint32_t destination = created[t][static_cast<std::size_t>(detail::DelaunayPreviousIndex(i))];
            const CreatedEdge* pTwin = findCreated(destination, origin);
            m_Connectivity.SetNeighbor(triangle, i, createdIndices[pTwin->m_Triangle]);
        }
        for (int k = 0; k < 3; ++k)
        {
            m_Connectivity.SetVertexTriangle(VertexIndex{created[t][static_cast<std::size_t>(k)]}, triangle);
        }
    }
    m_Connectivity.SetVertexTriangle(vertex, TriangleIndex::Invalid());
    m_LastTriangle = createdIndices.empty() == true ? TriangleIndex::Invalid() : createdIndices.front();

    m_Stack.clear();
    for (const TriangleIndex t : createdIndices)
    {
        if (m_Connectivity.IsGhost(t) == false)
        {
            m_Stack.push_back(t);
        }
    }
    LegalizeTriangles(m_Stack);
    return {};
}

template<std::floating_point T>
void DelaunayTriangulation2D<T>::RebuildFromLiveVertices()
{
    std::vector<VertexIndex> live;
    live.reserve(m_LiveVertexCount);
    for (std::uint32_t v = 0; v < m_Points.size(); ++v)
    {
        if (m_IsVertexAlive[v] != 0u)
        {
            live.push_back(VertexIndex{v});
        }
    }
    m_Connectivity.Clear();
    m_DegenerateVertices.clear();
    m_Dimension = DelaunayDimension::Empty;
    m_LastTriangle = TriangleIndex::Invalid();
    // 再構築中は制約辺の印を外して Bowyer–Watson で作り、作り終えてから残っている辺の印だけを戻します。
    std::unordered_set<std::uint64_t> constrained;
    constrained.swap(m_ConstrainedEdges);
    for (const VertexIndex v : live)
    {
        // 生存頂点は互いに異なる有限の点なので、ここでの挿入は失敗しません。
        if (m_Dimension == DelaunayDimension::Triangulated)
        {
            (void)InsertIntoTriangulation(v);
        }
        else
        {
            (void)InsertDegenerate(v);
        }
    }
    for (const std::uint64_t key : constrained)
    {
        const VertexIndex a{static_cast<std::uint32_t>(key >> 32)};
        const VertexIndex b{static_cast<std::uint32_t>(key & 0xFFFFFFFFu)};
        if (m_Dimension == DelaunayDimension::Triangulated && HasEdge(a, b) == true)
        {
            m_ConstrainedEdges.insert(key);
        }
    }
}

template<std::floating_point T>
void DelaunayTriangulation2D<T>::EnterDegenerateState()
{
    m_Connectivity.Clear();
    m_LastTriangle = TriangleIndex::Invalid();
    // 三角形がなくなると辺もないため、制約辺の印も外します。
    m_ConstrainedEdges.clear();
    m_DegenerateVertices.clear();
    for (std::uint32_t v = 0; v < m_Points.size(); ++v)
    {
        if (m_IsVertexAlive[v] != 0u)
        {
            m_DegenerateVertices.push_back(VertexIndex{v});
        }
    }
    std::sort(m_DegenerateVertices.begin(), m_DegenerateVertices.end(), [this](VertexIndex lhs, VertexIndex rhs)
    {
        return detail::IsLexicographicallyLess(m_Points[lhs.m_Value], m_Points[rhs.m_Value]);
    });
    if (m_DegenerateVertices.empty() == true)
    {
        m_Dimension = DelaunayDimension::Empty;
    }
    else if (m_DegenerateVertices.size() == 1u)
    {
        m_Dimension = DelaunayDimension::Point;
    }
    else
    {
        m_Dimension = DelaunayDimension::Collinear;
    }
}

template<std::floating_point T>
bool DelaunayTriangulation2D<T>::HasConstrainedEdgeAt(VertexIndex vertex) const
{
    for (const std::uint64_t key : m_ConstrainedEdges)
    {
        if (static_cast<std::uint32_t>(key >> 32) == vertex.m_Value || static_cast<std::uint32_t>(key & 0xFFFFFFFFu) == vertex.m_Value)
        {
            return true;
        }
    }
    return false;
}

template<std::floating_point T>
bool DelaunayTriangulation2D<T>::HasEdge(VertexIndex a, VertexIndex b) const
{
    const auto star = m_Connectivity.CollectVertexStar(a);
    if (star.HasValue() == false)
    {
        return false;
    }
    for (const TriangleIndex t : *star)
    {
        if (m_Connectivity.FindVertex(t, b) >= 0)
        {
            return true;
        }
    }
    return false;
}

template<std::floating_point T>
GeometryResult<void> DelaunayTriangulation2D<T>::RemoveVertex(VertexIndex vertex)
{
    if (IsVertexAlive(vertex) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle, vertex.m_Value);
    }
    if (HasConstrainedEdgeAt(vertex) == true)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument, vertex.m_Value);
    }
    if (m_Dimension != DelaunayDimension::Triangulated)
    {
        const auto it = std::find(m_DegenerateVertices.begin(), m_DegenerateVertices.end(), vertex);
        if (it != m_DegenerateVertices.end())
        {
            m_DegenerateVertices.erase(it);
        }
        m_IsVertexAlive[vertex.m_Value] = 0u;
        --m_LiveVertexCount;
        ++m_Statistics.m_Removals;
        EnterDegenerateState();
        return {};
    }
    // 再構築の fallback が生存頂点から作り直せるよう、先に削除済みにします。失敗したら戻します。
    m_IsVertexAlive[vertex.m_Value] = 0u;
    --m_LiveVertexCount;
    const auto removed = RemoveFromTriangulation(vertex);
    if (removed.HasValue() == false)
    {
        m_IsVertexAlive[vertex.m_Value] = 1u;
        ++m_LiveVertexCount;
        return removed;
    }
    ++m_Statistics.m_Removals;
    if (m_Dimension == DelaunayDimension::Triangulated && m_Connectivity.GetLiveRealTriangleCount() == 0u)
    {
        // 残りの頂点がすべて同一直線上になり、三角形がなくなりました。
        EnterDegenerateState();
    }
    return {};
}

template<std::floating_point T>
GeometryResult<void> DelaunayTriangulation2D<T>::MoveVertex(VertexIndex vertex, const Point& point)
{
    if (detail::IsFinitePoint(point) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput, vertex.m_Value);
    }
    if (IsVertexAlive(vertex) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle, vertex.m_Value);
    }
    if (HasConstrainedEdgeAt(vertex) == true)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument, vertex.m_Value);
    }
    if (detail::AreSamePoint(m_Points[vertex.m_Value], point) == true)
    {
        return {};
    }
    // 移動先が他の頂点と一致しないことを、変更前に確かめます（失敗時に何も変更しないため）。
    if (m_Dimension == DelaunayDimension::Triangulated)
    {
        const TriangleIndex t = Locate(point);
        if (m_Connectivity.IsAlive(t) == true)
        {
            const VertexIndex coincident = FindCoincidentVertex(t, point);
            if (coincident.IsValid() == true && coincident != vertex)
            {
                return MakeGeometryError(GeometryStatus::DuplicateElement, coincident.m_Value);
            }
        }
    }
    else
    {
        for (const VertexIndex other : m_DegenerateVertices)
        {
            if (other != vertex && detail::AreSamePoint(m_Points[other.m_Value], point) == true)
            {
                return MakeGeometryError(GeometryStatus::DuplicateElement, other.m_Value);
            }
        }
    }
    const auto removed = RemoveVertex(vertex);
    if (removed.HasValue() == false)
    {
        return removed;
    }
    const Point previous = m_Points[vertex.m_Value];
    m_Points[vertex.m_Value] = point;
    const auto inserted = InsertReservedVertex(vertex);
    if (inserted.HasValue() == false)
    {
        // 重複は事前に除外済みのため通常は起きません。起きた場合も元の位置へ戻して状態を保ちます。
        m_Points[vertex.m_Value] = previous;
        (void)InsertReservedVertex(vertex);
        return inserted;
    }
    ++m_Statistics.m_Moves;
    return {};
}

template<std::floating_point T>
GeometryResult<void> DelaunayTriangulation2D<T>::SetEdgeConstrained(VertexIndex a, VertexIndex b, bool isConstrained)
{
    if (IsVertexAlive(a) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle, a.m_Value);
    }
    if (IsVertexAlive(b) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle, b.m_Value);
    }
    if (a == b || m_Dimension != DelaunayDimension::Triangulated || HasEdge(a, b) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    if (isConstrained == true)
    {
        m_ConstrainedEdges.insert(MakeEdgeKey(a, b));
    }
    else
    {
        m_ConstrainedEdges.erase(MakeEdgeKey(a, b));
    }
    return {};
}

template<std::floating_point T>
bool DelaunayTriangulation2D<T>::IsEdgeConstrained(VertexIndex a, VertexIndex b) const
{
    return m_ConstrainedEdges.contains(MakeEdgeKey(a, b));
}

template<std::floating_point T>
GeometryResult<TriangleIndex> DelaunayTriangulation2D<T>::LocatePoint(const Point& point)
{
    if (detail::IsFinitePoint(point) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    if (m_Dimension != DelaunayDimension::Triangulated)
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    const TriangleIndex t = Locate(point);
    if (m_Connectivity.IsAlive(t) == false)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    return t;
}

template<std::floating_point T>
DelaunayDimension DelaunayTriangulation2D<T>::GetDimension() const
{
    return m_Dimension;
}

template<std::floating_point T>
std::uint32_t DelaunayTriangulation2D<T>::GetVertexCount() const
{
    return m_LiveVertexCount;
}

template<std::floating_point T>
std::uint32_t DelaunayTriangulation2D<T>::GetVertexSlotCount() const
{
    return static_cast<std::uint32_t>(m_Points.size());
}

template<std::floating_point T>
bool DelaunayTriangulation2D<T>::IsVertexAlive(VertexIndex vertex) const
{
    return vertex.IsValid() == true && vertex.m_Value < m_Points.size() && m_IsVertexAlive[vertex.m_Value] != 0u;
}

template<std::floating_point T>
const typename DelaunayTriangulation2D<T>::Point& DelaunayTriangulation2D<T>::GetPoint(VertexIndex vertex) const
{
    return m_Points[vertex.m_Value];
}

template<std::floating_point T>
std::vector<TriangleVertices> DelaunayTriangulation2D<T>::GetTriangles() const
{
    std::vector<TriangleVertices> result;
    if (m_Dimension != DelaunayDimension::Triangulated)
    {
        return result;
    }
    result.reserve(m_Connectivity.GetLiveRealTriangleCount());
    const std::uint32_t slotCount = m_Connectivity.GetSlotCount();
    for (std::uint32_t slot = 0; slot < slotCount; ++slot)
    {
        const TriangleIndex t{slot};
        if (m_Connectivity.IsAlive(t) == false || m_Connectivity.IsGhost(t) == true)
        {
            continue;
        }
        result.push_back(TriangleVertices{m_Connectivity.GetVertex(t, 0).m_Value, m_Connectivity.GetVertex(t, 1).m_Value, m_Connectivity.GetVertex(t, 2).m_Value});
    }
    return result;
}

template<std::floating_point T>
std::vector<std::uint32_t> DelaunayTriangulation2D<T>::GetHullVertices() const
{
    std::vector<std::uint32_t> result;
    if (m_Dimension == DelaunayDimension::Point)
    {
        result.push_back(m_DegenerateVertices.front().m_Value);
        return result;
    }
    if (m_Dimension == DelaunayDimension::Collinear)
    {
        result.push_back(m_DegenerateVertices.front().m_Value);
        result.push_back(m_DegenerateVertices.back().m_Value);
        return result;
    }
    if (m_Dimension != DelaunayDimension::Triangulated)
    {
        return result;
    }
    // ゴースト (q, p, ∞) は凸包の辺 p → q を表します。次の凸包の辺 q → y のゴーストは、辺 (∞, q) を共有する隣接です。
    const TriangleIndex start = m_Connectivity.GetVertexTriangle(TriangleConnectivity2D::InfiniteVertex);
    TriangleIndex ghost = start;
    const std::uint32_t limit = m_Connectivity.GetLiveTriangleCount();
    do
    {
        const int k = m_Connectivity.FindVertex(ghost, TriangleConnectivity2D::InfiniteVertex);
        result.push_back(m_Connectivity.GetVertex(ghost, detail::DelaunayPreviousIndex(k)).m_Value);
        ghost = m_Connectivity.GetNeighbor(ghost, detail::DelaunayPreviousIndex(k));
    } while (ghost != start && result.size() <= limit);
    return result;
}

template<std::floating_point T>
const TriangleConnectivity2D& DelaunayTriangulation2D<T>::GetConnectivity() const
{
    return m_Connectivity;
}

template<std::floating_point T>
const DelaunayStatistics& DelaunayTriangulation2D<T>::GetStatistics() const
{
    return m_Statistics;
}

template<std::floating_point T>
void DelaunayTriangulation2D<T>::ResetStatistics()
{
    m_Statistics = DelaunayStatistics{};
}

template<std::floating_point T>
GeometryResult<void> DelaunayTriangulation2D<T>::Validate() const
{
    if (m_Dimension != DelaunayDimension::Triangulated)
    {
        if (m_Connectivity.GetLiveTriangleCount() != 0u || m_DegenerateVertices.size() != m_LiveVertexCount)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity);
        }
        for (std::size_t i = 0; i < m_DegenerateVertices.size(); ++i)
        {
            const VertexIndex v = m_DegenerateVertices[i];
            if (IsVertexAlive(v) == false)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, v.m_Value);
            }
            if (i > 0 && detail::IsLexicographicallyLess(m_Points[m_DegenerateVertices[i - 1u].m_Value], m_Points[v.m_Value]) == false)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, v.m_Value);
            }
            if (i >= 2u && detail::PlainOrient(m_Points[m_DegenerateVertices.front().m_Value], m_Points[m_DegenerateVertices[1].m_Value], m_Points[v.m_Value]) != 0)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, v.m_Value);
            }
        }
        return {};
    }
    const auto connectivity = ValidateTriangleConnectivity(m_Connectivity);
    if (connectivity.HasValue() == false)
    {
        return connectivity;
    }
    const std::uint32_t slotCount = m_Connectivity.GetSlotCount();
    for (std::uint32_t slot = 0; slot < slotCount; ++slot)
    {
        const TriangleIndex t{slot};
        if (m_Connectivity.IsAlive(t) == false)
        {
            continue;
        }
        for (int i = 0; i < 3; ++i)
        {
            const VertexIndex v = m_Connectivity.GetVertex(t, i);
            if (v != TriangleConnectivity2D::InfiniteVertex && IsVertexAlive(v) == false)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
        }
        if (m_Connectivity.IsGhost(t) == true)
        {
            // 凸包の凸性: 凸包の辺 p → q と次の辺 q → y が右折しないこと。
            const int k = m_Connectivity.FindVertex(t, TriangleConnectivity2D::InfiniteVertex);
            const VertexIndex q = m_Connectivity.GetVertex(t, detail::DelaunayNextIndex(k));
            const VertexIndex p = m_Connectivity.GetVertex(t, detail::DelaunayPreviousIndex(k));
            const TriangleIndex next = m_Connectivity.GetNeighbor(t, detail::DelaunayPreviousIndex(k));
            const int nextK = m_Connectivity.FindVertex(next, TriangleConnectivity2D::InfiniteVertex);
            if (nextK < 0 || m_Connectivity.GetVertex(next, detail::DelaunayPreviousIndex(nextK)) != q)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
            const VertexIndex y = m_Connectivity.GetVertex(next, detail::DelaunayNextIndex(nextK));
            if (detail::PlainOrient(m_Points[p.m_Value], m_Points[q.m_Value], m_Points[y.m_Value]) < 0)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
            continue;
        }
        const Point& a = m_Points[m_Connectivity.GetVertex(t, 0).m_Value];
        const Point& b = m_Points[m_Connectivity.GetVertex(t, 1).m_Value];
        const Point& c = m_Points[m_Connectivity.GetVertex(t, 2).m_Value];
        if (detail::PlainOrient(a, b, c) <= 0)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
        }
        for (int i = 0; i < 3; ++i)
        {
            const TriangleIndex n = m_Connectivity.GetNeighbor(t, i);
            if (m_Connectivity.IsGhost(n) == true)
            {
                continue;
            }
            const VertexIndex edgeA = m_Connectivity.GetVertex(t, detail::DelaunayNextIndex(i));
            const VertexIndex edgeB = m_Connectivity.GetVertex(t, detail::DelaunayPreviousIndex(i));
            if (m_ConstrainedEdges.contains(MakeEdgeKey(edgeA, edgeB)) == true)
            {
                continue;
            }
            const VertexIndex q = m_Connectivity.GetVertex(n, m_Connectivity.FindNeighbor(n, t));
            if (detail::PlainInCircle(a, b, c, m_Points[q.m_Value]) > 0)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
        }
    }
    for (std::uint32_t v = 0; v < m_Points.size(); ++v)
    {
        if (m_IsVertexAlive[v] == 0u)
        {
            continue;
        }
        const TriangleIndex t = m_Connectivity.GetVertexTriangle(VertexIndex{v});
        if (m_Connectivity.IsAlive(t) == false || m_Connectivity.FindVertex(t, VertexIndex{v}) < 0)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, v);
        }
    }
    return {};
}

template<std::floating_point T>
void DelaunayTriangulation2D<T>::Clear()
{
    const DelaunayInsertionMethod method = m_Method;
    *this = DelaunayTriangulation2D(method);
}

template<std::floating_point T>
std::vector<std::uint32_t> ComputeDelaunayInsertionOrder(std::span<const Raven::math::Vector<T, 2>> points, DelaunayInsertionOrder order, std::uint64_t seed)
{
    std::vector<std::uint32_t> result(points.size());
    std::iota(result.begin(), result.end(), 0u);
    if (order == DelaunayInsertionOrder::Input || points.size() < 2u)
    {
        return result;
    }
    Raven::math::Pcg32 engine(seed);
    Raven::math::Shuffle(engine, std::span<std::uint32_t>(result));
    if (order == DelaunayInsertionOrder::Random)
    {
        return result;
    }
    // BRIO: ランダムな列を後ろから半分ずつのラウンドに分けます（最後のラウンドが n/2 個、その前が n/4 個 ...）。
    // 各ラウンド内を Morton 順に並べます。Morton 符号は境界ボックスで正規化した座標を 2^20 段階に量子化したものです
    // （並びの局所性だけに使い、述語には使わないため量子化誤差は結果の正しさに影響しません）。
    double minX = static_cast<double>(points[0][0]);
    double maxX = minX;
    double minY = static_cast<double>(points[0][1]);
    double maxY = minY;
    for (const auto& point : points)
    {
        minX = std::min(minX, static_cast<double>(point[0]));
        maxX = std::max(maxX, static_cast<double>(point[0]));
        minY = std::min(minY, static_cast<double>(point[1]));
        maxY = std::max(maxY, static_cast<double>(point[1]));
    }
    constexpr double QuantizationLevels = 1048575.0;
    const auto quantize = [](double value, double minimum, double maximum) -> std::uint32_t
    {
        const double span = maximum - minimum;
        if (span > 0.0 && std::isfinite(span) == true)
        {
            const double normalized = std::clamp((value - minimum) / span, 0.0, 1.0);
            return static_cast<std::uint32_t>(normalized * QuantizationLevels);
        }
        // 範囲が 0、または差がオーバーフローする場合は、半分ずつに縮めた値で比較します。
        const double halfSpan = maximum * 0.5 - minimum * 0.5;
        if (halfSpan > 0.0)
        {
            const double normalized = std::clamp((value * 0.5 - minimum * 0.5) / halfSpan, 0.0, 1.0);
            return static_cast<std::uint32_t>(normalized * QuantizationLevels);
        }
        return 0u;
    };
    std::vector<std::uint64_t> keys(points.size());
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        keys[i] = Raven::math::MortonEncode2D(quantize(static_cast<double>(points[i][0]), minX, maxX), quantize(static_cast<double>(points[i][1]), minY, maxY));
    }
    std::size_t end = result.size();
    while (end > 0)
    {
        const std::size_t begin = end / 2u;
        std::sort(result.begin() + static_cast<std::ptrdiff_t>(begin), result.begin() + static_cast<std::ptrdiff_t>(end), [&keys](std::uint32_t lhs, std::uint32_t rhs)
        {
            if (keys[lhs] != keys[rhs])
            {
                return keys[lhs] < keys[rhs];
            }
            return lhs < rhs;
        });
        end = begin;
    }
    return result;
}

template<std::floating_point T>
GeometryResult<DelaunayBuildResult<T>> BuildDelaunayTriangulation2D(std::span<const Raven::math::Vector<T, 2>> points, const DelaunayBuildOptions& options)
{
    auto normalized = NormalizePoints<T, 2>(points);
    if (normalized.HasValue() == false)
    {
        return MakeGeometryError(normalized.GetError());
    }
    DelaunayBuildResult<T> result;
    result.m_Triangulation = DelaunayTriangulation2D<T>(options.m_Method);
    for (const auto& point : normalized->m_Points)
    {
        const auto reserved = result.m_Triangulation.ReserveVertex(point);
        if (reserved.HasValue() == false)
        {
            return MakeGeometryError(reserved.GetError());
        }
    }
    const std::vector<std::uint32_t> order = ComputeDelaunayInsertionOrder<T>(normalized->m_Points, options.m_Order, options.m_Seed);
    for (const std::uint32_t index : order)
    {
        const auto inserted = result.m_Triangulation.InsertReservedVertex(VertexIndex{index});
        if (inserted.HasValue() == false)
        {
            return MakeGeometryError(inserted.GetError());
        }
    }
    result.m_InputToVertex = std::move(normalized->m_InputToUnique);
    result.m_VertexToInput = std::move(normalized->m_UniqueToInput);
    result.m_DuplicateCount = normalized->m_DuplicateCount;
    result.m_Completeness = normalized->m_Completeness;
    return result;
}
}
