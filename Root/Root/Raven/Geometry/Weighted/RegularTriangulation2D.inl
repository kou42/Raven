#pragma once
#include "Raven/Math/Precision/RobustPredicate.h"
#include <algorithm>
#include <cmath>

namespace Raven::geometry
{
namespace detail
{
template<std::floating_point T>
bool IsFiniteWeightedPoint(const Raven::math::Vector<T, 2>& point, T weight)
{
    return std::isfinite(point[0]) == true && std::isfinite(point[1]) == true && std::isfinite(weight) == true;
}
}

template<std::floating_point T>
RegularTriangulation2D<T>::RegularTriangulation2D(const RegularBuildOptions& options) : m_Options(options)
{
}

template<std::floating_point T>
int RegularTriangulation2D<T>::Orient(VertexIndex a, VertexIndex b, const Point& c)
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
int RegularTriangulation2D<T>::Power(VertexIndex a, VertexIndex b, VertexIndex c, const Point& d, T weightD)
{
    const auto evaluation = Raven::math::EvaluatePowerTest2D(
        detail::ToPredicatePoint(m_Points[a.m_Value]), static_cast<double>(m_Weights[a.m_Value]),
        detail::ToPredicatePoint(m_Points[b.m_Value]), static_cast<double>(m_Weights[b.m_Value]),
        detail::ToPredicatePoint(m_Points[c.m_Value]), static_cast<double>(m_Weights[c.m_Value]),
        detail::ToPredicatePoint(d), static_cast<double>(weightD));
    ++m_Statistics.m_PowerTests;
    if (evaluation.has_value() == false)
    {
        return 0;
    }
    if (evaluation->m_Stage != Raven::math::PredicateStage::StaticFilter)
    {
        ++m_Statistics.m_PowerTestFallbacks;
    }
    return static_cast<int>(evaluation->m_Sign);
}

template<std::floating_point T>
int RegularTriangulation2D<T>::Power1D(VertexIndex a, VertexIndex c, const Point& b, T weightB)
{
    const auto evaluation = Raven::math::EvaluatePowerTest1D(
        detail::ToPredicatePoint(m_Points[a.m_Value]), static_cast<double>(m_Weights[a.m_Value]),
        detail::ToPredicatePoint(m_Points[c.m_Value]), static_cast<double>(m_Weights[c.m_Value]),
        detail::ToPredicatePoint(b), static_cast<double>(weightB));
    ++m_Statistics.m_PowerTests;
    if (evaluation.has_value() == false)
    {
        return 0;
    }
    if (evaluation->m_Stage != Raven::math::PredicateStage::StaticFilter)
    {
        ++m_Statistics.m_PowerTestFallbacks;
    }
    return static_cast<int>(evaluation->m_Sign);
}

template<std::floating_point T>
bool RegularTriangulation2D<T>::IsInConflict(TriangleIndex t, const Point& point, T weight)
{
    const int k = m_Connectivity.FindVertex(t, TriangleConnectivity2D::InfiniteVertex);
    if (k < 0)
    {
        return Power(m_Connectivity.GetVertex(t, 0), m_Connectivity.GetVertex(t, 1), m_Connectivity.GetVertex(t, 2), point, weight) > 0;
    }
    // ゴースト (a, b, ∞) は持ち上げた空間では辺 âb̂ を含む鉛直な面です。点が直線 ab の外側に厳密にあればその面より外、
    // 直線上なら持ち上げが直線 âb̂ より厳密に下のときだけ衝突します（開線分 ab 上ではこれが隣の実三角形の判定と一致します）。
    const VertexIndex a = m_Connectivity.GetVertex(t, detail::DelaunayNextIndex(k));
    const VertexIndex b = m_Connectivity.GetVertex(t, detail::DelaunayPreviousIndex(k));
    const int orientation = Orient(a, b, point);
    if (orientation != 0)
    {
        return orientation > 0;
    }
    return Power1D(a, b, point, weight) > 0;
}

template<std::floating_point T>
TriangleIndex RegularTriangulation2D<T>::Locate(const Point& point)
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
    // 可視性歩行です（DelaunayTriangulation2D と同じ）。停止しない場合に備えて上限を設け、超えたら全走査に切り替えます。
    const std::uint32_t limit = m_Connectivity.GetLiveTriangleCount() + 2u;
    for (std::uint32_t step = 0; step <= limit; ++step)
    {
        if (m_Connectivity.IsGhost(t) == true)
        {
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
TriangleIndex RegularTriangulation2D<T>::LocateByScan(const Point& point)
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
std::uint32_t RegularTriangulation2D<T>::NextVisitStamp()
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
std::uint32_t RegularTriangulation2D<T>::NextVertexStamp()
{
    if (m_VertexStamps.size() < m_Points.size())
    {
        m_VertexStamps.resize(m_Points.size(), 0u);
    }
    ++m_VertexStamp;
    if (m_VertexStamp == 0)
    {
        std::fill(m_VertexStamps.begin(), m_VertexStamps.end(), 0u);
        m_VertexStamp = 1;
    }
    return m_VertexStamp;
}

template<std::floating_point T>
void RegularTriangulation2D<T>::HideVertex(VertexIndex vertex)
{
    m_States[vertex.m_Value] = RegularVertexState::Hidden;
    --m_VertexCount;
    ++m_HiddenCount;
    ++m_Statistics.m_HiddenByInsertion;
    if (vertex.m_Value < m_Connectivity.GetVertexRecordCount())
    {
        m_Connectivity.SetVertexTriangle(vertex, TriangleIndex::Invalid());
    }
}

template<std::floating_point T>
GeometryResult<VertexIndex> RegularTriangulation2D<T>::ReserveVertex(const Point& point, T weight)
{
    if (detail::IsFiniteWeightedPoint(point, weight) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    if (m_Points.size() >= TriangleConnectivity2D::InfiniteVertex.m_Value)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    const VertexIndex vertex{static_cast<std::uint32_t>(m_Points.size())};
    m_Points.push_back(point);
    m_Weights.push_back(weight);
    m_States.push_back(RegularVertexState::Reserved);
    return vertex;
}

template<std::floating_point T>
GeometryResult<VertexIndex> RegularTriangulation2D<T>::InsertPoint(const Point& point, T weight)
{
    const auto reserved = ReserveVertex(point, weight);
    if (reserved.HasValue() == false)
    {
        return reserved;
    }
    const auto inserted = InsertReservedVertex(*reserved);
    if (inserted.HasValue() == false)
    {
        m_Points.pop_back();
        m_Weights.pop_back();
        m_States.pop_back();
        return MakeGeometryError(inserted.GetError());
    }
    return *reserved;
}

template<std::floating_point T>
GeometryResult<void> RegularTriangulation2D<T>::InsertReservedVertex(VertexIndex vertex)
{
    if (vertex.IsValid() == false || vertex.m_Value >= m_Points.size() || m_States[vertex.m_Value] != RegularVertexState::Reserved)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle, vertex.m_Value);
    }
    GeometryResult<void> inserted = m_Dimension == DelaunayDimension::Triangulated ? InsertIntoTriangulation(vertex) : InsertDegenerate(vertex);
    if (inserted.HasValue() == false)
    {
        return inserted;
    }
    ++m_Statistics.m_Insertions;
    if (m_States[vertex.m_Value] == RegularVertexState::Hidden)
    {
        ++m_HiddenCount;
        ++m_Statistics.m_HiddenInsertions;
    }
    else
    {
        ++m_VertexCount;
    }
    return {};
}

template<std::floating_point T>
void RegularTriangulation2D<T>::HideDegenerateNeighbors(std::size_t position)
{
    // 直線上の下側凸包（持ち上げた点の下側の折れ線）の更新です。新しい頂点の両隣から順に、持ち上げが隣どうしを結ぶ直線より
    // 厳密に上になった頂点を取り除きます（単調連鎖法と同じ考え方）。
    const VertexIndex vertex = m_DegenerateVertices[position];
    while (position >= 2u)
    {
        const VertexIndex left = m_DegenerateVertices[position - 1u];
        const VertexIndex farLeft = m_DegenerateVertices[position - 2u];
        if (Power1D(farLeft, vertex, m_Points[left.m_Value], m_Weights[left.m_Value]) >= 0)
        {
            break;
        }
        HideVertex(left);
        m_DegenerateVertices.erase(m_DegenerateVertices.begin() + static_cast<std::ptrdiff_t>(position - 1u));
        --position;
    }
    while (position + 2u < m_DegenerateVertices.size())
    {
        const VertexIndex right = m_DegenerateVertices[position + 1u];
        const VertexIndex farRight = m_DegenerateVertices[position + 2u];
        if (Power1D(vertex, farRight, m_Points[right.m_Value], m_Weights[right.m_Value]) >= 0)
        {
            break;
        }
        HideVertex(right);
        m_DegenerateVertices.erase(m_DegenerateVertices.begin() + static_cast<std::ptrdiff_t>(position + 1u));
    }
}

template<std::floating_point T>
GeometryResult<void> RegularTriangulation2D<T>::InsertDegenerate(VertexIndex vertex)
{
    const Point& point = m_Points[vertex.m_Value];
    const T weight = m_Weights[vertex.m_Value];
    const auto found = std::lower_bound(m_DegenerateVertices.begin(), m_DegenerateVertices.end(), point, [this](VertexIndex lhs, const Point& rhs)
    {
        return detail::IsLexicographicallyLess(m_Points[lhs.m_Value], rhs);
    });
    const std::size_t position = static_cast<std::size_t>(found - m_DegenerateVertices.begin());
    if (found != m_DegenerateVertices.end() && detail::AreSamePoint(m_Points[found->m_Value], point) == true)
    {
        const VertexIndex existing = *found;
        if ((weight > m_Weights[existing.m_Value]) == false)
        {
            m_States[vertex.m_Value] = RegularVertexState::Hidden;
            return {};
        }
        // 同じ位置でより重い点は持ち上げが真下にあるため、既存の頂点を置き換えます。両隣が hidden になることがあります。
        HideVertex(existing);
        m_DegenerateVertices[position] = vertex;
        m_States[vertex.m_Value] = RegularVertexState::Vertex;
        HideDegenerateNeighbors(position);
        return {};
    }
    const int orientation = m_DegenerateVertices.size() < 2u ? 0 : Orient(m_DegenerateVertices.front(), m_DegenerateVertices.back(), point);
    if (orientation == 0)
    {
        if (position > 0u && position < m_DegenerateVertices.size())
        {
            // 直線上で両隣の間に入る点は、持ち上げが両隣を結ぶ直線より厳密に下でなければ hidden です。
            if (Power1D(m_DegenerateVertices[position - 1u], m_DegenerateVertices[position], point, weight) <= 0)
            {
                m_States[vertex.m_Value] = RegularVertexState::Hidden;
                return {};
            }
        }
        m_DegenerateVertices.insert(m_DegenerateVertices.begin() + static_cast<std::ptrdiff_t>(position), vertex);
        m_States[vertex.m_Value] = RegularVertexState::Vertex;
        HideDegenerateNeighbors(position);
        m_Dimension = m_DegenerateVertices.size() == 1u ? DelaunayDimension::Point : DelaunayDimension::Collinear;
        return {};
    }
    // 直線上の頂点 p0, ..., pk（hidden を除いた下側の折れ線）と直線外の点 c の三角形分割は扇形しかありません。
    // 直線は新しい点群の凸包の辺になり、その上の下側凸包は 1D の下側の折れ線と同じなので、どの頂点も hidden になりません。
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
    m_States[vertex.m_Value] = RegularVertexState::Vertex;
    m_LastTriangle = m_Connectivity.GetVertexTriangle(vertex);
    return {};
}

template<std::floating_point T>
GeometryResult<void> RegularTriangulation2D<T>::InsertIntoTriangulation(VertexIndex vertex)
{
    const Point& point = m_Points[vertex.m_Value];
    const T weight = m_Weights[vertex.m_Value];
    const TriangleIndex start = Locate(point);
    if (m_Connectivity.IsAlive(start) == false)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    // 歩行がゴーストで止まるのは、点がその凸包の辺の厳密に外側にある場合だけです（凸包の外の点は hidden になりません）。
    // 実三角形で止まった場合、点は閉三角形に含まれ、その位置の持ち上げ面はこの三角形の平面です。
    if (m_Connectivity.IsGhost(start) == false && Power(m_Connectivity.GetVertex(start, 0), m_Connectivity.GetVertex(start, 1), m_Connectivity.GetVertex(start, 2), point, weight) <= 0)
    {
        m_States[vertex.m_Value] = RegularVertexState::Hidden;
        m_LastTriangle = start;
        return {};
    }
    m_Connectivity.ReserveVertices(static_cast<std::uint32_t>(m_Points.size()));
    // 持ち上げた空間で新しい点から見える面（power test > 0）は連結なので、点を含む三角形から隣接をたどって集めます。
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
            if (IsInConflict(n, point, weight) == true)
            {
                m_Stack.push_back(n);
            }
        }
    }
    // キャビティの頂点を集めておき、置換後に境界に残らなかったもの（キャビティの内部の頂点）を hidden にします。
    const std::uint32_t cavityStamp = NextVertexStamp();
    m_CavityVertices.clear();
    for (const TriangleIndex t : m_Cavity)
    {
        for (int i = 0; i < 3; ++i)
        {
            const VertexIndex v = m_Connectivity.GetVertex(t, i);
            if (v != TriangleConnectivity2D::InfiniteVertex && m_VertexStamps[v.m_Value] != cavityStamp)
            {
                m_VertexStamps[v.m_Value] = cavityStamp;
                m_CavityVertices.push_back(v);
            }
        }
    }
    const auto created = m_Connectivity.ReplaceCavity(m_Cavity, vertex);
    if (created.HasValue() == false)
    {
        return MakeGeometryError(created.GetError());
    }
    const std::uint32_t boundaryStamp = NextVertexStamp();
    for (const TriangleIndex t : *created)
    {
        for (int i = 1; i < 3; ++i)
        {
            const VertexIndex v = m_Connectivity.GetVertex(t, i);
            if (v != TriangleConnectivity2D::InfiniteVertex)
            {
                m_VertexStamps[v.m_Value] = boundaryStamp;
            }
        }
    }
    for (const VertexIndex v : m_CavityVertices)
    {
        if (m_VertexStamps[v.m_Value] != boundaryStamp)
        {
            HideVertex(v);
        }
    }
    m_States[vertex.m_Value] = RegularVertexState::Vertex;
    m_Statistics.m_CavityTriangles += m_Cavity.size();
    m_Statistics.m_MaxCavityTriangles = std::max<std::uint64_t>(m_Statistics.m_MaxCavityTriangles, m_Cavity.size());
    m_LastTriangle = created->front();
    return {};
}

