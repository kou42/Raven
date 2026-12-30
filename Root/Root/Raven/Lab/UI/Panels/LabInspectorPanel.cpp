#include "Raven/Lab/UI/Panels/LabInspectorPanel.h"

#include "Raven/UI/Widgets/UIInputNumber.h"
#include "Raven/UI/Widgets/UILabel.h"
#include "Raven/UI/Widgets/UIPanel.h"

#include <string>
#include <utility>

namespace Raven::lab
{
namespace
{
constexpr float PanelPadding = 12.0f;
constexpr float RowSpacing = 8.0f;
constexpr float RowHeight = 30.0f;
constexpr float CaptionWidth = 28.0f;
// 倍精度の全桁を表示しても先頭の符号が欠けない幅にします。
constexpr float InputWidth = 260.0f;
constexpr double CoordinateStep = 1.0;
const math::Vec4 PanelColor(0.115f, 0.125f, 0.15f, 1.0f);

Scope<UILabel> CreateLabel(const Ref<UIFontAtlas>& font, const char* pText, float width)
{
    auto label = CreateScope<UILabel>();
    label->SetFont(font);
    label->SetText(pText);
    label->SetPreferredSize(math::Vec2(width, RowHeight));
    label->SetHitTestVisible(false);
    return label;
}

UIInputNumber* AddCoordinateRow(UIElement& parent, const Ref<UIFontAtlas>& font, const char* pCaption)
{
    auto row = CreateScope<UIElement>();
    row->SetLayoutMode(UILayoutMode::Horizontal);
    row->AddChild(CreateLabel(font, pCaption, CaptionWidth));
    auto input = CreateScope<UIInputNumber>();
    input->SetFont(font);
    input->SetPreferredSize(math::Vec2(InputWidth, RowHeight));
    // 内側の入力欄は固定幅で生成されるため、外側と同じ大きさを明示します。
    input->GetInputText().SetSize(math::Vec2(InputWidth, RowHeight));
    input->SetRange(-LabSession::s_MaxCoordinate, LabSession::s_MaxCoordinate);
    input->SetStep(CoordinateStep);
    UIInputNumber* pInput = input.get();
    row->AddChild(std::move(input));
    parent.AddChild(std::move(row));
    return pInput;
}
}

LabInspectorPanel::LabInspectorPanel(LabSession& session)
    : m_Session(session)
{
}

Scope<UIElement> LabInspectorPanel::Create(const Ref<UIFontAtlas>& font)
{
    auto panel = CreateScope<UIPanel>();
    panel->SetBackgroundColor(PanelColor);
    panel->SetLayoutMode(UILayoutMode::Vertical);
    panel->SetPadding(PanelPadding);
    panel->SetSpacing(RowSpacing);
    panel->SetClipChildren(true);
    m_pTitleLabel = static_cast<UILabel*>(panel->AddChild(CreateLabel(font, "", CaptionWidth + InputWidth)));

    auto rows = CreateScope<UIElement>();
    rows->SetLayoutMode(UILayoutMode::Vertical);
    rows->SetSpacing(RowSpacing);
    m_pInputX = AddCoordinateRow(*rows, font, "X");
    m_pInputY = AddCoordinateRow(*rows, font, "Y");
    // 入力の途中では確定せず、Enter、Focusの移動、増減操作のときだけSessionへ渡します。
    m_pInputX->SetOnValueCommitted([this](double, double value) { CommitCoordinate(true, value); });
    m_pInputY->SetOnValueCommitted([this](double, double value) { CommitCoordinate(false, value); });
    m_pCoordinateRows = panel->AddChild(std::move(rows));

    m_ShownChangeSerial = 0u;
    Synchronize();
    return panel;
}

void LabInspectorPanel::Reset()
{
    m_pTitleLabel = nullptr;
    m_pCoordinateRows = nullptr;
    m_pInputX = nullptr;
    m_pInputY = nullptr;
    m_ShownPointId = {};
}

void LabInspectorPanel::Synchronize()
{
    if (m_pTitleLabel == nullptr || m_ShownChangeSerial == m_Session.GetChangeSerial())
    {
        return;
    }
    m_ShownChangeSerial = m_Session.GetChangeSerial();
    const LabPoint* pPoint = m_Session.GetInput().Find(m_Session.GetSelectedPointId());
    m_ShownPointId = pPoint != nullptr ? pPoint->m_Id : LabPointId{};
    m_pCoordinateRows->SetVisible(pPoint != nullptr);
    if (pPoint == nullptr)
    {
        m_pTitleLabel->SetText("No point selected");
        return;
    }
    m_pTitleLabel->SetText("Point ID " + std::to_string(pPoint->m_Id.m_Value));
    const math::DVec2 position = m_Session.GetDisplayPosition(*pPoint);
    // 値が同じ入力欄は書き換えず、編集中の文字列を残します。
    m_pInputX->SetValueIfChanged(position.x);
    m_pInputY->SetValueIfChanged(position.y);
}

void LabInspectorPanel::CommitCoordinate(bool isX, double value)
{
    // 選択の変更でFocusが外れた場合も、編集していた点へ反映します。
    const LabPoint* pPoint = m_Session.GetInput().Find(m_ShownPointId);
    if (pPoint == nullptr)
    {
        return;
    }
    math::DVec2 position = pPoint->m_Position;
    (isX == true ? position.x : position.y) = value;
    m_Session.MovePoint(m_ShownPointId, position);
}

}
