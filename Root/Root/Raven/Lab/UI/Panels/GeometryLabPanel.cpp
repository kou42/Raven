#include "Raven/Lab/UI/Panels/GeometryLabPanel.h"

#include "Raven/UI/Widgets/UIButton.h"
#include "Raven/UI/Widgets/UICheckbox.h"
#include "Raven/UI/Widgets/UIComboBox.h"
#include "Raven/UI/Widgets/UIInputNumber.h"
#include "Raven/UI/Widgets/UILabel.h"
#include "Raven/UI/Widgets/UIPanel.h"
#include "Raven/UI/Widgets/UIScrollView.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace Raven::lab
{
namespace
{
constexpr float PanelPadding = 12.0f;
constexpr float RowSpacing = 6.0f;
constexpr float RowHeight = 30.0f;
constexpr float ContentWidth = 400.0f;
constexpr float HalfWidth = (ContentWidth - RowSpacing) * 0.5f;
constexpr float CaptionWidth = 60.0f;
constexpr double DefaultPointCount = 22.0;

const math::Vec4 PanelColor(0.115f, 0.125f, 0.15f, 1.0f);
const math::Vec4 HeadingColor(0.62f, 0.72f, 0.86f, 1.0f);
const math::Vec4 DelaunayColor(0.42f, 0.47f, 0.62f, 1.0f);
const math::Vec4 VoronoiColor(0.35f, 0.74f, 0.74f, 1.0f);
const math::Vec4 HullColor(0.93f, 0.62f, 0.24f, 1.0f);
const math::Vec4 CentroidColor(0.92f, 0.92f, 0.96f, 1.0f);
const math::Vec4 AreaTextColor(0.74f, 0.86f, 0.86f, 1.0f);
const math::Vec4 QueryColor(1.0f, 0.95f, 0.45f, 1.0f);
constexpr float CellAlpha = 0.13f;
constexpr float SelectedCellAlpha = 0.34f;
// 前回の入力の結果は暗く描き、現在の結果と見分けられるようにします。
constexpr float PreviousResultBrightness = 0.45f;

UIElement* AddRow(UIElement& parent)
{
    auto row = CreateScope<UIElement>();
    row->SetLayoutMode(UILayoutMode::Horizontal);
    row->SetSpacing(RowSpacing);
    return parent.AddChild(std::move(row));
}

UILabel* AddLabel(UIElement& parent, const Ref<UIFontAtlas>& font, const char* pText, float width)
{
    auto label = CreateScope<UILabel>();
    label->SetFont(font);
    label->SetText(pText);
    label->SetBaselineOffset(20.0f);
    label->SetPreferredSize(math::Vec2(width, RowHeight));
    label->SetHitTestVisible(false);
    return static_cast<UILabel*>(parent.AddChild(std::move(label)));
}

void AddHeading(UIElement& parent, const Ref<UIFontAtlas>& font, const char* pText)
{
    AddLabel(parent, font, pText, ContentWidth)->SetTextColor(HeadingColor);
}

void AddButton(UIElement& parent, const Ref<UIFontAtlas>& font, const char* pCaption, float width, UIButton::ClickHandler handler)
{
    auto button = CreateScope<UIButton>();
    button->SetPreferredSize(math::Vec2(width, RowHeight));
    button->SetOnClick(std::move(handler));
    auto label = CreateScope<UILabel>();
    label->SetFont(font);
    label->SetText(pCaption);
    label->SetPosition(math::Vec2(10.0f, 4.0f));
    label->SetHitTestVisible(false);
    button->AddChild(std::move(label));
    parent.AddChild(std::move(button));
}

UIInputNumber* AddNumberInput(UIElement& parent, const Ref<UIFontAtlas>& font, const char* pCaption, double minimum, double maximum)
{
    const float inputWidth = HalfWidth - CaptionWidth;
    auto row = CreateScope<UIElement>();
    row->SetLayoutMode(UILayoutMode::Horizontal);
    AddLabel(*row, font, pCaption, CaptionWidth);
    auto input = CreateScope<UIInputNumber>();
    input->SetFont(font);
    input->SetPreferredSize(math::Vec2(inputWidth, RowHeight));
    // 内側の入力欄は固定幅で生成されるため、外側と同じ大きさにし、行の幅が広がらないようにします。
    input->GetInputText().SetSize(math::Vec2(inputWidth, RowHeight));
    input->GetInputText().SetAffectsParentMeasure(false);
    input->SetRange(minimum, maximum);
    UIInputNumber* pInput = input.get();
    row->AddChild(std::move(input));
    parent.AddChild(std::move(row));
    return pInput;
}

math::Vec4 GetCellColor(LabTeam team, float alpha)
{
    switch (team)
    {
    case LabTeam::A:
        return math::Vec4(1.0f, 0.38f, 0.36f, alpha);
    case LabTeam::B:
        return math::Vec4(0.30f, 0.85f, 0.52f, alpha);
    case LabTeam::None:
        break;
    }
    return math::Vec4(0.35f, 0.62f, 0.95f, alpha);
}

math::Vec4 ApplyBrightness(const math::Vec4& color, float brightness)
{
    return math::Vec4(color.x * brightness, color.y * brightness, color.z * brightness, color.w);
}

std::string FormatArea(double area)
{
    char text[48]{};
    std::snprintf(text, sizeof(text), "%.6g m2", area);
    return text;
}
}

GeometryLabPanel::GeometryLabPanel(LabSession& session, const GeometryLabRunner& runner)
    : m_Session(session)
    , m_Runner(runner)
{
}

Scope<UIElement> GeometryLabPanel::Create(const Ref<UIFontAtlas>& font)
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
    AddDisplayControls(*content, font);
    AddExampleControls(*content, font);
    AddRegionControls(*content, font);
    scrollView->SetContent(std::move(content));
    panel->AddChild(std::move(scrollView));
    Synchronize();
    return panel;
}

