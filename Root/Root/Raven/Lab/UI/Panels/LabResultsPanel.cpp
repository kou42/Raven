#include "Raven/Lab/UI/Panels/LabResultsPanel.h"

#include "Raven/UI/Widgets/UILabel.h"
#include "Raven/UI/Widgets/UIPanel.h"

#include <string>
#include <utility>

namespace Raven::lab
{
namespace
{
constexpr float PanelPadding = 12.0f;
constexpr float RowSpacing = 4.0f;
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

LabResultsPanel::LabResultsPanel(const LabSession& session)
    : m_Session(session)
{
}

Scope<UIElement> LabResultsPanel::Create(const Ref<UIFontAtlas>& font)
{
    auto panel = CreateScope<UIPanel>();
    panel->SetBackgroundColor(PanelColor);
    panel->SetLayoutMode(UILayoutMode::Vertical);
    panel->SetPadding(PanelPadding);
    panel->SetSpacing(RowSpacing);
    panel->SetClipChildren(true);
    const auto addLabel = [&]()
    {
        auto label = CreateScope<UILabel>();
        label->SetFont(font);
        label->SetPreferredSize(math::Vec2(RowWidth, RowHeight));
        label->SetHitTestVisible(false);
        return static_cast<UILabel*>(panel->AddChild(std::move(label)));
    };
    m_pInputLabel = addLabel();
    m_pStatusLabel = addLabel();
    m_pResultLabel = addLabel();
    m_ShownChangeSerial = 0u;
    Synchronize();
    return panel;
}

void LabResultsPanel::Reset()
{
    m_pInputLabel = nullptr;
    m_pStatusLabel = nullptr;
    m_pResultLabel = nullptr;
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
}

}
