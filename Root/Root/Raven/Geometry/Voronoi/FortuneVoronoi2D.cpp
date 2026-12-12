#include "Raven/Geometry/Voronoi/FortuneVoronoi2D.h"
#include "Raven/Geometry/Voronoi/VoronoiPolygon2D.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include <algorithm>
#include <cmath>
#include <list>
#include <numeric>
#include <queue>

namespace Raven::geometry
{
namespace
{
constexpr std::uint32_t NoEvent = std::numeric_limits<std::uint32_t>::max();
constexpr std::uint32_t NoEdge = std::numeric_limits<std::uint32_t>::max();

// beach line の弧です。m_LeftEdge / m_RightEdge は左右の breakpoint がたどっている Voronoi 辺です。
struct Arc
{
    std::uint32_t m_Site = 0;
    std::uint32_t m_Event = NoEvent;
    std::uint32_t m_LeftEdge = NoEdge;
    std::uint32_t m_RightEdge = NoEdge;
};

using ArcIterator = std::list<Arc>::iterator;

struct CircleEvent
{
    // 円の最下点の y（イベントが起きる掃引線の位置）と中心です。
    double m_Y = 0.0;
    Raven::math::DVec2 m_Center{0.0, 0.0};
    std::uint32_t m_Id = 0;
    ArcIterator m_Arc;
};

// 優先度: y の大きい順、同じ y なら中心の x の小さい順、さらに同じなら作った順（決定的にするため）です。
struct CircleEventOrder
{
    bool operator()(const CircleEvent& lhs, const CircleEvent& rhs) const
    {
        if (lhs.m_Y != rhs.m_Y)
        {
            return lhs.m_Y < rhs.m_Y;
        }
        if (lhs.m_Center[0] != rhs.m_Center[0])
        {
            return lhs.m_Center[0] > rhs.m_Center[0];
        }
        return lhs.m_Id > rhs.m_Id;
    }
};

class FortuneSweep
{
public:
    explicit FortuneSweep(std::span<const Raven::math::DVec2> sites) : m_Sites(sites)
    {
    }

    FortuneVoronoiResult Run()
    {
        std::vector<std::uint32_t> order(m_Sites.size());
        std::iota(order.begin(), order.end(), 0u);
        // site event の順: y の大きい順、同じ y なら x の小さい順です。
        std::sort(order.begin(), order.end(), [this](std::uint32_t lhs, std::uint32_t rhs)
        {
            if (m_Sites[lhs][1] != m_Sites[rhs][1])
            {
                return m_Sites[lhs][1] > m_Sites[rhs][1];
            }
            return m_Sites[lhs][0] < m_Sites[rhs][0];
        });
        std::size_t nextSite = 0;
        while (nextSite < order.size() || m_Events.empty() == false)
        {
            // 同じ y では circle event を先に処理します（消える弧を先に取り除き、site をその後の beach line に入れるため）。
            const bool isCircleNext = m_Events.empty() == false && (nextSite == order.size() || m_Events.top().m_Y >= m_Sites[order[nextSite]][1]);
            if (isCircleNext == true)
            {
                const CircleEvent event = m_Events.top();
                m_Events.pop();
                if (m_IsEventValid[event.m_Id] == 0u)
                {
                    ++m_Result.m_Statistics.m_StaleCircleEvents;
                    continue;
                }
                ProcessCircleEvent(event);
            }
            else
            {
                ProcessSiteEvent(order[nextSite]);
                ++nextSite;
            }
            m_Result.m_Statistics.m_MaxBeachLineArcs = std::max<std::uint64_t>(m_Result.m_Statistics.m_MaxBeachLineArcs, m_BeachLine.size());
        }
        return std::move(m_Result);
    }

private:
    // 掃引線 directrix のとき、左の弧の site a と右の弧の site b の breakpoint の x です。
    // 放物線 y = ((x - px)² + py² - L²) / (2 (py - L)) の交点で、b と directrix を原点に平行移動してから解きます。
    double ComputeBreakpoint(std::uint32_t leftSite, std::uint32_t rightSite, double directrix)
    {
        ++m_Result.m_Statistics.m_BreakpointEvaluations;
        const Raven::math::DVec2& a = m_Sites[leftSite];
        const Raven::math::DVec2& b = m_Sites[rightSite];
        if (a[1] == b[1])
        {
            return a[0] * 0.5 + b[0] * 0.5;
        }
        if (a[1] == directrix)
        {
            return a[0];
        }
        if (b[1] == directrix)
        {
            return b[0];
        }
        const double ax = a[0] - b[0];
        const double ay = a[1] - directrix;
        const double by = b[1] - directrix;
        // g(x) = ya(x) - yb(x) = A x² + B x + C（b を原点に置いた座標）。
        const double quadratic = 1.0 / (2.0 * ay) - 1.0 / (2.0 * by);
        const double linear = -ax / ay;
        const double constant = (ax * ax + ay * ay) / (2.0 * ay) - by * 0.5;
        const double discriminant = std::max(0.0, linear * linear - 4.0 * quadratic * constant);
        const double root = std::sqrt(discriminant);
        // 桁落ちを避ける根の公式です（q = -(B + sign(B) √D) / 2、根は q / A と C / q）。
        const double q = -0.5 * (linear + (linear >= 0.0 ? root : -root));
        double first = q / quadratic;
        double second = q != 0.0 ? constant / q : first;
        if (first > second)
        {
            std::swap(first, second);
        }
        // breakpoint の左で a の弧が下（g < 0）、右で b の弧が下（g > 0）になる根です。A > 0 なら大きい根、A < 0 なら小さい根です。
        return b[0] + (quadratic > 0.0 ? second : first);
    }