void GeometryLabPanel::Reset()
{
    m_pMethodCombo = nullptr;
    m_pCountInput = nullptr;
    m_pSeedInput = nullptr;
    m_pMinimumXInput = nullptr;
    m_pMinimumYInput = nullptr;
    m_pMaximumXInput = nullptr;
    m_pMaximumYInput = nullptr;
    m_ShownRegion.reset();
    m_IsOverlayDirty = true;
}

void GeometryLabPanel::Synchronize()
{
    if (m_pMethodCombo == nullptr)
    {
        return;
    }
    const LabInput& input = m_Session.GetInput();
    const auto method = std::find(LabGeometryMethods.begin(), LabGeometryMethods.end(), input.m_Method);
    // 表示を合わせるだけの変更も通知されるため、通知側で現在の値と比べます。
    m_pMethodCombo->SetSelectedIndex(static_cast<std::size_t>(method - LabGeometryMethods.begin()));
    if (m_ShownRegion != input.m_Region)
    {
        // Applyを押すまでの未確定の値は、Session側の領域が変わったときだけ置き換えます。
        m_ShownRegion = input.m_Region;
        m_pMinimumXInput->SetValue(input.m_Region.m_Minimum.x);
        m_pMinimumYInput->SetValue(input.m_Region.m_Minimum.y);
        m_pMaximumXInput->SetValue(input.m_Region.m_Maximum.x);
        m_pMaximumYInput->SetValue(input.m_Region.m_Maximum.y);
    }
    if (m_QueryPosition.has_value() == true && m_QueriedRevision != m_Session.GetRevision())
    {
        UpdateNearestPoint();
    }
}

void GeometryLabPanel::SetQueryPosition(std::optional<math::DVec2> position)
{
    m_QueryPosition = position;
    UpdateNearestPoint();
}

std::optional<LabCanvasOverlay> GeometryLabPanel::TakeChangedOverlay()
{
    if (m_IsOverlayDirty == false && m_OverlayChangeSerial == m_Session.GetChangeSerial())
    {
        return std::nullopt;
    }
    m_IsOverlayDirty = false;
    m_OverlayChangeSerial = m_Session.GetChangeSerial();
    return CreateOverlay();
}

