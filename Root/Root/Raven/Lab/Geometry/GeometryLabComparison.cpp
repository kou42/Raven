#include "Raven/Lab/Geometry/GeometryLabComparison.h"

#include "Raven/Geometry/Voronoi/VoronoiPolygon2D.h"
#include "Raven/Lab/Geometry/GeometryLabAdapter.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Raven::lab
{
namespace
{
double GetHullArea(const GeometryLabResult& result)
{
    std::vector<math::DVec2> polygon;
    for (const LabPointId id : result.m_Hull)
    {
        polygon.push_back(result.m_Input.Find(id)->m_Position);
    }
    return geometry::ComputePolygonArea2D(polygon);
}

double GetTriangleArea(const GeometryLabResult& result)
{
    double area = 0.0;
    for (const std::array<LabPointId, 3>& triangle : result.m_Triangles)
    {
        const std::array<math::DVec2, 3> polygon
        {
            result.m_Input.Find(triangle[0])->m_Position,
            result.m_Input.Find(triangle[1])->m_Position,
            result.m_Input.Find(triangle[2])->m_Position
        };
        area += geometry::ComputePolygonArea2D(polygon);
    }
    return area;
}

std::size_t CountDifferentEdges(const GeometryLabResult& result, const GeometryLabResult& reference)
{
    return static_cast<std::size_t>(std::count_if(result.m_Edges.begin(), result.m_Edges.end(),
        [&reference](const std::array<LabPointId, 2>& edge)
        {
            return std::find(reference.m_Edges.begin(), reference.m_Edges.end(), edge) == reference.m_Edges.end();
        }));
}
}

std::vector<GeometryLabComparisonRow> CompareGeometryLabMethods(const LabInput& input)
{
    GeometryLabInput request{ input, 0u };
    request.m_Input.m_Method = LabGeometryMethod::BruteForceVoronoi;
    const GeometryLabResult cellReference = SolveGeometryLab(request);
    request.m_Input.m_Method = LabGeometryMethod::BowyerWatson;
    const GeometryLabResult edgeReference = SolveGeometryLab(request);

    std::vector<GeometryLabComparisonRow> rows;
    for (const LabGeometryMethod method : LabGeometryMethods)
    {
        request.m_Input.m_Method = method;
        const GeometryLabResult result = SolveGeometryLab(request);
        GeometryLabComparisonRow row;
        row.m_Method = method;
        row.m_Status = result.m_Summary.m_Status;
        row.m_Message = result.m_Summary.m_Message;
        row.m_ElapsedMilliseconds = result.m_Summary.m_Run.m_ElapsedMilliseconds;
        if (result.HasGeometry() == true && cellReference.HasGeometry() == true && edgeReference.HasGeometry() == true)
        {
            const double tolerance = GetLabAreaTolerance(result.m_CellAreaSum, result.m_RegionArea);
            row.m_CellAreaSum = result.m_CellAreaSum;
            for (const GeometryLabCell& expected : cellReference.m_Cells)
            {
                const GeometryLabCell* pCell = result.FindCell(expected.m_PointId);
                const double area = pCell != nullptr ? pCell->m_Area : 0.0;
                row.m_MaxCellAreaDifference = std::max(row.m_MaxCellAreaDifference, std::abs(area - expected.m_Area));
                if (pCell == nullptr || pCell->m_Neighbors != expected.m_Neighbors)
                {
                    ++row.m_DifferentNeighborCount;
                }
            }
            row.m_HasTriangulation = result.m_HasTriangulation;
            if (result.m_HasTriangulation == true)
            {
                row.m_TriangleCount = result.m_Triangles.size();
                row.m_HullAreaDifference = std::abs(GetTriangleArea(result) - GetHullArea(result));
                row.m_DifferentEdgeCount = CountDifferentEdges(result, edgeReference);
            }
            // 空の入力ではセルがなく、面積の合計を比べる対象がありません。
            const bool isRegionCovered = input.m_Points.empty() == true
                || std::abs(result.m_CellAreaSum - result.m_RegionArea) <= tolerance;
            row.m_IsConsistent = isRegionCovered == true && row.m_MaxCellAreaDifference <= tolerance
                && row.m_HullAreaDifference <= tolerance;
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

}
