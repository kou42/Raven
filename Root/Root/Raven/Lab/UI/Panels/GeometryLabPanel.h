#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Lab/Geometry/GeometryLabAdapter.h"
#include "Raven/Lab/Geometry/GeometryLabPresets.h"
#include "Raven/Lab/UI/LabCanvas2D.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

namespace Raven
{
class UIComboBox;
class UIElement;
class UIFontAtlas;
class UIInputNumber;
}

namespace Raven::lab
{

struct GeometryLabDisplayOptions
{
    bool m_IsDelaunayVisible = true;
    bool m_IsVoronoiVisible = true;
    bool m_IsHullVisible = false;
    bool m_IsCentroidVisible = false;
    bool m_IsAreaVisible = false;
};

// 計算方式、表示する図形、例題、領域を操作するPanelです。Canvasへ重ねる図形もここで作ります。
// SessionとRunnerを借用します。両方ともこのPanelより長く生存する必要があります。
class GeometryLabPanel final
{
public:
    GeometryLabPanel(LabSession& session, const GeometryLabRunner& runner);

    Scope<UIElement> Create(const Ref<UIFontAtlas>& font);
    void Reset();
    void Synchronize();

    // 領域が大きく変わる操作の後に呼びます。
    void SetOnFitRequested(std::function<void()> handler) { m_OnFitRequested = std::move(handler); }
    // 指定した位置に最も近い点を調べ、入力が変わった後も表示を保ちます。
    void SetQueryPosition(std::optional<math::DVec2> position);
    // 前回の呼び出しから表示が変わった場合だけ、図形を作り直して返します。
    std::optional<LabCanvasOverlay> TakeChangedOverlay();

    const std::optional<math::DVec2>& GetQueryPosition() const { return m_QueryPosition; }
    LabPointId GetNearestPointId() const { return m_NearestPointId; }

private:
    void AddDisplayControls(UIElement& parent, const Ref<UIFontAtlas>& font);
    void AddExampleControls(UIElement& parent, const Ref<UIFontAtlas>& font);
    void AddRegionControls(UIElement& parent, const Ref<UIFontAtlas>& font);
    void LoadExample(LabInput input);
    void ApplyRegion();
    void UpdateNearestPoint();
    LabCanvasOverlay CreateOverlay() const;

    LabSession& m_Session;
    const GeometryLabRunner& m_Runner;
    std::function<void()> m_OnFitRequested;
    GeometryLabDisplayOptions m_DisplayOptions;
    std::optional<math::DVec2> m_QueryPosition;
    LabPointId m_NearestPointId;
    std::uint64_t m_QueriedRevision = 0u;
    bool m_IsOverlayDirty = true;
    std::uint64_t m_OverlayChangeSerial = 0u;
    std::optional<LabRegion> m_ShownRegion;
    // 以下のWidgetはUI Treeが所有します。
    UIComboBox* m_pMethodCombo = nullptr;
    UIInputNumber* m_pCountInput = nullptr;
    UIInputNumber* m_pSeedInput = nullptr;
    UIInputNumber* m_pMinimumXInput = nullptr;
    UIInputNumber* m_pMinimumYInput = nullptr;
    UIInputNumber* m_pMaximumXInput = nullptr;
    UIInputNumber* m_pMaximumYInput = nullptr;
};

}
