#include "Raven/Lab/UI/LabLayer.h"

#include "Raven/Core/Application.h"
#include "Raven/Lab/Core/LabToolDescriptor.h"
#include "Raven/Lab/UI/LabCanvas2D.h"
#include "Raven/UI/Core/UIContext.h"
#include "Raven/UI/Docking/UIDockSpace.h"
#include "Raven/UI/Widgets/UIButton.h"
#include "Raven/UI/Widgets/UILabel.h"
#include "Raven/UI/Widgets/UIMenuBar.h"
#include "Raven/UI/Widgets/UIPanel.h"

#include <algorithm>
#include <iostream>
#include <optional>
#include <utility>

namespace Raven::lab
{
namespace
{
constexpr float MenuBarHeight = 34.0f;
constexpr float ToolbarHeight = 40.0f;
constexpr float ToolbarPadding = 5.0f;
constexpr float ToolbarSpacing = 6.0f;
constexpr float ToolbarButtonHeight = 30.0f;
constexpr float ToolNameWidth = 110.0f;

const math::Vec4 RootColor(0.09f, 0.10f, 0.12f, 1.0f);
const math::Vec4 ToolbarColor(0.13f, 0.14f, 0.17f, 1.0f);
const math::Vec4 ButtonColor(0.24f, 0.24f, 0.28f, 1.0f);
const math::Vec4 ActiveButtonColor(0.18f, 0.42f, 0.68f, 1.0f);

std::uint64_t ToTabValue(LabDockTabId id)
{
    return static_cast<std::uint64_t>(id);
}
}

LabLayer::LabLayer(Application& application)
    : m_Application(application)
    , m_Runner(m_Session)
    , m_GeometryPanel(m_Session, m_Runner)
    , m_InspectorPanel(m_Session, m_Runner)
    , m_ResultsPanel(m_Session, m_Runner)
    , m_DockLayoutPath(LabDockLayoutFileName)
{
}

LabLayer::~LabLayer() = default;

void LabLayer::OnAttach()
{
    // Labは背景を不透明に塗り、DebugビルドのApplicationが追加する検証用Panelを覆います。
    auto root = CreateScope<UIPanel>();
    root->SetBackgroundColor(RootColor);
    root->SetLayoutMode(UILayoutMode::Absolute);
    root->SetClipChildren(true);
    UIElement* pRoot = root.get();

    m_pMenuBar = pRoot->AddChild(CreateMenuBar());
    m_pToolbar = pRoot->AddChild(CreateToolbar());
    auto hiddenHost = CreateScope<UIElement>();
    hiddenHost->SetVisible(false);
    hiddenHost->SetAffectsParentMeasure(false);
    m_pHiddenHost = pRoot->AddChild(std::move(hiddenHost));
    auto dockSpace = CreateScope<UIDockSpace>();
    dockSpace->SetFont(m_Application.GetRuntimeUIFont());
    dockSpace->SetPosition(math::Vec2(0.0f, MenuBarHeight + ToolbarHeight));
    m_pDockSpace = dockSpace.get();
    pRoot->AddChild(std::move(dockSpace));

    if (RestoreDockLayout() == false)
    {
        std::cerr << "[Raven Lab] Dock layout could not be created.\n";
        ReleaseWidgets();
        return;
    }
    m_pRoot = m_Application.GetUIContext().AddRootChild(std::move(root));
    if (m_pRoot == nullptr)
    {
        std::cerr << "[Raven Lab] UI could not be attached.\n";
        ReleaseWidgets();
        return;
    }
    SelectTool(LabCanvasTool::Select);
}

void LabLayer::OnDetach()
{
    if (m_pRoot == nullptr)
    {
        return;
    }
    std::string diagnostic;
    if (SaveDockSnapshot(m_DockLayoutPath, m_pDockSpace->SaveSnapshot(), &diagnostic) == false)
    {
        std::cerr << "[Raven Lab] Dock layout save failed: " << diagnostic << '\n';
    }
    // UI TreeはLabLayerより長生きするUIContextにあるため、ここで明示的に破棄します。
    // CanvasはSessionを参照するので、Sessionより先に破棄する必要もあります。
    UIElement* pRoot = m_pRoot;
    ReleaseWidgets();
    if (pRoot->GetParent() != nullptr)
    {
        pRoot->GetParent()->RemoveChild(pRoot);
    }
}

void LabLayer::OnUpdate(float dt)
{
    static_cast<void>(dt);
    UpdateGeometry();
}

void LabLayer::OnRavenUIRender(float dt)
{
    static_cast<void>(dt);
    if (m_pRoot == nullptr)
    {
        return;
    }
    // 点の移動中は計算せず、確定した入力だけを使います。
    m_Runner.Update();
    m_GeometryPanel.Synchronize();
    if (std::optional<LabCanvasOverlay> overlay = m_GeometryPanel.TakeChangedOverlay(); overlay.has_value() == true)
    {
        m_pCanvas->SetOverlay(std::move(*overlay));
        m_ResultsPanel.ShowNearestPoint(m_GeometryPanel.GetQueryPosition(), m_GeometryPanel.GetNearestPointId());
    }
    m_pCanvas->Synchronize();
    m_InspectorPanel.Synchronize();
    m_ResultsPanel.Synchronize();
}

bool LabLayer::OnUIKeyEvent(const UIKeyEvent& event)
{
    // 文字入力中のDeleteやCtrl+Zを、点の削除や入力値のUndoとして扱いません。
    if (m_pRoot == nullptr || event.Pressed == false || event.Context != &m_Application.GetUIContext()
        || event.Context->IsTextInputFocused() == true)
    {
        return false;
    }
    if (event.Key == UIKey::Delete)
    {
        RemoveSelectedPoint();
        return true;
    }
    if (event.Control == true && (event.Key == UIKey::Y || (event.Key == UIKey::Z && event.Shift == true)))
    {
        m_Session.Redo();
        return true;
    }
    if (event.Control == true && event.Key == UIKey::Z)
    {
        m_Session.Undo();
        return true;
    }
    return false;
}

Scope<UIElement> LabLayer::CreateTabContent(LabDockTabId id)
{
    const Ref<UIFontAtlas>& font = m_Application.GetRuntimeUIFont();
    Scope<UIElement> content;
    switch (id)
    {
    case LabDockTabId::Canvas:
    {
        auto canvas = CreateScope<LabCanvas2D>(m_Session, font);
        m_pCanvas = canvas.get();
        m_pCanvas->SetOnQuery([this](const math::DVec2& position) { m_GeometryPanel.SetQueryPosition(position); });
        content = std::move(canvas);
        break;
    }
    case LabDockTabId::Inspector:
        content = m_InspectorPanel.Create(font);
        break;
    case LabDockTabId::Results:
        content = m_ResultsPanel.Create(font);
        break;
    case LabDockTabId::Geometry:
        m_GeometryPanel.SetOnFitRequested([this]() { m_pCanvas->RequestFit(); });
        m_GeometryPanel.SetOnCompareRequested([this]()
            {
                m_ResultsPanel.ShowComparison(CompareGeometryLabMethods(m_Session.GetInput()));
            });
        content = m_GeometryPanel.Create(font);
        break;
    }
    if (content != nullptr)
    {
        content->SetHorizontalAlignment(UIAlignment::Stretch);
        content->SetVerticalAlignment(UIAlignment::Stretch);
    }
    return content;
}

Scope<UIElement> LabLayer::CreateMenuBar()
{
    auto menuBar = CreateScope<UIMenuBar>();
    menuBar->SetFont(m_Application.GetRuntimeUIFont());
    const std::size_t viewMenu = menuBar->AddMenu("View");
    for (const LabDockTabId id : LabDockTabIds)
    {
        menuBar->AddItem(viewMenu, GetLabDockTabTitle(id), [this, id]() { ToggleTab(id); });
    }
    return menuBar;
}

Scope<UIElement> LabLayer::CreateToolbar()
{
    auto toolbar = CreateScope<UIPanel>();
    toolbar->SetBackgroundColor(ToolbarColor);
    toolbar->SetPosition(math::Vec2(0.0f, MenuBarHeight));
    toolbar->SetLayoutMode(UILayoutMode::Horizontal);
    toolbar->SetPadding(ToolbarPadding);
    toolbar->SetSpacing(ToolbarSpacing);

    const Ref<UIFontAtlas>& font = m_Application.GetRuntimeUIFont();
    auto toolName = CreateScope<UILabel>();
    toolName->SetFont(font);
    const LabToolDescriptor* pDescriptor = FindLabToolDescriptor(m_Session.GetToolId());
    toolName->SetText(pDescriptor != nullptr ? std::string(pDescriptor->m_Name) : std::string("Lab"));
    toolName->SetBaselineOffset(20.0f);
    toolName->SetPreferredSize(math::Vec2(ToolNameWidth, ToolbarButtonHeight));
    toolName->SetHitTestVisible(false);
    toolbar->AddChild(std::move(toolName));

    const auto addButton = [&](const char* pCaption, float width, UIButton::ClickHandler handler)
    {
        auto button = CreateScope<UIButton>();
        button->SetPreferredSize(math::Vec2(width, ToolbarButtonHeight));
        button->SetOnClick(std::move(handler));
        auto label = CreateScope<UILabel>();
        label->SetFont(font);
        label->SetText(pCaption);
        label->SetPosition(math::Vec2(10.0f, 4.0f));
        label->SetHitTestVisible(false);
        button->AddChild(std::move(label));
        return static_cast<UIButton*>(toolbar->AddChild(std::move(button)));
    };
    m_pSelectButton = addButton("Select", 74.0f, [this]() { SelectTool(LabCanvasTool::Select); });
    m_pAddButton = addButton("Add point", 96.0f, [this]() { SelectTool(LabCanvasTool::AddPoint); });
    m_pQueryButton = addButton("Nearest", 84.0f, [this]() { SelectTool(LabCanvasTool::Query); });
    addButton("Delete", 74.0f, [this]() { RemoveSelectedPoint(); });
    addButton("Undo", 64.0f, [this]() { m_Session.Undo(); });
    addButton("Redo", 64.0f, [this]() { m_Session.Redo(); });
    addButton("Fit view", 84.0f, [this]() { m_pCanvas->RequestFit(); });
    addButton("Reset", 64.0f, [this]()
        {
            if (m_Session.ResetToExample() == true)
            {
                m_pCanvas->RequestFit();
            }
        });
    return toolbar;
}

bool LabLayer::RestoreDockLayout()
{
    UIDockSpaceSnapshot snapshot;
    const std::string diagnostic = LoadLabDockLayoutOrDefault(m_DockLayoutPath, snapshot);
    if (diagnostic.empty() == false)
    {
        std::cerr << "[Raven Lab] Dock layout recovered: " << diagnostic << '\n';
    }
    const auto createContent = [this](std::uint64_t, const UITabItem& tab)
    {
        return CreateTabContent(static_cast<LabDockTabId>(tab.Id));
    };
    if (m_pDockSpace->RestoreSnapshot(snapshot, createContent) == false)
    {
        // 復元の途中で作ったPanelは破棄済みなので、既定の配置で作り直します。
        std::cerr << "[Raven Lab] Dock layout was rejected; using the default layout.\n";
        if (m_pDockSpace->RestoreSnapshot(CreateDefaultLabDockLayout(), createContent) == false)
        {
            return false;
        }
    }
    // 保存時に非表示だったPanelも生成し、View Menuから表示できるようにします。
    for (const LabDockTabId id : LabDockTabIds)
    {
        if (IsTabVisible(id) == false)
        {
            m_HiddenTabs[ToTabValue(id)] = HiddenTab{ m_pHiddenHost->AddChild(CreateTabContent(id)), 0u };
        }
    }
    // Geometryがなかった版で保存した配置でも、計算の操作が見えるようにします。
    if (IsTabVisible(LabDockTabId::Geometry) == false)
    {
        for (const UIDockTabRecord& record : m_pDockSpace->SaveSnapshot().Tabs)
        {
            if (record.Tab.Id == ToTabValue(LabDockTabId::Inspector))
            {
                m_HiddenTabs[ToTabValue(LabDockTabId::Geometry)].m_ReturnLeafId = record.LeafId;
            }
        }
        ShowTab(LabDockTabId::Geometry);
    }
    return true;
}

bool LabLayer::IsTabVisible(LabDockTabId id) const
{
    const UIDockSpaceSnapshot snapshot = m_pDockSpace->SaveSnapshot();
    return std::any_of(snapshot.Tabs.begin(), snapshot.Tabs.end(),
        [id](const UIDockTabRecord& record) { return record.Tab.Id == ToTabValue(id); });
}

void LabLayer::ToggleTab(LabDockTabId id)
{
    if (IsTabVisible(id) == true)
    {
        HideTab(id);
    }
    else
    {
        ShowTab(id);
    }
}

void LabLayer::HideTab(LabDockTabId id)
{
    const UIDockSpaceSnapshot snapshot = m_pDockSpace->SaveSnapshot();
    const auto record = std::find_if(snapshot.Tabs.begin(), snapshot.Tabs.end(),
        [id](const UIDockTabRecord& candidate) { return candidate.Tab.Id == ToTabValue(id); });
    if (record == snapshot.Tabs.end())
    {
        return;
    }
    UITabItem tab;
    Scope<UIElement> content = m_pDockSpace->ExtractTabForWindow(record->LeafId, record->Tab.Id, tab);
    if (content != nullptr)
    {
        content->SetVisible(false);
        m_HiddenTabs[ToTabValue(id)] = HiddenTab{ m_pHiddenHost->AddChild(std::move(content)), record->LeafId };
    }
}

void LabLayer::ShowTab(LabDockTabId id)
{
    const auto hidden = m_HiddenTabs.find(ToTabValue(id));
    if (hidden == m_HiddenTabs.end())
    {
        return;
    }
    // 元のPaneがなくなっている場合は、残っている最初のPaneへ戻します。
    std::uint64_t leafId = 0u;
    for (const UIDockLayoutRecord& record : m_pDockSpace->SaveSnapshot().Structure)
    {
        if (record.Kind == UIDockNodeKind::Tabs && (leafId == 0u || record.Id == hidden->second.m_ReturnLeafId))
        {
            leafId = record.Id;
        }
    }
    if (leafId == 0u)
    {
        return;
    }
    Scope<UIElement> content = m_pHiddenHost->DetachChild(hidden->second.m_pContent);
    m_HiddenTabs.erase(hidden);
    content->SetVisible(true);
    if (m_pDockSpace->AddTab(leafId, ToTabValue(id), GetLabDockTabTitle(id), std::move(content), false) == true)
    {
        m_pDockSpace->SelectTab(leafId, ToTabValue(id));
    }
}

void LabLayer::SelectTool(LabCanvasTool tool)
{
    m_pCanvas->SetTool(tool);
    m_pSelectButton->SetNormalColor(tool == LabCanvasTool::Select ? ActiveButtonColor : ButtonColor);
    m_pAddButton->SetNormalColor(tool == LabCanvasTool::AddPoint ? ActiveButtonColor : ButtonColor);
    m_pQueryButton->SetNormalColor(tool == LabCanvasTool::Query ? ActiveButtonColor : ButtonColor);
    if (tool != LabCanvasTool::Query)
    {
        m_GeometryPanel.SetQueryPosition(std::nullopt);
    }
}

void LabLayer::RemoveSelectedPoint()
{
    if (m_Session.GetSelectedPointId().IsValid() == true)
    {
        m_Session.RemovePoint(m_Session.GetSelectedPointId());
    }
}

void LabLayer::UpdateGeometry()
{
    if (m_pRoot == nullptr)
    {
        return;
    }
    // UIContextはフレームの先頭でWindowの論理サイズへ更新済みです。
    const math::Vec2& size = m_Application.GetUIContext().GetViewportSize();
    m_pRoot->SetSize(size);
    m_pMenuBar->SetSize(math::Vec2(size.x, MenuBarHeight));
    m_pToolbar->SetSize(math::Vec2(size.x, ToolbarHeight));
    m_pDockSpace->SetSize(math::Vec2(size.x, std::max(0.0f, size.y - MenuBarHeight - ToolbarHeight)));
}

void LabLayer::ReleaseWidgets()
{
    m_GeometryPanel.Reset();
    m_InspectorPanel.Reset();
    m_ResultsPanel.Reset();
    m_HiddenTabs.clear();
    m_pRoot = nullptr;
    m_pMenuBar = nullptr;
    m_pToolbar = nullptr;
    m_pHiddenHost = nullptr;
    m_pDockSpace = nullptr;
    m_pCanvas = nullptr;
    m_pSelectButton = nullptr;
    m_pAddButton = nullptr;
    m_pQueryButton = nullptr;
}

}
