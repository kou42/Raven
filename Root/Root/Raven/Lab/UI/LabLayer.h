#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Renderer/Layer/Layer.h"
#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Lab/Geometry/GeometryLabAdapter.h"
#include "Raven/Lab/UI/LabDockLayout.h"
#include "Raven/Lab/UI/Panels/GeometryLabPanel.h"
#include "Raven/Lab/UI/Panels/LabInspectorPanel.h"
#include "Raven/Lab/UI/Panels/LabResultsPanel.h"

#include <string>
#include <unordered_map>

namespace Raven
{
class Application;
class UIButton;
class UIDockSpace;
class UIElement;
}

namespace Raven::lab
{

class LabCanvas2D;
enum class LabCanvasTool;

// Raven Labの画面です。Applicationが所有し、通常のEditorやSceneがない状態で動作します。
//
// 入力値と履歴はLabSessionが所有し、WidgetはUI Treeが所有します。
// OnDetachでは配置を保存した後、Widgetへの参照とUI Treeを解放します。
// Applicationはこの処理の後にUIの描画資源を解放します。
class LabLayer final : public Layer
{
public:
    explicit LabLayer(Application& application);
    ~LabLayer() override;

    void OnAttach() override;
    void OnDetach() override;
    void OnUpdate(float dt) override;
    void OnRavenUIRender(float dt) override;
    bool OnUIKeyEvent(const UIKeyEvent& event) override;

private:
    struct HiddenTab
    {
        UIElement* m_pContent = nullptr;
        std::uint64_t m_ReturnLeafId = 0u;
    };

    Scope<UIElement> CreateTabContent(LabDockTabId id);
    Scope<UIElement> CreateMenuBar();
    Scope<UIElement> CreateToolbar();
    bool RestoreDockLayout();
    bool IsTabVisible(LabDockTabId id) const;
    void ToggleTab(LabDockTabId id);
    void HideTab(LabDockTabId id);
    void ShowTab(LabDockTabId id);
    void SelectTool(LabCanvasTool tool);
    void RemoveSelectedPoint();
    void UpdateGeometry();
    void ReleaseWidgets();

    Application& m_Application;
    LabSession m_Session;
    // Sessionを参照するため、Sessionの後に宣言します。
    GeometryLabRunner m_Runner;
    GeometryLabPanel m_GeometryPanel;
    LabInspectorPanel m_InspectorPanel;
    LabResultsPanel m_ResultsPanel;
    std::string m_DockLayoutPath;
    std::unordered_map<std::uint64_t, HiddenTab> m_HiddenTabs;
    // 以下のWidgetはUI Treeが所有します。
    UIElement* m_pRoot = nullptr;
    UIElement* m_pMenuBar = nullptr;
    UIElement* m_pToolbar = nullptr;
    UIElement* m_pHiddenHost = nullptr;
    UIDockSpace* m_pDockSpace = nullptr;
    LabCanvas2D* m_pCanvas = nullptr;
    UIButton* m_pSelectButton = nullptr;
    UIButton* m_pAddButton = nullptr;
    UIButton* m_pQueryButton = nullptr;
};

}
