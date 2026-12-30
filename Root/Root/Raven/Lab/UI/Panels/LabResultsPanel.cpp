#include "Raven/Lab/UI/Panels/LabResultsPanel.h"

#include "Raven/UI/Widgets/UILabel.h"
#include "Raven/UI/Widgets/UIPanel.h"
#include "Raven/UI/Widgets/UIScrollView.h"
#include "Raven/UI/Widgets/UITable.h"

#include <cstdio>
#include <string>
#include <utility>

namespace Raven::lab
{
namespace
{
constexpr float PanelPadding = 8.0f;
constexpr float RowSpacing = 0.0f;
constexpr float RowHeight = 24.0f;
constexpr float RowWidth = 860.0f;
constexpr float ComparisonWidth = 900.0f;
constexpr float ComparisonHeight = 180.0f;
const math::Vec4 PanelColor(0.115f, 0.125f, 0.15f, 1.0f);

std::string FormatResult(const LabSession& session)
{
    const std::optional<LabResultSnapshot>& result = session.GetResult();
    if (result.has_value() == false)
    {
        return "Result: none";
    }
    std::string text = std::string("Result: ") + ToString(result->m_Status);
    if (result->m_Message.empty() == false)
    {
        text += " - " + result->m_Message;
    }
    if (session.IsResultCurrent() == false)
    {
        text += " (previous input, revision " + std::to_string(result->m_Run.m_InputRevision) + ")";
    }
    return text;
}
}

LabResultsPanel::LabResultsPanel(const LabSession& session, const GeometryLabRunner& runner)
    : m_Session(session)
    , m_Runner(runner)
{
}

Scope<UIElement> LabResultsPanel::Create(const Ref<UIFontAtlas>& font)
{
    auto panel = CreateScope<UIPanel>();
    panel->SetBackgroundColor(PanelColor);
    panel->SetLayoutMode(UILayoutMode::Absolute);
    panel->SetClipChildren(true);
    auto scrollView = CreateScope<UIScrollView>();
    scrollView->SetHorizontalAlignment(UIAlignment::Stretch);
    scrollView->SetVerticalAlignment(UIAlignment::Stretch);
    auto content = CreateScope<UIElement>();
    content->SetLayoutMode(UILayoutMode::Vertical);
    content->SetPadding(PanelPadding);
    content->SetSpacing(RowSpacing);
    const auto addLabel = [&]()
    {
        auto label = CreateScope<UILabel>();
        label->SetFont(font);
        label->SetPreferredSize(math::Vec2(RowWidth, RowHeight));
        label->SetHitTestVisible(false);
        return static_cast<UILabel*>(content->AddChild(std::move(label)));
    };
    m_pInputLabel = addLabel();
    m_pStatusLabel = addLabel();
    m_pResultLabel = addLabel();
    m_pCountLabel = addLabel();
    m_pAreaLabel = addLabel();
    m_pTimeLabel = addLabel();
    m_pNearestLabel = addLabel();
    addLabel()->SetText("Area is the static nearest-point region. It does not measure movement speed or player control.");
    auto columns = CreateScope<UIElement>();
    columns->SetLayoutMode(UILayoutMode::Horizontal);
    columns->AddChild(std::move(content));
    columns->AddChild(CreateComparison(font));
    scrollView->SetContent(std::move(columns));
    panel->AddChild(std::move(scrollView));
    ShowNearestPoint(std::nullopt, {});
    m_ShownChangeSerial = 0u;
    Synchronize();
    return panel;
}

Scope<UIElement> LabResultsPanel::CreateComparison(const Ref<UIFontAtlas>& font)
{
    auto content = CreateScope<UIElement>();
    content->SetLayoutMode(UILayoutMode::Vertical);
    content->SetPadding(PanelPadding);
    auto label = CreateScope<UILabel>();
    label->SetFont(font);
    label->SetPreferredSize(math::Vec2(ComparisonWidth, RowHeight));
    label->SetHitTestVisible(false);
    m_pComparisonLabel = static_cast<UILabel*>(content->AddChild(std::move(label)));
    auto table = CreateScope<UITable>();
    table->SetFont(font);
    table->SetPreferredSize(math::Vec2(ComparisonWidth, ComparisonHeight));
    table->AddColumn("Method", 200.0f);
    table->AddColumn("Check", 130.0f);
    table->AddColumn("Triangles", 90.0f);
    table->AddColumn("Other edges", 110.0f);
    table->AddColumn("Max area diff", 130.0f);
    table->AddColumn("Neighbor diff", 120.0f);
    table->AddColumn("Time ms", 90.0f);
    m_pComparisonTable = static_cast<UITable*>(content->AddChild(std::move(table)));
    m_ComparedRevision.reset();
    UpdateComparisonTitle();
    return content;
}

void LabResultsPanel::Reset()
{
    m_pInputLabel = nullptr;
    m_pStatusLabel = nullptr;
    m_pResultLabel = nullptr;
    m_pCountLabel = nullptr;
    m_pAreaLabel = nullptr;
    m_pTimeLabel = nullptr;
    m_pNearestLabel = nullptr;
    m_pComparisonLabel = nullptr;
    m_pComparisonTable = nullptr;
    m_ComparedRevision.reset();
}

void LabResultsPanel::Synchronize()
{
    if (m_pInputLabel == nullptr || m_ShownChangeSerial == m_Session.GetChangeSerial())
    {
        return;
    }
    m_ShownChangeSerial = m_Session.GetChangeSerial();
    m_pInputLabel->SetText("Input: " + std::to_string(m_Session.GetInput().m_Points.size()) + " / "
        + std::to_string(LabSession::s_MaxPointCount) + " points, revision " + std::to_string(m_Session.GetRevision())
        + (m_Session.IsMoving() == true ? " (editing)" : ""));
    std::string status = std::string("Status: ") + ToString(m_Session.GetLastStatus());
    if (m_Session.GetLastMessage().empty() == false)
    {
        status += " - " + m_Session.GetLastMessage();
    }
    m_pStatusLabel->SetText(std::move(status));
    m_pResultLabel->SetText(FormatResult(m_Session));
    ShowGeometry();
    UpdateComparisonTitle();
}

void LabResultsPanel::ShowNearestPoint(const std::optional<math::DVec2>& position, LabPointId nearest)
{
    if (m_pNearestLabel == nullptr)
    {
        return;
    }
    if (position.has_value() == false)
    {
        m_pNearestLabel->SetText("Nearest: choose the Nearest tool and click the canvas");
        return;
    }
    char text[128]{};
    std::snprintf(text, sizeof(text), "Nearest: position %.6g, %.6g", position->x, position->y);
    m_pNearestLabel->SetText(std::string(text) + (nearest.IsValid() == true
        ? " belongs to point " + std::to_string(nearest.m_Value) : std::string(" has no point")));
}

void LabResultsPanel::ShowComparison(const std::vector<GeometryLabComparisonRow>& rows)
{
    if (m_pComparisonTable == nullptr)
    {
        return;
    }
    std::vector<std::vector<std::string>> cells;
    for (const GeometryLabComparisonRow& row : rows)
    {
        char areaDifference[32]{};
        std::snprintf(areaDifference, sizeof(areaDifference), "%.2e", row.m_MaxCellAreaDifference);
        char elapsed[32]{};
        std::snprintf(elapsed, sizeof(elapsed), "%.3f", row.m_ElapsedMilliseconds);
        const bool hasGeometry = row.m_Status == LabStatus::Succeeded || row.m_Status == LabStatus::Partial;
        std::string check = ToString(row.m_Status);
        if (hasGeometry == true)
        {
            check = row.m_IsConsistent == true ? "Consistent" : "Different";
        }
        cells.push_back(
            {
                ToString(row.m_Method),
                std::move(check),
                row.m_HasTriangulation == true ? std::to_string(row.m_TriangleCount) : "-",
                row.m_HasTriangulation == true ? std::to_string(row.m_DifferentEdgeCount) : "-",
                hasGeometry == true ? areaDifference : "-",
                hasGeometry == true ? std::to_string(row.m_DifferentNeighborCount) : "-",
                elapsed
            });
    }
    // Tableには列を残して行だけを消す操作がないため、行の全体を差し替えます。
    const std::size_t rowCount = cells.size();
    m_pComparisonTable->SetDataSource([rowCount]() { return rowCount; },
        [cells = std::move(cells)](std::size_t row, std::size_t column) { return cells[row][column]; });
    m_ComparedRevision = m_Session.GetRevision();
    UpdateComparisonTitle();
}

void LabResultsPanel::UpdateComparisonTitle()
{
    if (m_ComparedRevision.has_value() == false)
    {
        m_pComparisonLabel->SetText("Comparison: press Compare methods in the Geometry panel");
        return;
    }
    // Fortuneは近似を含むため基準にせず、全点を比べる方式と比べます。
    std::string title = "Compared with Brute force Voronoi. Fortune is approximate and is never the reference.";
    if (*m_ComparedRevision != m_Session.GetRevision())
    {
        title = "Previous input (revision " + std::to_string(*m_ComparedRevision) + "). " + title;
    }
    m_pComparisonLabel->SetText(std::move(title));
}

void LabResultsPanel::ShowGeometry()
{
    const std::optional<GeometryLabResult>& result = m_Runner.GetResult();
    if (result.has_value() == false)
    {
        m_pCountLabel->SetText("");
        m_pAreaLabel->SetText("");
        m_pTimeLabel->SetText("");
        return;
    }
    // 失敗した計算の後に残る図形も、どの入力の結果かを示します。
    std::string counts = m_Runner.IsResultCurrent() == true ? "Geometry: "
        : "Geometry (previous input, revision " + std::to_string(result->m_Summary.m_Run.m_InputRevision) + "): ";
    counts += std::string(ToString(result->m_Input.m_Method)) + ", " + std::to_string(result->m_Cells.size()) + " cells, ";
    counts += result->m_HasTriangulation == true
        ? std::to_string(result->m_Triangles.size()) + " triangles, " + std::to_string(result->m_Edges.size()) + " edges, "
        : std::string("no triangulation, ");
    counts += std::to_string(result->m_Hull.size()) + " hull points, "
        + std::to_string(result->m_DuplicateCount) + " duplicates";
    m_pCountLabel->SetText(std::move(counts));
    char area[128]{};
    std::snprintf(area, sizeof(area), "Area: region %.10g m2, sum of cells %.10g m2", result->m_RegionArea, result->m_CellAreaSum);
    m_pAreaLabel->SetText(area);
    char time[128]{};
    std::snprintf(time, sizeof(time), "Time: solve %.3f ms, result %.3f ms", result->m_SolveMilliseconds, result->m_SnapshotMilliseconds);
    m_pTimeLabel->SetText(time);
}

}
