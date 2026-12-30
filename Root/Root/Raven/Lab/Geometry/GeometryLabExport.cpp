#include "Raven/Lab/Geometry/GeometryLabExport.h"

#include "Raven/Lab/Geometry/GeometryLabInput.h"
#include "Raven/Lab/IO/LabCsvWriter.h"
#include "Raven/Lab/IO/LabSvgWriter.h"

#include <cstdio>
#include <string_view>
#include <vector>

namespace Raven::lab
{
namespace
{
constexpr std::string_view DelaunayColor = "#8088a8";
constexpr std::string_view VoronoiColor = "#1f8a8a";
constexpr std::string_view HullColor = "#d07a10";
constexpr std::string_view TextColor = "#202430";

std::string_view GetTeamColor(LabTeam team)
{
    switch (team)
    {
    case LabTeam::A:
        return "#d63a36";
    case LabTeam::B:
        return "#1f9a52";
    case LabTeam::None:
        break;
    }
    return "#2f72c4";
}

std::string FormatArea(double area)
{
    char text[48]{};
    std::snprintf(text, sizeof(text), "%.6g m2", area);
    return text;
}

std::string JoinIds(const std::vector<LabPointId>& ids)
{
    std::string text;
    for (const LabPointId id : ids)
    {
        text += text.empty() == true ? "" : " ";
        text += std::to_string(id.m_Value);
    }
    return text;
}
}

std::optional<std::string> CreateGeometryLabCsv(const GeometryLabResult& result)
{
    if (result.HasGeometry() == false)
    {
        return std::nullopt;
    }
    LabCsvWriter writer({ "run_id", "revision", "method", "point_id", "x_m", "y_m", "team", "status",
        "representative_id", "area_m2", "centroid_x_m", "centroid_y_m", "neighbor_ids" });
    const LabRunMetadata& run = result.m_Summary.m_Run;
    for (const LabPoint& point : result.m_Input.m_Points)
    {
        const GeometryLabPointLink* pLink = result.FindLink(point.m_Id);
        const GeometryLabCell* pCell = result.FindCell(point.m_Id);
        std::vector<std::string> cells
        {
            run.m_RunId.m_Value,
            std::to_string(run.m_InputRevision),
            ToString(result.m_Input.m_Method),
            std::to_string(point.m_Id.m_Value),
            FormatLabNumber(point.m_Position.x),
            FormatLabNumber(point.m_Position.y),
            ToString(point.m_Team)
        };
        if (pLink->IsDuplicate() == true || pCell->m_IsEmpty == true)
        {
            cells.insert(cells.end(), { pLink->IsDuplicate() == true ? "duplicate" : "empty",
                std::to_string(pLink->m_RepresentativeId.m_Value), "", "", "", "" });
        }
        else
        {
            cells.insert(cells.end(), { "cell", std::to_string(pLink->m_RepresentativeId.m_Value), FormatLabNumber(pCell->m_Area),
                FormatLabNumber(pCell->m_Centroid.x), FormatLabNumber(pCell->m_Centroid.y), JoinIds(pCell->m_Neighbors) });
        }
        writer.AddRow(cells);
    }
    return writer.GetText();
}

std::optional<std::string> CreateGeometryLabSvg(const GeometryLabResult& result, const GeometryLabDisplayOptions& options)
{
    if (result.HasGeometry() == false)
    {
        return std::nullopt;
    }
    const LabInput& input = result.m_Input;
    const auto getPosition = [&input](LabPointId id) { return input.Find(id)->m_Position; };
    LabSvgWriter writer(input.m_Region.m_Minimum, input.m_Region.m_Maximum,
        std::string("Raven Lab Geometry - ") + ToString(input.m_Method));
    if (options.m_IsVoronoiVisible == true)
    {
        for (const GeometryLabCell& cell : result.m_Cells)
        {
            writer.AddPolygon(cell.m_Polygon, GetTeamColor(input.Find(cell.m_PointId)->m_Team), 0.15, VoronoiColor, 1.5);
        }
    }
    writer.AddPolygon(GetLabRegionPolygon(input.m_Region), "none", 1.0, TextColor, 2.0);
    if (options.m_IsDelaunayVisible == true)
    {
        for (const std::array<LabPointId, 2>& edge : result.m_Edges)
        {
            writer.AddLine(getPosition(edge[0]), getPosition(edge[1]), DelaunayColor, 1.5);
        }
    }
    if (options.m_IsHullVisible == true)
    {
        for (std::size_t index = 0u; index < result.m_Hull.size(); ++index)
        {
            const LabPointId next = result.m_Hull[(index + 1u) % result.m_Hull.size()];
            writer.AddLine(getPosition(result.m_Hull[index]), getPosition(next), HullColor, 3.0);
        }
    }
    for (const GeometryLabCell& cell : result.m_Cells)
    {
        if (options.m_IsCentroidVisible == true)
        {
            writer.AddCircle(cell.m_Centroid, 3.0, TextColor);
        }
        if (options.m_IsAreaVisible == true)
        {
            writer.AddText(getPosition(cell.m_PointId), math::DVec2(8.0, 18.0), FormatArea(cell.m_Area), TextColor);
        }
    }
    for (const LabPoint& point : input.m_Points)
    {
        writer.AddCircle(point.m_Position, 6.0, GetTeamColor(point.m_Team));
        writer.AddText(point.m_Position, math::DVec2(9.0, -6.0), std::to_string(point.m_Id.m_Value), TextColor);
    }
    return writer.GetText();
}

}
