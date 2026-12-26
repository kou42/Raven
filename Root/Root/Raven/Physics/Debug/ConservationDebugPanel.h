#pragma once

#include "Raven/Physics/Debug/ConservationDebugReport.h"
#include "Raven/UI/Immediate/UIImmediateContext.h"

#include <algorithm>
#include <string>

namespace Raven::ph
{
// 最新の採取結果を表示する。UIContextのBeginFrameより前に、開始済みのImmediate Frame内で呼ぶ。
// 結果がまだない場合や、登録した対象が破棄された場合も、その状態を表示する。
inline void DrawConservationDebugPanel(UIImmediateContext& immediate, const ConservationMonitorReport* pReport,
    const Ref<UIFontAtlas>& font, const math::Vec2& position = math::Vec2(16.0f, 16.0f))
{
    // 下に続くPhysics Debugのパネルと重ならない件数。
    constexpr std::size_t MaximumRows = 5;
    constexpr std::size_t LinesPerRow = 2;
    constexpr float Width = 1180.0f;
    constexpr float LineHeight = 20.0f;
    constexpr float FrameHeight = 16.0f;
    const std::size_t rowCount = pReport != nullptr ? pReport->m_Rows.size() : 0;
    const std::size_t lineCount = LinesPerRow * std::min(rowCount, MaximumRows) + 2;
    UIPanel* pPanel = immediate.BeginPanel("conservation-debug", position,
        math::Vec2(Width, FrameHeight + LineHeight * static_cast<float>(lineCount)));
    if (pPanel == nullptr)
    {
        return;
    }
    pPanel->SetSpacing(0.0f);
    pPanel->SetBackgroundColor(math::Vec4(0.07f, 0.10f, 0.16f, 0.94f));
    const auto addLine = [&](const std::string& id, const std::string& text)
    {
        UILabel* pLabel = immediate.Text(id, text, font);
        if (pLabel != nullptr)
        {
            pLabel->SetPreferredSize(math::Vec2(Width - LineHeight, LineHeight));
        }
    };
    addLine("summary", pReport != nullptr ? FormatConservationReport(*pReport) : std::string("Conservation: no sample"));

    // 件数が多い場合は、確認が必要な行を先に表示する。
    std::size_t shown = 0;
    for (const bool showsPassed : {false, true})
    {
        for (std::size_t i = 0; i < rowCount && shown < MaximumRows; ++i)
        {
            const auto& row = pReport->m_Rows[i];
            const bool needsAttention = row.m_IsJudged && row.m_Verdict != conservation::ConservationVerdict::Pass;
            if (needsAttention != showsPassed)
            {
                // 1行では幅に収まらないため、値と判定に分ける。
                const auto text = FormatConservationRow(row);
                const auto split = std::min(text.find(" validity="), text.size());
                addLine("row-" + std::to_string(i), text.substr(0, split));
                addLine("state-" + std::to_string(i), "   " + text.substr(split));
                ++shown;
            }
        }
    }
    if (shown < rowCount)
    {
        addLine("omitted", std::to_string(rowCount - shown) + " more rows");
    }
    immediate.EndContainer();
}
}
