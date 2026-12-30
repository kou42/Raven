#include "Raven/Editor/Panels/RewindRavenPanel.h"

#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneRewindHistory.h"
#include "Raven/UI/Core/UIContext.h"
#include "Raven/UI/Widgets/UIButton.h"
#include "Raven/UI/Widgets/UILabel.h"
#include "Raven/UI/Widgets/UISlider.h"
#include "Raven/UI/Widgets/UIWindow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace Raven
{
namespace
{
constexpr float Margin = 12.0f;
constexpr float ButtonWidth = 108.0f;
constexpr float ButtonHeight = 28.0f;
constexpr float ButtonSpacing = 116.0f;
constexpr float ContentWidth = ButtonSpacing * 6.0f;

const char* GetResultText(SceneSnapshotResult result)
{
    switch (result)
    {
    case SceneSnapshotResult::Succeeded:
        return "";
    case SceneSnapshotResult::NonCopyableComponent:
        return "Component cannot be copied";
    case SceneSnapshotResult::UnsupportedPhysics:
        return "Unsupported physics feature";
    case SceneSnapshotResult::NotCaptured:
        return "Frame was not captured";
    case SceneSnapshotResult::DifferentScene:
        return "Frame belongs to a different scene";
    case SceneSnapshotResult::ParticipantsChanged:
        return "Registered participants changed";
    case SceneSnapshotResult::ParticipantRejected:
        return "Participant rejected the frame";
    case SceneSnapshotResult::AnimationChanged:
        return "Animation structure changed";
    case SceneSnapshotResult::DeformationChanged:
        return "Deformation structure changed";
    case SceneSnapshotResult::PhysicsRegistrationChanged:
        return "Physics registration changed";
    }
    return "Unknown reason";
}

// 確認中はその位置を、停止していない場合は最新のフレームを基準にします。
std::size_t GetCurrentFramesAgo(const SceneRewindHistory& history)
{
    return history.GetPreviewedFramesAgo().value_or(0u);
}
}

std::string FormatRewindFailure(const SceneSnapshotStatus& status)
{
    if (status.IsSucceeded() == true)
    {
        return {};
    }
    std::string text = GetResultText(status.Result);
    for (const char* pName : { status.pComponentName, status.pPhysicsFeatureName, status.pParticipantName })
    {
        if (pName != nullptr)
        {
            text += std::string(": ") + pName;
        }
    }
    return text;
}

bool RewindRavenPanel::Attach(UIContext& context, const Ref<UIFontAtlas>& font, SceneProvider sceneProvider)
{
    if (m_pRoot != nullptr)
    {
        return false;
    }

    auto window = CreateScope<UIWindow>();
    window->SetTitle("Rewind");
    window->SetPosition(math::Vec2(120.0f, 100.0f));
    window->SetSize(math::Vec2(ContentWidth + Margin * 2.0f, 210.0f));
    window->SetPreferredSize(math::Vec2(ContentWidth + Margin * 2.0f, 210.0f));

    const auto addLabel = [&font](UIElement& parent, float x, float y, float width)
    {
        auto label = CreateScope<UILabel>();
        label->SetFont(font);
        label->SetPosition(math::Vec2(x, y));
        label->SetSize(math::Vec2(width, 24.0f));
        label->SetHitTestVisible(false);
        return static_cast<UILabel*>(parent.AddChild(std::move(label)));
    };
    const auto addButton = [&](std::size_t column, const char* pCaption, UIButton::ClickHandler handler)
    {
        auto button = CreateScope<UIButton>();
        button->SetPosition(math::Vec2(Margin + ButtonSpacing * static_cast<float>(column), 36.0f));
        button->SetSize(math::Vec2(ButtonWidth, ButtonHeight));
        button->SetOnClick(std::move(handler));
        UILabel* pLabel = addLabel(*button, 8.0f, 2.0f, ButtonWidth - 16.0f);
        pLabel->SetText(pCaption);
        window->AddChild(std::move(button));
        return pLabel;
    };
    m_pHistoryCaption = addButton(0u, "Enable", [this]() { ToggleHistory(); });
    addButton(1u, "Stop", [this]() { Stop(); });
    addButton(2u, "< Older", [this]() { MoveFrame(1); });
    addButton(3u, "Newer >", [this]() { MoveFrame(-1); });
    addButton(4u, "Resume", [this]() { Resume(); });
    addButton(5u, "Cancel", [this]() { Cancel(); });

    auto slider = CreateScope<UISlider>();
    slider->SetPosition(math::Vec2(Margin, 74.0f));
    slider->SetSize(math::Vec2(ContentWidth - (ButtonSpacing - ButtonWidth), 24.0f));
    slider->SetRange(0.0f, 0.0f);
    slider->SetKeyboardStep(1.0f);
    slider->SetOnValueChanged([this](float value) { OnSliderChanged(value); });
    m_pSlider = static_cast<UISlider*>(window->AddChild(std::move(slider)));

    m_pStateLabel = addLabel(*window, Margin, 106.0f, ContentWidth);
    m_pMemoryLabel = addLabel(*window, Margin, 132.0f, ContentWidth);
    m_pMessageLabel = addLabel(*window, Margin, 158.0f, ContentWidth);

    m_SceneProvider = std::move(sceneProvider);
    m_pRoot = context.GetRootElement().AddChild(std::move(window));
    if (m_pRoot == nullptr)
    {
        Detach();
        return false;
    }
    Update();
    return true;
}

void RewindRavenPanel::Detach()
{
    if (m_pRoot != nullptr && m_pRoot->GetParent() != nullptr)
    {
        m_pRoot->GetParent()->RemoveChild(m_pRoot);
    }
    m_pRoot = nullptr;
    m_pHistoryCaption = nullptr;
    m_pStateLabel = nullptr;
    m_pMemoryLabel = nullptr;
    m_pMessageLabel = nullptr;
    m_pSlider = nullptr;
    m_SceneProvider = nullptr;
    m_StateText.clear();
    m_MessageText.clear();
}

void RewindRavenPanel::Update()
{
    if (m_pRoot == nullptr)
    {
        return;
    }
    const Scene* pScene = GetScene();
    const SceneRewindHistory* pHistory = pScene != nullptr ? pScene->GetRewindHistory() : nullptr;
    std::string memoryText;
    m_MessageText.clear();
    if (pHistory == nullptr)
    {
        m_StateText = pScene != nullptr ? "Disabled" : "No active scene";
        SynchronizeSlider(0u, 0u);
    }
    else
    {
        const SceneRewindStatistics statistics = pHistory->GetStatistics();
        const std::size_t framesAgo = GetCurrentFramesAgo(*pHistory);
        char text[160];
        if (pScene->IsRewindPreviewing() == true)
        {
            std::snprintf(text, sizeof(text), "Stopped: %zu frames ago (%zu frames kept)", framesAgo, statistics.FrameCount);
        }
        else
        {
            std::snprintf(text, sizeof(text), "Recording: %zu / %zu frames", statistics.FrameCount,
                pHistory->GetSettings().MaxFrameCount);
        }
        m_StateText = text;
        constexpr double BytesPerMegabyte = 1024.0 * 1024.0;
        std::snprintf(text, sizeof(text), "Memory: %.1f / %.0f MiB",
            static_cast<double>(statistics.ByteCount) / BytesPerMegabyte,
            static_cast<double>(pHistory->GetSettings().MaxByteCount) / BytesPerMegabyte);
        memoryText = text;
        const std::string captureFailure = FormatRewindFailure(pHistory->GetLastCaptureStatus());
        const std::string restoreFailure = FormatRewindFailure(pHistory->GetLastRestoreStatus());
        if (captureFailure.empty() == false)
        {
            m_MessageText = "Capture rejected: " + captureFailure;
        }
        else if (restoreFailure.empty() == false)
        {
            m_MessageText = "Restore rejected: " + restoreFailure;
        }
        SynchronizeSlider(statistics.FrameCount, framesAgo);
    }
    m_pHistoryCaption->SetText(pHistory != nullptr ? "Disable" : "Enable");
    m_pStateLabel->SetText(m_StateText);
    m_pMemoryLabel->SetText(memoryText);
    m_pMessageLabel->SetText(m_MessageText);
}

void RewindRavenPanel::SetVisible(bool visible)
{
    if (m_pRoot != nullptr)
    {
        m_pRoot->SetVisible(visible);
    }
}

bool RewindRavenPanel::ToggleHistory()
{
    Scene* pScene = GetScene();
    if (pScene == nullptr)
    {
        return false;
    }
    if (pScene->GetRewindHistory() != nullptr)
    {
        // 確認中に無効にすると、表示中のフレームから再開します。
        pScene->DisableRewind();
        return true;
    }
    return pScene->EnableRewind(SceneRewindSettings{});
}

bool RewindRavenPanel::Stop()
{
    Scene* pScene = GetScene();
    // 確認中に押した場合は、選んでいるフレームを変えません。
    return pScene != nullptr && pScene->IsRewindPreviewing() == false && pScene->RequestRewindPreview(0u) == true;
}

bool RewindRavenPanel::MoveFrame(int olderFrameCount)
{
    Scene* pScene = GetScene();
    const SceneRewindHistory* pHistory = pScene != nullptr ? pScene->GetRewindHistory() : nullptr;
    if (pHistory == nullptr || pHistory->GetStatistics().FrameCount == 0u)
    {
        return false;
    }
    const long long newest = 0;
    const long long oldest = static_cast<long long>(pHistory->GetStatistics().FrameCount) - 1;
    const long long target = static_cast<long long>(GetCurrentFramesAgo(*pHistory)) + olderFrameCount;
    return pScene->RequestRewindPreview(static_cast<std::size_t>(std::clamp(target, newest, oldest)));
}

bool RewindRavenPanel::Resume()
{
    Scene* pScene = GetScene();
    return pScene != nullptr && pScene->ResumeFromRewindPreview() == true;
}

bool RewindRavenPanel::Cancel()
{
    Scene* pScene = GetScene();
    return pScene != nullptr && pScene->CancelRewindPreview() == true;
}

Scene* RewindRavenPanel::GetScene() const
{
    return m_SceneProvider != nullptr ? m_SceneProvider() : nullptr;
}

void RewindRavenPanel::OnSliderChanged(float value)
{
    Scene* pScene = GetScene();
    const SceneRewindHistory* pHistory = pScene != nullptr ? pScene->GetRewindHistory() : nullptr;
    if (m_IsSynchronizingSlider == true || pHistory == nullptr || pHistory->GetStatistics().FrameCount == 0u)
    {
        return;
    }
    // 左端を最も古いフレーム、右端を最新のフレームとします。
    const std::size_t newest = pHistory->GetStatistics().FrameCount - 1u;
    const std::size_t position = static_cast<std::size_t>(std::lround(std::max(value, 0.0f)));
    pScene->RequestRewindPreview(newest - std::min(position, newest));
}

void RewindRavenPanel::SynchronizeSlider(std::size_t frameCount, std::size_t framesAgo)
{
    // ドラッグ中に書き戻すと、つまみがポインターから離れて動くため、離した後に合わせます。
    if (m_pSlider->IsDragging() == true && frameCount > 0u)
    {
        return;
    }
    const std::size_t newest = frameCount > 0u ? frameCount - 1u : 0u;
    m_IsSynchronizingSlider = true;
    m_pSlider->SetRange(0.0f, static_cast<float>(newest));
    m_pSlider->SetValue(static_cast<float>(newest - std::min(framesAgo, newest)));
    m_IsSynchronizingSlider = false;
}

}