    std::uint32_t MakeEdge(std::uint32_t siteA, std::uint32_t siteB)
    {
        FortuneVoronoiEdge2D edge;
        edge.m_SiteA = std::min(siteA, siteB);
        edge.m_SiteB = std::max(siteA, siteB);
        m_Result.m_Edges.push_back(edge);
        return static_cast<std::uint32_t>(m_Result.m_Edges.size() - 1u);
    }

    void SetEdgeEnd(std::uint32_t edgeIndex, std::uint32_t vertex)
    {
        if (edgeIndex == NoEdge)
        {
            return;
        }
        FortuneVoronoiEdge2D& edge = m_Result.m_Edges[edgeIndex];
        if (edge.m_VertexA == FortuneVoronoiEdge2D::NoVertex)
        {
            edge.m_VertexA = vertex;
        }
        else if (edge.m_VertexB == FortuneVoronoiEdge2D::NoVertex)
        {
            edge.m_VertexB = vertex;
        }
    }

    void InvalidateEvent(Arc& arc)
    {
        if (arc.m_Event != NoEvent)
        {
            m_IsEventValid[arc.m_Event] = 0u;
            arc.m_Event = NoEvent;
        }
    }

    // arc と左右の弧の 3 つ組の breakpoint が収束するなら circle event を登録します。
    void CheckCircleEvent(ArcIterator arc)
    {
        if (arc == m_BeachLine.begin() || std::next(arc) == m_BeachLine.end())
        {
            return;
        }
        const std::uint32_t a = std::prev(arc)->m_Site;
        const std::uint32_t b = arc->m_Site;
        const std::uint32_t c = std::next(arc)->m_Site;
        if (a == c)
        {
            return;
        }
        // 収束の判定は厳密です（a, b, c が時計回り）。
        const auto toDense = [this](std::uint32_t site)
        {
            return Raven::math::DenseVector<double, 2>{m_Sites[site][0], m_Sites[site][1]};
        };
        if (Raven::math::Orient2DSign(toDense(a), toDense(b), toDense(c)) >= 0)
        {
            return;
        }
        const Raven::math::DVec2 center = ComputeCircumcenter2D(m_Sites[a], m_Sites[b], m_Sites[c]);
        const double dx = m_Sites[b][0] - center[0];
        const double dy = m_Sites[b][1] - center[1];
        CircleEvent event;
        event.m_Y = center[1] - std::sqrt(dx * dx + dy * dy);
        event.m_Center = center;
        event.m_Id = static_cast<std::uint32_t>(m_IsEventValid.size());
        event.m_Arc = arc;
        m_IsEventValid.push_back(1u);
        arc->m_Event = event.m_Id;
        m_Events.push(event);
    }