void GeometryLabPanel::AddDisplayControls(UIElement& parent, const Ref<UIFontAtlas>& font)
{
    AddHeading(parent, font, "Method");
    std::vector<std::string> methodNames;
    for (const LabGeometryMethod method : LabGeometryMethods)
    {
        methodNames.emplace_back(ToString(method));
    }
    auto methodCombo = CreateScope<UIComboBox>();
    methodCombo->SetFont(font);
    methodCombo->SetPreferredSize(math::Vec2(ContentWidth, RowHeight));
    methodCombo->SetOptions(std::move(methodNames));
    methodCombo->SetOnSelectionChanged([this](std::size_t index, const std::string&)
        {
            if (m_Session.GetInput().m_Method != LabGeometryMethods[index])
            {
                m_Session.SetMethod(LabGeometryMethods[index]);
            }
        });
    m_pMethodCombo = methodCombo.get();
    parent.AddChild(std::move(methodCombo));

    AddHeading(parent, font, "Layers");
    const auto addCheckbox = [&](UIElement& row, const char* pCaption, bool& value)
    {
        auto checkbox = CreateScope<UICheckbox>();
        checkbox->SetPreferredSize(math::Vec2(HalfWidth, RowHeight));
        checkbox->SetCaption(pCaption, font);
        checkbox->SetChecked(value);
        checkbox->SetOnToggle([this, &value](bool isChecked)
            {
                value = isChecked;
                m_IsOverlayDirty = true;
            });
        row.AddChild(std::move(checkbox));
    };
    UIElement* pFirstRow = AddRow(parent);
    addCheckbox(*pFirstRow, "Delaunay", m_DisplayOptions.m_IsDelaunayVisible);
    addCheckbox(*pFirstRow, "Voronoi", m_DisplayOptions.m_IsVoronoiVisible);
    UIElement* pSecondRow = AddRow(parent);
    addCheckbox(*pSecondRow, "Convex hull", m_DisplayOptions.m_IsHullVisible);
    addCheckbox(*pSecondRow, "Centroid", m_DisplayOptions.m_IsCentroidVisible);
    addCheckbox(*AddRow(parent), "Area", m_DisplayOptions.m_IsAreaVisible);
}

void GeometryLabPanel::AddExampleControls(UIElement& parent, const Ref<UIFontAtlas>& font)
{
    AddHeading(parent, font, "Examples");
    UIElement* pRow = nullptr;
    for (std::size_t index = 0u; index < GeometryLabPresets.size(); ++index)
    {
        if (index % 2u == 0u)
        {
            pRow = AddRow(parent);
        }
        const GeometryLabPreset preset = GeometryLabPresets[index];
        AddButton(*pRow, font, ToString(preset), HalfWidth, [this, preset]() { LoadExample(CreateGeometryLabPreset(preset)); });
    }

    AddHeading(parent, font, "Random points in the region");
    UIElement* pInputRow = AddRow(parent);
    m_pCountInput = AddNumberInput(*pInputRow, font, "Count", 0.0, static_cast<double>(LabSession::s_MaxPointCount));
    m_pCountInput->SetValue(DefaultPointCount);
    m_pSeedInput = AddNumberInput(*pInputRow, font, "Seed", 0.0, static_cast<double>(LabSession::s_MaxSeed));
    AddButton(parent, font, "Generate", HalfWidth, [this]()
        {
            const auto count = static_cast<std::size_t>(m_pCountInput->GetValue());
            const auto seed = static_cast<std::uint64_t>(m_pSeedInput->GetValue());
            LoadExample(CreateRandomGeometryLabInput(m_Session.GetInput().m_Region, count, seed));
        });
}

void GeometryLabPanel::AddRegionControls(UIElement& parent, const Ref<UIFontAtlas>& font)
{
    constexpr double maximum = LabSession::s_MaxCoordinate;
    AddHeading(parent, font, "Region (m)");
    UIElement* pMinimumRow = AddRow(parent);
    m_pMinimumXInput = AddNumberInput(*pMinimumRow, font, "Min X", -maximum, maximum);
    m_pMinimumYInput = AddNumberInput(*pMinimumRow, font, "Min Y", -maximum, maximum);
    UIElement* pMaximumRow = AddRow(parent);
    m_pMaximumXInput = AddNumberInput(*pMaximumRow, font, "Max X", -maximum, maximum);
    m_pMaximumYInput = AddNumberInput(*pMaximumRow, font, "Max Y", -maximum, maximum);
    AddButton(parent, font, "Apply region", HalfWidth, [this]() { ApplyRegion(); });
}

