#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Lab/Geometry/GeometryLabAdapter.h"

namespace Raven
{
class UIComboBox;
class UIElement;
class UIFontAtlas;
class UIInputNumber;
class UILabel;
}

namespace Raven::lab
{

// 選択中の点のID、座標、チームの編集と、その点のセルの計算結果を表示するPanelです。
// SessionとRunnerを借用します。表示中のWidgetはUI Treeが所有します。
class LabInspectorPanel final
{
public:
    LabInspectorPanel(LabSession& session, const GeometryLabRunner& runner);

    // 表示内容を生成します。返したWidgetの破棄後は、Resetを呼ぶまでSynchronizeを呼べません。
    Scope<UIElement> Create(const Ref<UIFontAtlas>& font);
    void Reset();
    void Synchronize();

private:
    void CommitCoordinate(bool isX, double value);

    void ShowCell(LabPointId id);

    LabSession& m_Session;
    const GeometryLabRunner& m_Runner;
    UILabel* m_pTitleLabel = nullptr;
    UIElement* m_pPointRows = nullptr;
    UIInputNumber* m_pInputX = nullptr;
    UIInputNumber* m_pInputY = nullptr;
    UIComboBox* m_pTeamCombo = nullptr;
    UILabel* m_pAreaLabel = nullptr;
    UILabel* m_pCentroidLabel = nullptr;
    UILabel* m_pNeighborLabel = nullptr;
    LabPointId m_ShownPointId;
    std::uint64_t m_ShownChangeSerial = 0u;
};

}