    void ProcessSiteEvent(std::uint32_t site)
    {
        ++m_Result.m_Statistics.m_SiteEvents;
        const double directrix = m_Sites[site][1];
        const double x = m_Sites[site][0];
        if (m_BeachLine.empty() == true)
        {
            Arc arc;
            arc.m_Site = site;
            m_BeachLine.push_back(arc);
            return;
        }
        // 点の x を含む弧を左から探します（右の breakpoint が x 以上になる最初の弧）。
        ArcIterator found = m_BeachLine.begin();
        while (std::next(found) != m_BeachLine.end())
        {
            if (x <= ComputeBreakpoint(found->m_Site, std::next(found)->m_Site, directrix))
            {
                break;
            }
            ++found;
        }
        const std::uint32_t covered = found->m_Site;
        if (m_Sites[covered][1] == directrix)
        {
            // 見つかった弧の site も同じ y（放物線が縦の半直線に退化）: 弧を分割せず、x の順に隣へ並べます。
            // 2 site の垂直二等分線（縦線）が上側の無限遠から伸びる辺になります。
            Arc arc;
            arc.m_Site = site;
            const std::uint32_t edge = MakeEdge(covered, site);
            InvalidateEvent(*found);
            if (x > m_Sites[covered][0])
            {
                arc.m_LeftEdge = edge;
                arc.m_RightEdge = found->m_RightEdge;
                found->m_RightEdge = edge;
                const ArcIterator inserted = m_BeachLine.insert(std::next(found), arc);
                if (std::next(inserted) != m_BeachLine.end())
                {
                    InvalidateEvent(*std::next(inserted));
                    CheckCircleEvent(std::next(inserted));
                }
                CheckCircleEvent(found);
            }
            else
            {
                arc.m_RightEdge = edge;
                arc.m_LeftEdge = found->m_LeftEdge;
                found->m_LeftEdge = edge;
                const ArcIterator inserted = m_BeachLine.insert(found, arc);
                if (inserted != m_BeachLine.begin())
                {
                    InvalidateEvent(*std::prev(inserted));
                    CheckCircleEvent(std::prev(inserted));
                }
                CheckCircleEvent(found);
            }
            return;
        }
        // 弧 a を a, s, a の 3 つに分けます。新しい 2 つの breakpoint はどちらも辺 (a, s) を逆向きにたどります。
        InvalidateEvent(*found);
        const std::uint32_t edge = MakeEdge(covered, site);
        Arc rightCopy = *found;
        rightCopy.m_Event = NoEvent;
        rightCopy.m_LeftEdge = edge;
        Arc middle;
        middle.m_Site = site;
        middle.m_LeftEdge = edge;
        middle.m_RightEdge = edge;
        found->m_RightEdge = edge;
        const ArcIterator afterFound = std::next(found);
        const ArcIterator middleIterator = m_BeachLine.insert(afterFound, middle);
        const ArcIterator rightIterator = m_BeachLine.insert(afterFound, rightCopy);
        CheckCircleEvent(found);
        CheckCircleEvent(rightIterator);
        (void)middleIterator;
    }

    void ProcessCircleEvent(const CircleEvent& event)
    {
        ++m_Result.m_Statistics.m_CircleEvents;
        const ArcIterator arc = event.m_Arc;
        const ArcIterator left = std::prev(arc);
        const ArcIterator right = std::next(arc);
        const std::uint32_t vertex = static_cast<std::uint32_t>(m_Result.m_Vertices.size());
        m_Result.m_Vertices.push_back(event.m_Center);
        SetEdgeEnd(arc->m_LeftEdge, vertex);
        SetEdgeEnd(arc->m_RightEdge, vertex);
        const std::uint32_t edge = MakeEdge(left->m_Site, right->m_Site);
        m_Result.m_Edges[edge].m_VertexA = vertex;
        left->m_RightEdge = edge;
        right->m_LeftEdge = edge;
        InvalidateEvent(*left);
        InvalidateEvent(*right);
        m_IsEventValid[event.m_Id] = 0u;
        m_BeachLine.erase(arc);
        CheckCircleEvent(left);
        CheckCircleEvent(right);
    }

    std::span<const Raven::math::DVec2> m_Sites;
    std::list<Arc> m_BeachLine;
    std::priority_queue<CircleEvent, std::vector<CircleEvent>, CircleEventOrder> m_Events;
    std::vector<std::uint8_t> m_IsEventValid;
    FortuneVoronoiResult m_Result;
};
}

FortuneVoronoiResult ComputeFortuneVoronoiFromUniqueSites2D(std::span<const Raven::math::DVec2> sites)
{
    FortuneSweep sweep(sites);
    return sweep.Run();
}

std::vector<std::vector<std::uint32_t>> CollectFortuneNeighbors2D(const FortuneVoronoiResult& result)
{
    std::vector<std::vector<std::uint32_t>> neighbors(result.m_Sites.size());
    for (const FortuneVoronoiEdge2D& edge : result.m_Edges)
    {
        if (edge.m_SiteA < neighbors.size() && edge.m_SiteB < neighbors.size())
        {
            neighbors[edge.m_SiteA].push_back(edge.m_SiteB);
            neighbors[edge.m_SiteB].push_back(edge.m_SiteA);
        }
    }
    for (std::vector<std::uint32_t>& list : neighbors)
    {
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());
    }
    return neighbors;
}
}