void GeometryLabPanel::LoadExample(LabInput input)
{
    const LabRegion previousRegion = m_Session.GetInput().m_Region;
    if (m_Session.LoadExample(std::move(input)) == true && m_Session.GetInput().m_Region != previousRegion
        && m_OnFitRequested != nullptr)
    {
        m_OnFitRequested();
    }
}

void GeometryLabPanel::ApplyRegion()
{
    // 最小値と最大値をまとめて渡し、片方だけ変えた途中の領域を作りません。
    const LabRegion region
    {
        math::DVec2(m_pMinimumXInput->GetValue(), m_pMinimumYInput->GetValue()),
        math::DVec2(m_pMaximumXInput->GetValue(), m_pMaximumYInput->GetValue())
    };
    if (m_Session.SetRegion(region) == true && m_OnFitRequested != nullptr)
    {
        m_OnFitRequested();
    }
}

void GeometryLabPanel::UpdateNearestPoint()
{
    m_QueriedRevision = m_Session.GetRevision();
    m_NearestPointId = m_QueryPosition.has_value() == true
        ? FindNearestLabPoint(m_Session.GetInput(), *m_QueryPosition) : LabPointId{};
    m_IsOverlayDirty = true;
}

LabCanvasOverlay GeometryLabPanel::CreateOverlay() const
{
    LabCanvasOverlay overlay;
    if (m_QueryPosition.has_value() == true)
    {
        overlay.m_Markers.push_back({ *m_QueryPosition, QueryColor, 5.0 });
        if (const LabPoint* pNearest = m_Session.GetInput().Find(m_NearestPointId); pNearest != nullptr)
        {
            overlay.m_Lines.push_back({ *m_QueryPosition, pNearest->m_Position, QueryColor, 2.0f });
        }
    }
    const std::optional<GeometryLabResult>& result = m_Runner.GetResult();
    if (result.has_value() == false)
    {
        return overlay;
    }
    const float brightness = m_Runner.IsResultCurrent() == true ? 1.0f : PreviousResultBrightness;
    const auto addLine = [&](const math::DVec2& start, const math::DVec2& end, const math::Vec4& color, float width)
    {
        overlay.m_Lines.push_back({ start, end, ApplyBrightness(color, brightness), width });
    };
    const GeometryLabCell* pSelectedCell = result->FindCell(m_Session.GetSelectedPointId());
    for (const GeometryLabCell& cell : result->m_Cells)
    {
        if (m_DisplayOptions.m_IsVoronoiVisible == true)
        {
            const float alpha = &cell == pSelectedCell ? SelectedCellAlpha : CellAlpha;
            overlay.m_Polygons.push_back({ cell.m_Polygon,
                ApplyBrightness(GetCellColor(result->m_Input.Find(cell.m_PointId)->m_Team, alpha), brightness) });
            for (std::size_t index = 0u; index < cell.m_Polygon.size(); ++index)
            {
                addLine(cell.m_Polygon[index], cell.m_Polygon[(index + 1u) % cell.m_Polygon.size()], VoronoiColor, 1.5f);
            }
        }
        if (m_DisplayOptions.m_IsCentroidVisible == true)
        {
            overlay.m_Markers.push_back({ cell.m_Centroid, ApplyBrightness(CentroidColor, brightness), 3.0 });
        }
        if (m_DisplayOptions.m_IsAreaVisible == true)
        {
            overlay.m_Texts.push_back({ result->m_Input.Find(cell.m_PointId)->m_Position, FormatArea(cell.m_Area),
                ApplyBrightness(AreaTextColor, brightness) });
        }
    }
    if (m_DisplayOptions.m_IsDelaunayVisible == true)
    {
        for (const std::array<LabPointId, 2>& edge : result->m_Edges)
        {
            addLine(result->m_Input.Find(edge[0])->m_Position, result->m_Input.Find(edge[1])->m_Position, DelaunayColor, 1.5f);
        }
    }
    if (m_DisplayOptions.m_IsHullVisible == true)
    {
        for (std::size_t index = 0u; index < result->m_Hull.size(); ++index)
        {
            const LabPointId next = result->m_Hull[(index + 1u) % result->m_Hull.size()];
            addLine(result->m_Input.Find(result->m_Hull[index])->m_Position, result->m_Input.Find(next)->m_Position, HullColor, 3.0f);
        }
    }
    return overlay;
}

}
