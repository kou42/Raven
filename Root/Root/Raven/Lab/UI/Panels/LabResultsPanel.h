#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Lab/Geometry/GeometryLabAdapter.h"

#include <cstdint>
#include <optional>

namespace Raven
{
class UIElement;
class UIFontAtlas;
class UILabel;
}

namespace Raven::lab
{

// 入力の状態、計算結果の要約、結果が現在の入力に対応しているかを表示するPanelです。
class LabResultsPanel final
{
public:
    LabResultsPanel(const LabSession& session, const GeometryLabRunner& runner);

    Scope<UIElement> Create(const Ref<UIFontAtlas>& font);
    void Reset();
    void Synchronize();
    // 指定した位置に最も近い点の表示です。位置がない場合は操作の説明を表示します。
    void ShowNearestPoint(const std::optional<math::DVec2>& position, LabPointId nearest);

private:
    void ShowGeometry();

    const LabSession& m_Session;
    const GeometryLabRunner& m_Runner;
    UILabel* m_pInputLabel = nullptr;
    UILabel* m_pStatusLabel = nullptr;
    UILabel* m_pResultLabel = nullptr;
    UILabel* m_pCountLabel = nullptr;
    UILabel* m_pAreaLabel = nullptr;
    UILabel* m_pTimeLabel = nullptr;
    UILabel* m_pNearestLabel = nullptr;
    std::uint64_t m_ShownChangeSerial = 0u;
};

}
