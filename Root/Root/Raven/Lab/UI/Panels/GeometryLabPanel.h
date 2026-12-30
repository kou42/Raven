#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Lab/Geometry/GeometryLabAdapter.h"
#include "Raven/Lab/Geometry/GeometryLabExport.h"
#include "Raven/Lab/Geometry/GeometryLabPresets.h"
#include "Raven/Lab/UI/LabCanvas2D.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace Raven
{
class UIComboBox;
class UIElement;
class UIFontAtlas;
class UIInputNumber;
class UIInputText;
class UILabel;
}

namespace Raven::lab
{

// 計算方式、表示する図形、例題、領域、ファイルを操作するPanelです。Canvasへ重ねる図形もここで作ります。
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
    void SetOnCompareRequested(std::function<void()> handler) { m_OnCompareRequested = std::move(handler); }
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
    void AddFileControls(UIElement& parent, const Ref<UIFontAtlas>& font);
    void LoadExample(LabInput input);
    void ApplyRegion();
    void SaveSession();
    void LoadSession();
    void ExportCsv();
    void ExportSvg();
    // 画面のファイル名から保存先を作ります。使えない名前では理由を表示して値を返しません。
    std::optional<std::filesystem::path> MakePath(std::string_view extension);
    void SaveFile(const std::filesystem::path& path, const std::string& text);
    void ShowFileMessage(std::string message);
    void UpdateNearestPoint();
    LabCanvasOverlay CreateOverlay() const;

    LabSession& m_Session;
    const GeometryLabRunner& m_Runner;
    std::function<void()> m_OnFitRequested;
    std::function<void()> m_OnCompareRequested;
    GeometryLabDisplayOptions m_DisplayOptions;
    std::optional<math::DVec2> m_QueryPosition;
    LabPointId m_NearestPointId;
    std::uint64_t m_QueriedRevision = 0u;
    bool m_IsOverlayDirty = true;
    std::uint64_t m_OverlayChangeSerial = 0u;
    std::optional<LabRegion> m_ShownRegion;
    // 同じ保存先を続けて指定した場合だけ、既存のファイルを上書きします。
    std::filesystem::path m_OverwritePath;
    // 以下のWidgetはUI Treeが所有します。
    UIComboBox* m_pMethodCombo = nullptr;
    UIInputNumber* m_pCountInput = nullptr;
    UIInputNumber* m_pSeedInput = nullptr;
    UIInputNumber* m_pMinimumXInput = nullptr;
    UIInputNumber* m_pMinimumYInput = nullptr;
    UIInputNumber* m_pMaximumXInput = nullptr;
    UIInputNumber* m_pMaximumYInput = nullptr;
    UIInputText* m_pFileNameInput = nullptr;
    UILabel* m_pFileMessageLabel = nullptr;
};

}