template<std::floating_point T>
GeometryResult<void> RegularTriangulation2D<T>::SetWeight(VertexIndex vertex, T weight)
{
    if (vertex.IsValid() == false || vertex.m_Value >= m_Points.size() || m_States[vertex.m_Value] == RegularVertexState::Reserved)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle, vertex.m_Value);
    }
    if (std::isfinite(weight) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput, vertex.m_Value);
    }
    // 全再構築です。失敗時に元へ戻せるよう、新しいオブジェクトに組み立ててから入れ替えます。
    RegularTriangulation2D rebuilt(m_Options);
    std::vector<std::uint8_t> isInserted(m_Points.size(), 0u);
    for (std::size_t i = 0; i < m_Points.size(); ++i)
    {
        const T newWeight = i == vertex.m_Value ? weight : m_Weights[i];
        (void)*rebuilt.ReserveVertex(m_Points[i], newWeight);
        isInserted[i] = static_cast<std::uint8_t>(m_States[i] != RegularVertexState::Reserved);
    }
    const std::vector<std::uint32_t> order = ComputeDelaunayInsertionOrder<T>(m_Points, m_Options.m_Order, m_Options.m_Seed);
    for (const std::uint32_t index : order)
    {
        if (isInserted[index] == 0u)
        {
            continue;
        }
        const auto inserted = rebuilt.InsertReservedVertex(VertexIndex{index});
        if (inserted.HasValue() == false)
        {
            return inserted;
        }
    }
    rebuilt.m_Statistics = m_Statistics;
    ++rebuilt.m_Statistics.m_Rebuilds;
    *this = std::move(rebuilt);
    return {};
}

