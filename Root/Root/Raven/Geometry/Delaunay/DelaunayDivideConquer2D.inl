#pragma once
#include "Raven/Geometry/Core/InputNormalization.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include <algorithm>
#include <initializer_list>
#include <numeric>

namespace Raven::geometry
{
namespace detail
{
// 再帰の結果です。m_Left は最も左の点から出る凸包の辺（内側が左、反時計回り）、m_Right は最も右の点から出る
// 凸包の辺（時計回り）です（Guibas–Stolfi の le / re）。
struct DivideConquerHullEdges
{
    QuadEdgeRef m_Left;
    QuadEdgeRef m_Right;
};

class DivideConquerBuilder
{
public:
    DivideConquerBuilder(QuadEdgeMesh& mesh, const std::vector<Raven::math::DenseVector<double, 2>>& points, const std::vector<std::uint32_t>& sorted, DelaunayDivideConquerStatistics& statistics)
        : m_Mesh(mesh), m_Points(points), m_Sorted(sorted), m_Statistics(statistics)
    {
    }

    DivideConquerHullEdges Build(std::size_t begin, std::size_t end)
    {
        const std::size_t count = end - begin;
        if (count == 2u)
        {
            const QuadEdgeRef a = MakeEdge(m_Sorted[begin], m_Sorted[begin + 1u]);
            return DivideConquerHullEdges{a, a.Sym()};
        }
        if (count == 3u)
        {
            const std::uint32_t s1 = m_Sorted[begin];
            const std::uint32_t s2 = m_Sorted[begin + 1u];
            const std::uint32_t s3 = m_Sorted[begin + 2u];
            const QuadEdgeRef a = MakeEdge(s1, s2);
            const QuadEdgeRef b = MakeEdge(s2, s3);
            Splice(a.Sym(), b);
            if (IsCounterClockwise(s1, s2, s3) == true)
            {
                (void)Connect(b, a);
                return DivideConquerHullEdges{a, b.Sym()};
            }
            if (IsCounterClockwise(s1, s3, s2) == true)
            {
                const QuadEdgeRef c = Connect(b, a);
                return DivideConquerHullEdges{c.Sym(), c};
            }
            // 3 点が同一直線上: 2 本の辺だけです。
            return DivideConquerHullEdges{a, b.Sym()};
        }
        const std::size_t middle = begin + count / 2u;
        const DivideConquerHullEdges left = Build(begin, middle);
        const DivideConquerHullEdges right = Build(middle, end);
        if (m_HasFailed == true)
        {
            return DivideConquerHullEdges{};
        }
        QuadEdgeRef ldo = left.m_Left;
        QuadEdgeRef ldi = left.m_Right;
        QuadEdgeRef rdi = right.m_Left;
        QuadEdgeRef rdo = right.m_Right;
        // 下側共通接線を求めます。左の凸包の内向きの辺 ldi と右の凸包の内向きの辺 rdi を、互いの始点が
        // 相手の辺の外側に出なくなるまで凸包に沿って進めます。
        while (true)
        {
            if (IsLeftOf(Origin(rdi), ldi) == true)
            {
                ldi = m_Mesh.Lnext(ldi);
            }
            else if (IsRightOf(Origin(ldi), rdi) == true)
            {
                rdi = m_Mesh.Rprev(rdi);
            }
            else
            {
                break;
            }
        }
        // basel は右から左へ向かう基線です。左右の候補辺を選びながら上へ「綴じ合わせ」ます。
        QuadEdgeRef basel = Connect(rdi.Sym(), ldi);
        if (Origin(ldi) == Origin(ldo))
        {
            ldo = basel.Sym();
        }
        if (Origin(rdi) == Origin(rdo))
        {
            rdo = basel;
        }
        while (m_HasFailed == false)
        {
            // 左の候補: basel の終点から反時計回りに出る辺です。次の候補の終点が外接円の内側に厳密に入る間、
            // 現在の候補は Delaunay 辺になれないため削除します。
            QuadEdgeRef lcand = m_Mesh.Onext(basel.Sym());
            if (IsValidCandidate(lcand, basel) == true)
            {
                while (IsInCircle(Destination(basel), Origin(basel), Destination(lcand), Destination(m_Mesh.Onext(lcand))) == true)
                {
                    const QuadEdgeRef next = m_Mesh.Onext(lcand);
                    DeleteEdge(lcand);
                    lcand = next;
                }
            }
            QuadEdgeRef rcand = m_Mesh.Oprev(basel);
            if (IsValidCandidate(rcand, basel) == true)
            {
                while (IsInCircle(Destination(basel), Origin(basel), Destination(rcand), Destination(m_Mesh.Oprev(rcand))) == true)
                {
                    const QuadEdgeRef next = m_Mesh.Oprev(rcand);
                    DeleteEdge(rcand);
                    rcand = next;
                }
            }
            const bool isLeftValid = IsValidCandidate(lcand, basel);
            const bool isRightValid = IsValidCandidate(rcand, basel);
            if (isLeftValid == false && isRightValid == false)
            {
                // どちらの候補も basel の上側にない: 上側共通接線に達しました。
                break;
            }
            // 両方有効なら、右の候補の終点が左の候補の三角形の外接円の内側に厳密に入るとき右を選びます。
            if (isLeftValid == false || (isRightValid == true && IsInCircle(Destination(lcand), Origin(lcand), Origin(rcand), Destination(rcand)) == true))
            {
                basel = Connect(rcand, basel.Sym());
            }
            else
            {
                basel = Connect(basel.Sym(), lcand.Sym());
            }
        }
        return DivideConquerHullEdges{ldo, rdo};
    }

