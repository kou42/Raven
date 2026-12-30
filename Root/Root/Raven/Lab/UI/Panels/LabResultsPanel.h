#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Lab/Core/LabSession.h"

namespace Raven
{
class UIElement;
class UIFontAtlas;
class UILabel;
}

namespace Raven::lab
{

// 入力の状態と、計算結果が現在の入力に対応しているかを表示するPanelです。
class LabResultsPanel final
{
public:
    explicit LabResultsPanel(const LabSession& session);

    Scope<UIElement> Create(const Ref<UIFontAtlas>& font);
    void Reset();
    void Synchronize();

private:
    const LabSession& m_Session;
    UILabel* m_pInputLabel = nullptr;
    UILabel* m_pStatusLabel = nullptr;
    UILabel* m_pResultLabel = nullptr;
    std::uint64_t m_ShownChangeSerial = 0u;
};

}
