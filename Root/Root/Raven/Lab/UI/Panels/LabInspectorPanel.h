#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Lab/Core/LabSession.h"

namespace Raven
{
class UIElement;
class UIFontAtlas;
class UIInputNumber;
class UILabel;
}

namespace Raven::lab
{

// 選択中の点のIDと座標を表示し、数値で編集するPanelです。
// Sessionを借用します。表示中のWidgetはUI Treeが所有します。
class LabInspectorPanel final
{
public:
    explicit LabInspectorPanel(LabSession& session);

    // 表示内容を生成します。返したWidgetの破棄後は、Resetを呼ぶまでSynchronizeを呼べません。
    Scope<UIElement> Create(const Ref<UIFontAtlas>& font);
    void Reset();
    void Synchronize();

private:
    void CommitCoordinate(bool isX, double value);

    LabSession& m_Session;
    UILabel* m_pTitleLabel = nullptr;
    UIElement* m_pCoordinateRows = nullptr;
    UIInputNumber* m_pInputX = nullptr;
    UIInputNumber* m_pInputY = nullptr;
    LabPointId m_ShownPointId;
    std::uint64_t m_ShownChangeSerial = 0u;
};

}
