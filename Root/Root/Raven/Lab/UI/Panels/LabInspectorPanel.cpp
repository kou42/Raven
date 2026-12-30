#include "Raven/Lab/UI/Panels/LabInspectorPanel.h"

#include "Raven/UI/Widgets/UIComboBox.h"
#include "Raven/UI/Widgets/UIInputNumber.h"
#include "Raven/UI/Widgets/UILabel.h"
#include "Raven/UI/Widgets/UIPanel.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace Raven::lab
{
namespace
{
constexpr float PanelPadding = 12.0f;
constexpr float RowSpacing = 8.0f;
constexpr float RowHeight = 30.0f;
constexpr float CaptionWidth = 50.0f;
// 倍精度の全桁を表示しても先頭の符号が欠けない幅にします。
constexpr float InputWidth = 260.0f;
constexpr float ResultRowHeight = 24.0f;
constexpr float NeighborRowHeight = 60.0f;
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

UILabel* AddResultLabel(UIElement& parent, const Ref<UIFontAtlas>& font, float height)
{
    Scope<UILabel> label = CreateLabel(font, "", CaptionWidth + InputWidth);
    label->SetPreferredSize(math::Vec2(CaptionWidth + InputWidth, height));
    label->SetWrapMode(UITextWrapMode::Word);
    return static_cast<UILabel*>(parent.AddChild(std::move(label)));
}

std::string FormatCentroid(const math::DVec2& centroid)
{
    char text[96]{};
    std::snprintf(text, sizeof(text), "Centroid: %.6g, %.6g m", centroid.x, centroid.y);
    return text;
}

std::string FormatArea(double area)
{
    char text[64]{};
    std::snprintf(text, sizeof(text), "Area: %.8g m2", area);
    return text;
}
}

LabInspectorPanel::LabInspectorPanel(LabSession& session, const GeometryLabRunner& runner)
    : m_Session(session)
    , m_Runner(runner)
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

    auto teamRow = CreateScope<UIElement>();
    teamRow->SetLayoutMode(UILayoutMode::Horizontal);
    teamRow->AddChild(CreateLabel(font, "Team", CaptionWidth));
    std::vector<std::string> teamNames;
    for (const LabTeam team : LabTeams)
    {
        teamNames.emplace_back(ToString(team));
    }
    auto teamCombo = CreateScope<UIComboBox>();
    teamCombo->SetFont(font);
    teamCombo->SetPreferredSize(math::Vec2(InputWidth, RowHeight));
    teamCombo->SetOptions(std::move(teamNames));
    teamCombo->SetOnSelectionChanged([this](std::size_t index, const std::string&)
        {
            // 表示を合わせるだけの変更も通知されるため、現在の値と比べます。
            const LabPoint* pPoint = m_Session.GetInput().Find(m_ShownPointId);
            if (pPoint != nullptr && pPoint->m_Team != LabTeams[index])
            {
                m_Session.SetPointTeam(m_ShownPointId, LabTeams[index]);
            }
        });
    m_pTeamCombo = static_cast<UIComboBox*>(teamRow->AddChild(std::move(teamCombo)));
    rows->AddChild(std::move(teamRow));
    m_pAreaLabel = AddResultLabel(*rows, font, ResultRowHeight);
    m_pCentroidLabel = AddResultLabel(*rows, font, ResultRowHeight);
    m_pNeighborLabel = AddResultLabel(*rows, font, NeighborRowHeight);
    m_pPointRows = panel->AddChild(std::move(rows));

    m_ShownChangeSerial = 0u;
    Synchronize();
    return panel;
}

void LabInspectorPanel::Reset()
{
    m_pTitleLabel = nullptr;
    m_pPointRows = nullptr;
    m_pInputX = nullptr;
    m_pInputY = nullptr;
    m_pTeamCombo = nullptr;
    m_pAreaLabel = nullptr;
    m_pCentroidLabel = nullptr;
    m_pNeighborLabel = nullptr;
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
    m_pPointRows->SetVisible(pPoint != nullptr);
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
    const auto team = std::find(LabTeams.begin(), LabTeams.end(), pPoint->m_Team);
    m_pTeamCombo->SetSelectedIndex(static_cast<std::size_t>(team - LabTeams.begin()));
    ShowCell(pPoint->m_Id);
}

void LabInspectorPanel::ShowCell(LabPointId id)
{
    const std::optional<GeometryLabResult>& result = m_Runner.GetResult();
    const GeometryLabCell* pCell = result.has_value() == true ? result->FindCell(id) : nullptr;
    if (pCell == nullptr)
    {
        m_pAreaLabel->SetText("Area: no result");
        m_pCentroidLabel->SetText("");
        m_pNeighborLabel->SetText("");
        return;
    }
    // 入力を変えた後の値と取り違えないように、前回の入力の結果であることを示します。
    m_pAreaLabel->SetText(FormatArea(pCell->m_Area) + (m_Runner.IsResultCurrent() == true ? "" : " (previous input)"));
    m_pCentroidLabel->SetText(FormatCentroid(pCell->m_Centroid));
    std::string neighbors = "Neighbors:";
    for (const LabPointId neighbor : pCell->m_Neighbors)
    {
        neighbors += " " + std::to_string(neighbor.m_Value);
    }
    if (pCell->m_PointId != id)
    {
        neighbors += " (same position as point " + std::to_string(pCell->m_PointId.m_Value) + ")";
    }
    m_pNeighborLabel->SetText(std::move(neighbors));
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
