#include "Raven/Lab/Geometry/GeometryLabAdapter.h"

#include "Raven/Geometry/ConvexHull/ConvexHull2D.h"
#include "Raven/Geometry/Delaunay/DelaunayDivideConquer2D.h"
#include "Raven/Geometry/Voronoi/BoundedVoronoi2D.h"
#include "Raven/Geometry/Voronoi/FortuneVoronoi2D.h"
#include "Raven/Geometry/Voronoi/VoronoiQueries2D.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>
#include <span>
#include <string>
#include <utility>

namespace Raven::lab
{
namespace
{
namespace Geo = Raven::geometry;
using Clock = std::chrono::steady_clock;
using SiteEdge = std::array<std::uint32_t, 2>;

// 計算方式ごとの出力を同じ形にそろえた、変換前の中間値です。siteは重複を除いた点の番号です。
struct SolverOutput
{
    bool m_HasTriangulation = false;
    std::vector<Geo::TriangleVertices> m_Triangles;
    std::set<SiteEdge> m_Edges;
    std::vector<Geo::VertexIndex> m_InputToSite;
    std::vector<std::uint32_t> m_SiteToInput;
    Geo::BoundedVoronoi2D m_Voronoi;
    Geo::DelaunayStatistics m_Statistics;
};

SiteEdge MakeEdge(std::uint32_t a, std::uint32_t b)
{
    return { std::min(a, b), std::max(a, b) };
}

void AddTriangleEdges(SolverOutput& output)
{
    for (const Geo::TriangleVertices& triangle : output.m_Triangles)
    {
        output.m_Edges.insert(MakeEdge(triangle[0], triangle[1]));
        output.m_Edges.insert(MakeEdge(triangle[1], triangle[2]));
        output.m_Edges.insert(MakeEdge(triangle[2], triangle[0]));
    }
}

Geo::GeometryResult<SolverOutput> SolveIncremental(std::span<const math::DVec2> points,
    std::span<const math::DVec2> region, const LabInput& input)
{
    Geo::DelaunayBuildOptions options;
    options.m_Method = input.m_Method == LabGeometryMethod::LawsonFlip
        ? Geo::DelaunayInsertionMethod::LawsonFlip : Geo::DelaunayInsertionMethod::BowyerWatson;
    options.m_Seed = input.m_Seed;
    auto built = Geo::BuildDelaunayTriangulation2D<double>(points, options);
    if (built.HasValue() == false)
    {
        return Geo::MakeGeometryError(built.GetError());
    }
    if (const auto validation = built->m_Triangulation.Validate(); validation.HasValue() == false)
    {
        // 検証の失敗が指すのは三角形の番号なので、点の番号としては伝えません。
        return Geo::MakeGeometryError(validation.GetError().m_Status);
    }
    auto voronoi = Geo::ComputeBoundedVoronoi2D(built->m_Triangulation, region);
    if (voronoi.HasValue() == false)
    {
        return Geo::MakeGeometryError(voronoi.GetError().m_Status);
    }
    SolverOutput output;
    output.m_HasTriangulation = true;
    output.m_Triangles = built->m_Triangulation.GetTriangles();
    AddTriangleEdges(output);
    output.m_Statistics = built->m_Triangulation.GetStatistics();
    if (built->m_Triangulation.GetDimension() == Geo::DelaunayDimension::Collinear)
    {
        // 三角形がない場合は、直線に沿って隣り合う点を結びます。
        std::vector<std::uint32_t> order;
        for (std::uint32_t site = 0u; site < built->m_VertexToInput.size(); ++site)
        {
            order.push_back(site);
        }
        std::sort(order.begin(), order.end(), [&built](std::uint32_t a, std::uint32_t b)
            {
                const math::DVec2& pointA = built->m_Triangulation.GetPoint(Geo::VertexIndex{ a });
                const math::DVec2& pointB = built->m_Triangulation.GetPoint(Geo::VertexIndex{ b });
                return pointA.x != pointB.x ? pointA.x < pointB.x : pointA.y < pointB.y;
            });
        for (std::size_t index = 1u; index < order.size(); ++index)
        {
            output.m_Edges.insert(MakeEdge(order[index - 1u], order[index]));
        }
    }
    output.m_InputToSite = std::move(built->m_InputToVertex);
    output.m_SiteToInput = std::move(built->m_VertexToInput);
    output.m_Voronoi = std::move(*voronoi);
    return output;
}

std::vector<math::DVec2> CollectSites(std::span<const math::DVec2> points, const std::vector<std::uint32_t>& siteToInput)
{
    std::vector<math::DVec2> sites;
    sites.reserve(siteToInput.size());
    for (const std::uint32_t inputIndex : siteToInput)
    {
        sites.push_back(points[inputIndex]);
    }
    return sites;
}

Geo::GeometryResult<SolverOutput> SolveDivideConquer(std::span<const math::DVec2> points, std::span<const math::DVec2> region)
{
    auto built = Geo::ComputeDelaunayDivideConquer2D<double>(points);
    if (built.HasValue() == false)
    {
        return Geo::MakeGeometryError(built.GetError());
    }
    SolverOutput output;
    output.m_HasTriangulation = true;
    output.m_Triangles = std::move(built->m_Triangles);
    std::vector<std::vector<std::uint32_t>> neighbors(built->m_VertexToInput.size());
    for (const Geo::QuadEdgeRef edge : built->m_Mesh.GetLiveEdges())
    {
        const std::uint32_t a = built->m_Mesh.GetOrigin(edge).m_Value;
        const std::uint32_t b = built->m_Mesh.GetDestination(edge).m_Value;
        output.m_Edges.insert(MakeEdge(a, b));
        neighbors[a].push_back(b);
        neighbors[b].push_back(a);
    }
    const std::vector<math::DVec2> sites = CollectSites(points, built->m_VertexToInput);
    auto voronoi = Geo::ComputeBoundedVoronoiFromNeighbors2D(sites, neighbors, region);
    if (voronoi.HasValue() == false)
    {
        return Geo::MakeGeometryError(voronoi.GetError().m_Status);
    }
    output.m_InputToSite = std::move(built->m_InputToVertex);
    output.m_SiteToInput = std::move(built->m_VertexToInput);
    output.m_Voronoi = std::move(*voronoi);
    return output;
}

Geo::GeometryResult<SolverOutput> SolveBruteForce(std::span<const math::DVec2> points, std::span<const math::DVec2> region)
{
    // 参照実装は重複した点に同じセルを返すため、面積を二重に数えないように先に統合します。
    SolverOutput output;
    for (std::uint32_t inputIndex = 0u; inputIndex < points.size(); ++inputIndex)
    {
        const math::DVec2& point = points[inputIndex];
        const auto existing = std::find_if(output.m_SiteToInput.begin(), output.m_SiteToInput.end(),
            [&](std::uint32_t candidate) { return points[candidate].x == point.x && points[candidate].y == point.y; });
        const auto site = static_cast<std::uint32_t>(existing - output.m_SiteToInput.begin());
        if (existing == output.m_SiteToInput.end())
        {
            output.m_SiteToInput.push_back(inputIndex);
        }
        output.m_InputToSite.push_back(Geo::VertexIndex{ site });
    }
    const std::vector<math::DVec2> sites = CollectSites(points, output.m_SiteToInput);
    auto voronoi = Geo::ComputeBoundedVoronoiBruteForce2D<double>(sites, region);
    if (voronoi.HasValue() == false)
    {
        return Geo::MakeGeometryError(voronoi.GetError().m_Status);
    }
    output.m_Voronoi = std::move(*voronoi);
    return output;
}

Geo::GeometryResult<SolverOutput> SolveFortune(std::span<const math::DVec2> points, std::span<const math::DVec2> region)
{
    auto built = Geo::ComputeFortuneVoronoi2D<double>(points);
    if (built.HasValue() == false)
    {
        return Geo::MakeGeometryError(built.GetError());
    }
    const auto neighbors = Geo::CollectFortuneNeighbors2D(*built);
    auto voronoi = Geo::ComputeBoundedVoronoiFromNeighbors2D(built->m_Sites, neighbors, region);
    if (voronoi.HasValue() == false)
    {
        return Geo::MakeGeometryError(voronoi.GetError().m_Status);
    }
    SolverOutput output;
    output.m_InputToSite = std::move(built->m_InputToSite);
    output.m_SiteToInput = std::move(built->m_SiteToInput);
    output.m_Voronoi = std::move(*voronoi);
    return output;
}

Geo::GeometryResult<SolverOutput> Solve(std::span<const math::DVec2> points, std::span<const math::DVec2> region, const LabInput& input)
{
    switch (input.m_Method)
    {
    case LabGeometryMethod::BowyerWatson:
    case LabGeometryMethod::LawsonFlip:
        return SolveIncremental(points, region, input);
    case LabGeometryMethod::DivideConquer:
        return SolveDivideConquer(points, region);
    case LabGeometryMethod::BruteForceVoronoi:
        return SolveBruteForce(points, region);
    case LabGeometryMethod::FortuneVoronoi:
        return SolveFortune(points, region);
    }
    return Geo::MakeGeometryError(Geo::GeometryStatus::InvalidArgument);
}

void SetError(GeometryLabResult& result, const Geo::GeometryError& error)
{
    result.m_Error = error;
    const bool isInputError = error.m_Status == Geo::GeometryStatus::NonFiniteInput
        || error.m_Status == Geo::GeometryStatus::InvalidArgument || error.m_Status == Geo::GeometryStatus::EmptyInput;
    result.m_Summary.m_Status = isInputError == true ? LabStatus::InvalidInput : LabStatus::Failed;
    result.m_Summary.m_Message = std::string(Geo::GetGeometryStatusName(error.m_Status));
    if (error.m_Element < result.m_Input.m_Points.size())
    {
        result.m_ErrorPointId = result.m_Input.m_Points[static_cast<std::size_t>(error.m_Element)].m_Id;
        result.m_Summary.m_Message += " at point " + std::to_string(result.m_ErrorPointId.m_Value);
    }
}

// 不正な入力の理由を、最初に見つかった点とともに記録します。
bool ValidateInput(GeometryLabResult& result)
{
    const LabInput& input = result.m_Input;
    if (LabSession::IsValidInput(input) == true)
    {
        return true;
    }
    result.m_Summary.m_Status = LabStatus::InvalidInput;
    if (LabSession::IsValidRegion(input.m_Region) == false)
    {
        result.m_Summary.m_Message = "Region is invalid";
        return false;
    }
    for (std::size_t index = 0u; index < input.m_Points.size(); ++index)
    {
        const LabPoint& point = input.m_Points[index];
        const bool isFinite = std::isfinite(point.m_Position.x) == true && std::isfinite(point.m_Position.y) == true;
        if (isFinite == false)
        {
            SetError(result, Geo::GeometryError{ Geo::GeometryStatus::NonFiniteInput, index });
            return false;
        }
        if (input.m_Region.Contains(point.m_Position) == false)
        {
            result.m_ErrorPointId = point.m_Id;
            result.m_Summary.m_Message = "Point " + std::to_string(point.m_Id.m_Value) + " is outside the region";
            return false;
        }
    }
    result.m_Summary.m_Message = "Input is invalid";
    return false;
}

LabPointId GetSiteId(const LabInput& input, const SolverOutput& output, std::uint32_t site)
{
    return input.m_Points[output.m_SiteToInput[site]].m_Id;
}

bool IsLess(LabPointId a, LabPointId b)
{
    return a.m_Value < b.m_Value;
}

// 丸めで長さがほぼ0になった辺は、片方のセルにだけ残ることがあります。
// 長さのある辺だけを数え、どちらかのセルにあれば両方の隣接として扱います。
std::vector<std::vector<LabPointId>> CollectNeighbors(const LabInput& input, const SolverOutput& output)
{
    const math::DVec2& minimum = input.m_Region.m_Minimum;
    const math::DVec2& maximum = input.m_Region.m_Maximum;
    const double minimumLength = 1.0e-9 * std::hypot(maximum.x - minimum.x, maximum.y - minimum.y);
    std::set<SiteEdge> pairs;
    for (std::uint32_t site = 0u; site < output.m_Voronoi.m_Cells.size(); ++site)
    {
        const Geo::BoundedVoronoiCell2D& cell = output.m_Voronoi.m_Cells[site];
        for (std::size_t edge = 0u; edge < cell.m_EdgeSources.size(); ++edge)
        {
            const math::DVec2& start = cell.m_Polygon[edge];
            const math::DVec2& end = cell.m_Polygon[(edge + 1u) % cell.m_Polygon.size()];
            if (cell.m_EdgeSources[edge] < Geo::BoundedVoronoiCell2D::RegionEdgeBase
                && std::hypot(end.x - start.x, end.y - start.y) > minimumLength)
            {
                pairs.insert(MakeEdge(site, cell.m_EdgeSources[edge]));
            }
        }
    }
    std::vector<std::vector<LabPointId>> neighbors(output.m_Voronoi.m_Cells.size());
    for (const SiteEdge& pair : pairs)
    {
        neighbors[pair[0]].push_back(GetSiteId(input, output, pair[1]));
        neighbors[pair[1]].push_back(GetSiteId(input, output, pair[0]));
    }
    for (std::vector<LabPointId>& ids : neighbors)
    {
        std::sort(ids.begin(), ids.end(), IsLess);
    }
    return neighbors;
}

void CopyOutput(GeometryLabResult& result, SolverOutput& output, const Geo::ConvexHull2DResult& hull)
{
    const LabInput& input = result.m_Input;
    for (std::size_t index = 0u; index < input.m_Points.size(); ++index)
    {
        result.m_PointLinks.push_back({ input.m_Points[index].m_Id, GetSiteId(input, output, output.m_InputToSite[index].m_Value) });
    }
    result.m_HasTriangulation = output.m_HasTriangulation;
    for (const Geo::TriangleVertices& triangle : output.m_Triangles)
    {
        result.m_Triangles.push_back({ GetSiteId(input, output, triangle[0]), GetSiteId(input, output, triangle[1]),
            GetSiteId(input, output, triangle[2]) });
    }
    for (const SiteEdge& edge : output.m_Edges)
    {
        const LabPointId a = GetSiteId(input, output, edge[0]);
        const LabPointId b = GetSiteId(input, output, edge[1]);
        result.m_Edges.push_back({ std::min(a, b, IsLess), std::max(a, b, IsLess) });
    }
    for (const std::uint32_t inputIndex : hull.m_Vertices)
    {
        result.m_Hull.push_back(input.m_Points[inputIndex].m_Id);
    }
    std::vector<std::vector<LabPointId>> neighbors = CollectNeighbors(input, output);
    for (std::uint32_t site = 0u; site < output.m_Voronoi.m_Cells.size(); ++site)
    {
        Geo::BoundedVoronoiCell2D& source = output.m_Voronoi.m_Cells[site];
        GeometryLabCell cell;
        cell.m_PointId = GetSiteId(input, output, site);
        cell.m_IsEmpty = source.m_IsEmpty;
        cell.m_Polygon = std::move(source.m_Polygon);
        cell.m_Area = source.m_Area;
        cell.m_Centroid = source.m_Centroid;
        cell.m_Neighbors = std::move(neighbors[site]);
        result.m_CellAreaSum += cell.m_Area;
        result.m_Cells.push_back(std::move(cell));
    }
    result.m_Statistics = output.m_Statistics;
    result.m_RegionArea = (input.m_Region.m_Maximum.x - input.m_Region.m_Minimum.x)
        * (input.m_Region.m_Maximum.y - input.m_Region.m_Minimum.y);
    result.m_DuplicateCount = static_cast<std::uint32_t>(input.m_Points.size() - output.m_SiteToInput.size());
    result.m_Completeness = result.m_DuplicateCount == 0u ? Geo::Completeness::Complete : Geo::Completeness::Partial;
}

void SetCompletedStatus(GeometryLabResult& result)
{
    result.m_Summary.m_Status = LabStatus::Succeeded;
    if (result.m_Input.m_Points.empty() == true)
    {
        result.m_Summary.m_Message = "No points";
        return;
    }
    if (result.m_DuplicateCount > 0u)
    {
        result.m_Summary.m_Status = LabStatus::Partial;
        result.m_Summary.m_Message = std::to_string(result.m_DuplicateCount) + " duplicate point(s) merged";
    }
    // 近似を含む方式でセルが重なった場合や欠けた場合に、正しい分割として扱わないようにします。
    if (std::abs(result.m_CellAreaSum - result.m_RegionArea) > GetLabAreaTolerance(result.m_CellAreaSum, result.m_RegionArea))
    {
        result.m_Summary.m_Status = LabStatus::Partial;
        result.m_Summary.m_Message += result.m_Summary.m_Message.empty() == true ? "" : ", ";
        result.m_Summary.m_Message += "cell areas do not match the region area";
    }
}

double GetMilliseconds(Clock::time_point start, Clock::time_point end)
{
    return std::chrono::duration<double, std::milli>(end - start).count();
}

std::vector<math::DVec2> CollectPositions(const LabInput& input)
{
    std::vector<math::DVec2> positions;
    positions.reserve(input.m_Points.size());
    for (const LabPoint& point : input.m_Points)
    {
        positions.push_back(point.m_Position);
    }
    return positions;
}
}

GeometryLabResult SolveGeometryLab(const GeometryLabInput& input)
{
    GeometryLabResult result;
    result.m_Input = input.m_Input;
    result.m_Summary.m_Run.m_InputRevision = input.m_Revision;
    result.m_Summary.m_Run.m_Seed = input.m_Input.m_Seed;
    if (ValidateInput(result) == false)
    {
        return result;
    }

    const Clock::time_point start = Clock::now();
    const std::vector<math::DVec2> points = CollectPositions(result.m_Input);
    const std::vector<math::DVec2> region = GetLabRegionPolygon(result.m_Input.m_Region);
    auto output = Solve(points, region, result.m_Input);
    if (output.HasValue() == false)
    {
        SetError(result, output.GetError());
        return result;
    }
    const auto hull = Geo::ComputeConvexHull2D<double>(points);
    if (hull.HasValue() == false)
    {
        SetError(result, hull.GetError());
        return result;
    }
    const Clock::time_point solved = Clock::now();
    CopyOutput(result, *output, *hull);
    SetCompletedStatus(result);
    const Clock::time_point finished = Clock::now();
    result.m_SolveMilliseconds = GetMilliseconds(start, solved);
    result.m_SnapshotMilliseconds = GetMilliseconds(solved, finished);
    result.m_Summary.m_Run.m_ElapsedMilliseconds = GetMilliseconds(start, finished);
    return result;
}

LabPointId FindNearestLabPoint(const LabInput& input, const math::DVec2& position)
{
    const std::vector<math::DVec2> points = CollectPositions(input);
    const auto built = Geo::BuildDelaunayTriangulation2D<double>(points);
    if (built.HasValue() == false)
    {
        return {};
    }
    const auto nearest = Geo::FindNearestSite2D(built->m_Triangulation, position);
    if (nearest.HasValue() == false)
    {
        return {};
    }
    return input.m_Points[built->m_VertexToInput[nearest->m_Value]].m_Id;
}

double GetLabAreaTolerance(double areaSum, double regionArea)
{
    return 1.0e-9 * std::max({ 1.0, std::abs(areaSum), std::abs(regionArea) });
}

GeometryLabRunner::GeometryLabRunner(LabSession& session)
    : m_Session(session)
{
}

bool GeometryLabRunner::Update()
{
    if (m_Session.IsMoving() == true || m_AttemptedRevision == m_Session.GetRevision())
    {
        return false;
    }
    m_AttemptedRevision = m_Session.GetRevision();
    GeometryLabResult result = SolveGeometryLab({ m_Session.GetInput(), m_AttemptedRevision });
    result.m_Summary.m_Run.m_RunId.m_Value = "geometry-" + std::to_string(m_NextRunNumber);
    ++m_NextRunNumber;
    if (m_Session.PublishResult(result.m_Summary) == true && result.HasGeometry() == true)
    {
        m_Result = std::move(result);
    }
    return true;
}

bool GeometryLabRunner::IsResultCurrent() const
{
    return m_Result.has_value() == true && m_Session.IsMoving() == false
        && m_Result->m_Summary.m_Run.m_InputRevision == m_Session.GetRevision();
}

}