template<std::floating_point T>
GeometryResult<TriangleIndex> RegularTriangulation2D<T>::LocatePoint(const Point& point)
{
    if (std::isfinite(point[0]) == false || std::isfinite(point[1]) == false)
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
DelaunayDimension RegularTriangulation2D<T>::GetDimension() const
{
    return m_Dimension;
}

template<std::floating_point T>
std::uint32_t RegularTriangulation2D<T>::GetVertexCount() const
{
    return m_VertexCount;
}

template<std::floating_point T>
std::uint32_t RegularTriangulation2D<T>::GetHiddenCount() const
{
    return m_HiddenCount;
}

template<std::floating_point T>
std::uint32_t RegularTriangulation2D<T>::GetVertexSlotCount() const
{
    return static_cast<std::uint32_t>(m_Points.size());
}

template<std::floating_point T>
RegularVertexState RegularTriangulation2D<T>::GetVertexState(VertexIndex vertex) const
{
    if (vertex.IsValid() == false || vertex.m_Value >= m_States.size())
    {
        return RegularVertexState::Reserved;
    }
    return m_States[vertex.m_Value];
}

template<std::floating_point T>
const typename RegularTriangulation2D<T>::Point& RegularTriangulation2D<T>::GetPoint(VertexIndex vertex) const
{
    return m_Points[vertex.m_Value];
}

template<std::floating_point T>
T RegularTriangulation2D<T>::GetWeight(VertexIndex vertex) const
{
    return m_Weights[vertex.m_Value];
}

template<std::floating_point T>
std::vector<TriangleVertices> RegularTriangulation2D<T>::GetTriangles() const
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
std::vector<std::uint32_t> RegularTriangulation2D<T>::GetHullVertices() const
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
const std::vector<VertexIndex>& RegularTriangulation2D<T>::GetDegenerateVertices() const
{
    return m_DegenerateVertices;
}

template<std::floating_point T>
std::vector<std::uint32_t> RegularTriangulation2D<T>::GetHiddenVertices() const
{
    std::vector<std::uint32_t> result;
    for (std::uint32_t v = 0; v < m_States.size(); ++v)
    {
        if (m_States[v] == RegularVertexState::Hidden)
        {
            result.push_back(v);
        }
    }
    return result;
}

template<std::floating_point T>
const TriangleConnectivity2D& RegularTriangulation2D<T>::GetConnectivity() const
{
    return m_Connectivity;
}

template<std::floating_point T>
const RegularTriangulationStatistics& RegularTriangulation2D<T>::GetStatistics() const
{
    return m_Statistics;
}

template<std::floating_point T>
void RegularTriangulation2D<T>::ResetStatistics()
{
    m_Statistics = RegularTriangulationStatistics{};
}

template<std::floating_point T>
GeometryResult<void> RegularTriangulation2D<T>::Validate() const
{
    const auto toDense = [this](std::uint32_t v)
    {
        return detail::ToPredicatePoint(m_Points[v]);
    };
    const auto weightOf = [this](std::uint32_t v)
    {
        return static_cast<double>(m_Weights[v]);
    };
    std::uint32_t vertexCount = 0;
    std::uint32_t hiddenCount = 0;
    for (const RegularVertexState state : m_States)
    {
        vertexCount += static_cast<std::uint32_t>(state == RegularVertexState::Vertex);
        hiddenCount += static_cast<std::uint32_t>(state == RegularVertexState::Hidden);
    }
    if (vertexCount != m_VertexCount || hiddenCount != m_HiddenCount)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    if (m_Dimension != DelaunayDimension::Triangulated)
    {
        if (m_Connectivity.GetLiveTriangleCount() != 0u || m_DegenerateVertices.size() != m_VertexCount)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity);
        }
        for (std::size_t i = 0; i < m_DegenerateVertices.size(); ++i)
        {
            const std::uint32_t v = m_DegenerateVertices[i].m_Value;
            if (m_States[v] != RegularVertexState::Vertex)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, v);
            }
            if (i > 0 && detail::IsLexicographicallyLess(m_Points[m_DegenerateVertices[i - 1u].m_Value], m_Points[v]) == false)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, v);
            }
            if (i >= 2u)
            {
                const std::uint32_t first = m_DegenerateVertices.front().m_Value;
                const std::uint32_t left = m_DegenerateVertices[i - 2u].m_Value;
                const std::uint32_t middle = m_DegenerateVertices[i - 1u].m_Value;
                if (detail::PlainOrient(m_Points[first], m_Points[m_DegenerateVertices[1].m_Value], m_Points[v]) != 0)
                {
                    return MakeGeometryError(GeometryStatus::BrokenConnectivity, v);
                }
                if (Raven::math::PowerTestSign1D(toDense(left), weightOf(left), toDense(v), weightOf(v), toDense(middle), weightOf(middle)) < 0)
                {
                    return MakeGeometryError(GeometryStatus::BrokenConnectivity, middle);
                }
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
            if (v != TriangleConnectivity2D::InfiniteVertex && m_States[v.m_Value] != RegularVertexState::Vertex)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
        }
        if (m_Connectivity.IsGhost(t) == true)
        {
            // 凸包の凸性と、凸包の辺上の頂点（直前・直後の凸包の頂点と同一直線上）が直線より厳密に上でないことです。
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
            const int turn = detail::PlainOrient(m_Points[p.m_Value], m_Points[q.m_Value], m_Points[y.m_Value]);
            if (turn < 0)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
            if (turn == 0 && Raven::math::PowerTestSign1D(toDense(p.m_Value), weightOf(p.m_Value), toDense(y.m_Value), weightOf(y.m_Value), toDense(q.m_Value), weightOf(q.m_Value)) < 0)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
            continue;
        }
        const std::uint32_t a = m_Connectivity.GetVertex(t, 0).m_Value;
        const std::uint32_t b = m_Connectivity.GetVertex(t, 1).m_Value;
        const std::uint32_t c = m_Connectivity.GetVertex(t, 2).m_Value;
        if (detail::PlainOrient(m_Points[a], m_Points[b], m_Points[c]) <= 0)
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
            const std::uint32_t q = m_Connectivity.GetVertex(n, m_Connectivity.FindNeighbor(n, t)).m_Value;
            if (Raven::math::PowerTestSign2D(toDense(a), weightOf(a), toDense(b), weightOf(b), toDense(c), weightOf(c), toDense(q), weightOf(q)) > 0)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
        }
    }
    for (std::uint32_t v = 0; v < m_Points.size(); ++v)
    {
        const TriangleIndex t = v < m_Connectivity.GetVertexRecordCount() ? m_Connectivity.GetVertexTriangle(VertexIndex{v}) : TriangleIndex::Invalid();
        if (m_States[v] == RegularVertexState::Vertex)
        {
            if (m_Connectivity.IsAlive(t) == false || m_Connectivity.FindVertex(t, VertexIndex{v}) < 0)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, v);
            }
        }
        else if (t.IsValid() == true)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, v);
        }
    }
    return {};
}

template<std::floating_point T>
void RegularTriangulation2D<T>::Clear()
{
    const RegularBuildOptions options = m_Options;
    *this = RegularTriangulation2D(options);
}

template<std::floating_point T>
GeometryResult<RegularTriangulation2D<T>> BuildRegularTriangulation2D(std::span<const Raven::math::Vector<T, 2>> points, std::span<const T> weights, const RegularBuildOptions& options)
{
    if (points.size() != weights.size())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    if (points.size() >= TriangleConnectivity2D::InfiniteVertex.m_Value)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    RegularTriangulation2D<T> triangulation(options);
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        const auto reserved = triangulation.ReserveVertex(points[i], weights[i]);
        if (reserved.HasValue() == false)
        {
            return MakeGeometryError(reserved.GetError().m_Status, static_cast<std::uint32_t>(i));
        }
    }
    const std::vector<std::uint32_t> order = ComputeDelaunayInsertionOrder<T>(points, options.m_Order, options.m_Seed);
    for (const std::uint32_t index : order)
    {
        const auto inserted = triangulation.InsertReservedVertex(VertexIndex{index});
        if (inserted.HasValue() == false)
        {
            return MakeGeometryError(inserted.GetError());
        }
    }
    return triangulation;
}
}
