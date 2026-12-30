#include "Raven/Lab/UI/Panels/LabResultsPanel.h"

#include "Raven/UI/Widgets/UILabel.h"
#include "Raven/UI/Widgets/UIPanel.h"
#include "Raven/UI/Widgets/UIScrollView.h"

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
constexpr float RowWidth = 720.0f;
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
    scrollView->SetContent(std::move(content));
    panel->AddChild(std::move(scrollView));
    ShowNearestPoint(std::nullopt, {});
    m_ShownChangeSerial = 0u;
    Synchronize();
    return panel;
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