    [[nodiscard]] bool HasFailed() const
    {
        return m_HasFailed;
    }

    [[nodiscard]] const GeometryError& GetError() const
    {
        return m_Error;
    }

private:
    std::uint32_t Origin(QuadEdgeRef e) const
    {
        return m_Mesh.GetOrigin(e).m_Value;
    }

    std::uint32_t Destination(QuadEdgeRef e) const
    {
        return m_Mesh.GetDestination(e).m_Value;
    }

    int Orient(std::uint32_t a, std::uint32_t b, std::uint32_t c)
    {
        ++m_Statistics.m_Orient2DTests;
        const auto evaluation = Raven::math::EvaluateOrient2D(m_Points[a], m_Points[b], m_Points[c]);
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

    bool IsCounterClockwise(std::uint32_t a, std::uint32_t b, std::uint32_t c)
    {
        return Orient(a, b, c) > 0;
    }

    bool IsInCircle(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d)
    {
        ++m_Statistics.m_InCircleTests;
        const auto evaluation = Raven::math::EvaluateInCircle(m_Points[a], m_Points[b], m_Points[c], m_Points[d]);
        if (evaluation.has_value() == false)
        {
            return false;
        }
        if (evaluation->m_Stage != Raven::math::PredicateStage::StaticFilter)
        {
            ++m_Statistics.m_InCircleFallbacks;
        }
        return evaluation->m_Sign == Raven::math::PredicateSign::Positive;
    }

    bool IsLeftOf(std::uint32_t point, QuadEdgeRef e)
    {
        return IsCounterClockwise(point, Origin(e), Destination(e));
    }

    bool IsRightOf(std::uint32_t point, QuadEdgeRef e)
    {
        return IsCounterClockwise(point, Destination(e), Origin(e));
    }

    // 候補辺 e の終点が basel の上側（basel の右側。basel は右から左へ向かうため）に厳密にあれば有効です。
    bool IsValidCandidate(QuadEdgeRef e, QuadEdgeRef basel)
    {
        return IsRightOf(Destination(e), basel);
    }

    QuadEdgeRef MakeEdge(std::uint32_t origin, std::uint32_t destination)
    {
        const auto created = m_Mesh.MakeEdge();
        if (created.HasValue() == false)
        {
            Fail(created.GetError());
            return QuadEdgeRef{};
        }
        m_Mesh.SetEndpoints(*created, VertexIndex{origin}, VertexIndex{destination});
        return *created;
    }

    void Splice(QuadEdgeRef a, QuadEdgeRef b)
    {
        const auto spliced = m_Mesh.Splice(a, b);
        if (spliced.HasValue() == false)
        {
            Fail(spliced.GetError());
        }
    }

    QuadEdgeRef Connect(QuadEdgeRef a, QuadEdgeRef b)
    {
        const auto connected = m_Mesh.Connect(a, b);
        if (connected.HasValue() == false)
        {
            Fail(connected.GetError());
            return QuadEdgeRef{};
        }
        return *connected;
    }

    void DeleteEdge(QuadEdgeRef e)
    {
        const auto deleted = m_Mesh.DeleteEdge(e);
        if (deleted.HasValue() == false)
        {
            Fail(deleted.GetError());
            return;
        }
        ++m_Statistics.m_DeletedEdges;
    }

    void Fail(const GeometryError& error)
    {
        if (m_HasFailed == false)
        {
            m_HasFailed = true;
            m_Error = error;
        }
    }

    QuadEdgeMesh& m_Mesh;
    const std::vector<Raven::math::DenseVector<double, 2>>& m_Points;
    const std::vector<std::uint32_t>& m_Sorted;
    DelaunayDivideConquerStatistics& m_Statistics;
    bool m_HasFailed = false;
    GeometryError m_Error;
};
}

template<std::floating_point T>
GeometryResult<DelaunayDivideConquerResult> ComputeDelaunayDivideConquer2D(std::span<const Raven::math::Vector<T, 2>> points)
{
    auto normalized = NormalizePoints<T, 2>(points);
    if (normalized.HasValue() == false)
    {
        return MakeGeometryError(normalized.GetError());
    }
    const std::size_t count = normalized->m_Points.size();
    // 平面グラフの辺数は 3n - 6 以下です。QuadEdgeMesh のレコード上限（2^30 - 1）を超える点数は先に拒否します。
    if (count > ((QuadEdgeRef::InvalidValue >> 2) - 1u) / 3u)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    DelaunayDivideConquerResult result;
    result.m_InputToVertex = std::move(normalized->m_InputToUnique);
    result.m_VertexToInput = std::move(normalized->m_UniqueToInput);
    result.m_DuplicateCount = normalized->m_DuplicateCount;
    result.m_Completeness = normalized->m_Completeness;
    if (count < 2u)
    {
        return result;
    }
    std::vector<Raven::math::DenseVector<double, 2>> predicatePoints(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        predicatePoints[i] = Raven::math::DenseVector<double, 2>{static_cast<double>(normalized->m_Points[i][0]), static_cast<double>(normalized->m_Points[i][1])};
    }
    std::vector<std::uint32_t> sorted(count);
    std::iota(sorted.begin(), sorted.end(), 0u);
    std::sort(sorted.begin(), sorted.end(), [&predicatePoints](std::uint32_t lhs, std::uint32_t rhs)
    {
        if (predicatePoints[lhs][0] != predicatePoints[rhs][0])
        {
            return predicatePoints[lhs][0] < predicatePoints[rhs][0];
        }
        return predicatePoints[lhs][1] < predicatePoints[rhs][1];
    });
    detail::DivideConquerBuilder builder(result.m_Mesh, predicatePoints, sorted, result.m_Statistics);
    const detail::DivideConquerHullEdges hull = builder.Build(0, count);
    if (builder.HasFailed() == true)
    {
        return MakeGeometryError(builder.GetError());
    }
    result.m_HullEdge = hull.m_Left;

    // 三角形の抽出: 各向き付き辺の左の面が長さ 3 の輪で、反時計回り（Orient2D > 0）なら三角形です。
    // 外側の面も 3 点の凸包では長さ 3 の輪になりますが、時計回りなので除外されます。各三角形は輪の中で番号が最小の辺から 1 回だけ数えます。
    const QuadEdgeMesh& mesh = result.m_Mesh;
    for (const QuadEdgeRef edge : mesh.GetLiveEdges())
    {
        for (const QuadEdgeRef e : {edge, edge.Sym()})
        {
            const QuadEdgeRef second = mesh.Lnext(e);
            const QuadEdgeRef third = mesh.Lnext(second);
            if (mesh.Lnext(third) != e || second.m_Value < e.m_Value || third.m_Value < e.m_Value)
            {
                continue;
            }
            const std::uint32_t a = mesh.GetOrigin(e).m_Value;
            const std::uint32_t b = mesh.GetOrigin(second).m_Value;
            const std::uint32_t c = mesh.GetOrigin(third).m_Value;
            ++result.m_Statistics.m_Orient2DTests;
            if (Raven::math::Orient2DSign(predicatePoints[a], predicatePoints[b], predicatePoints[c]) > 0)
            {
                result.m_Triangles.push_back(TriangleVertices{a, b, c});
            }
        }
    }
    return result;
}
}
