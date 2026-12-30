#include "Raven/Editor/Tests/RewindRavenPanelSelfTests.h"
#include "Raven/Editor/EditorDockLayout.h"
#include "Raven/Editor/Panels/RewindRavenPanel.h"
#include "Raven/Physics/Astro/Gravity/DirectGravitySolver.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneRewindHistory.h"
#include "Raven/UI/Core/UIContext.h"
#include "Raven/UI/Widgets/UIButton.h"
#include "Raven/UI/Widgets/UILabel.h"
#include "Raven/UI/Widgets/UISlider.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace Raven::tests
{
namespace
{
void Require(bool condition, const std::string& message)
{
    if (condition == false)
    {
        throw std::runtime_error("Rewind panel self-test failed: " + message);
    }
}

UIButton* FindButton(UIElement& element, const std::string& caption)
{
    for (const auto& child : element.GetChildren())
    {
        if (child == nullptr)
        {
            continue;
        }
        const auto* pLabel = dynamic_cast<const UILabel*>(child.get());
        if (pLabel != nullptr && pLabel->GetText() == caption)
        {
            return dynamic_cast<UIButton*>(&element);
        }
        if (UIButton* pButton = FindButton(*child, caption); pButton != nullptr)
        {
            return pButton;
        }
    }
    return nullptr;
}

math::Vec2 GetScreenPosition(const UIElement& element)
{
    math::Vec2 position{};
    for (const UIElement* pElement = &element; pElement != nullptr; pElement = pElement->GetParent())
    {
        position = position + pElement->GetPosition();
    }
    return position;
}

// 実際の操作と同じく、Pointerの位置からWidgetを探す経路で押します。
void Click(UIContext& context, UIElement& root, const std::string& caption)
{
    UIButton* pButton = FindButton(root, caption);
    Require(pButton != nullptr, "the button exists: " + caption);
    const math::Vec2 center = GetScreenPosition(*pButton) + pButton->GetSize() * 0.5f;
    context.RouteMouseMove(center);
    context.RouteMouseDown(center, UIMouseButton::Left);
    context.RouteMouseUp(center, UIMouseButton::Left);
}

std::optional<std::size_t> GetPreview(const Scene& scene)
{
    return scene.GetRewindHistory()->GetPreviewedFramesAgo();
}

void TestOperation()
{
    Scene scene;
    Scene* pActiveScene = nullptr;
    UIContext context;
    context.GetRootElement().SetSize(math::Vec2(1280.0f, 720.0f));
    RewindRavenPanel panel;
    Require(panel.Attach(context, nullptr, [&pActiveScene]() { return pActiveScene; }) == true, "the panel is attached");
    UIElement& root = *panel.GetRootElement();
    Require(panel.GetStateText() == "No active scene", "a missing scene is reported");
    Click(context, root, "Enable");
    Click(context, root, "Stop");

    pActiveScene = &scene;
    const auto advance = [&](int frameCount)
    {
        for (int frame = 0; frame < frameCount; ++frame)
        {
            scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        }
        panel.Update();
    };
    advance(1);
    Require(panel.GetStateText() == "Disabled" && scene.GetRewindHistory() == nullptr, "the rewind is disabled by default");
    Click(context, root, "Enable");
    advance(10);
    Require(panel.GetStateText() == "Recording: 10 / 60 frames", "the kept frames are shown");
    Require(panel.GetSlider()->GetMaximum() == 9.0f && panel.GetSlider()->GetValue() == 9.0f, "the newest frame is at the right end");
    Require(scene.GetRewindHistory()->HasRequest() == false, "updating the slider does not request a frame");

    Click(context, root, "Stop");
    advance(1);
    Require(GetPreview(scene) == 0u, "the scene is stopped at the newest frame");
    Click(context, root, "< Older");
    advance(1);
    Click(context, root, "< Older");
    advance(1);
    Require(GetPreview(scene) == 2u && panel.GetSlider()->GetValue() == 7.0f, "older frames are selected one by one");
    Require(panel.GetStateText() == "Stopped: 2 frames ago (10 frames kept)", "the selected frame is shown");
    Click(context, root, "Stop");
    advance(1);
    Require(GetPreview(scene) == 2u, "stopping again keeps the selected frame");
    Click(context, root, "Newer >");
    advance(1);
    Require(GetPreview(scene) == 1u, "a newer frame is selected");
    panel.MoveFrame(1000);
    advance(1);
    Require(GetPreview(scene) == 9u, "the selection stops at the oldest frame");
    panel.MoveFrame(-1000);
    advance(1);
    Require(GetPreview(scene) == 0u, "the selection stops at the newest frame");

    // Sliderの左端は最も古いフレームです。
    UISlider& slider = *panel.GetSlider();
    const math::Vec2 left = GetScreenPosition(slider) + math::Vec2(1.0f, slider.GetSize().y * 0.5f);
    context.RouteMouseMove(left);
    context.RouteMouseDown(left, UIMouseButton::Left);
    advance(1);
    Require(GetPreview(scene) == 9u, "the left end selects the oldest frame");
    context.RouteMouseMove(left + math::Vec2(slider.GetSize().x * 0.5f, 0.0f));
    const float dragged = slider.GetValue();
    advance(1);
    Require(GetPreview(scene) == 4u || GetPreview(scene) == 5u, "dragging selects a frame in the middle");
    // ドラッグ中のつまみは、フレームの位置へ寄せずにPointerへ追従します。
    Require(slider.IsDragging() == true && slider.GetValue() == dragged, "the panel keeps the dragged position");
    context.RouteMouseUp(left + math::Vec2(slider.GetSize().x * 0.5f, 0.0f), UIMouseButton::Left);
    slider.SetValue(3.0f);
    advance(1);
    Require(GetPreview(scene) == 6u, "the slider value selects the frame");

    Click(context, root, "Cancel");
    advance(1);
    Require(GetPreview(scene).has_value() == false && panel.GetStateText() == "Recording: 11 / 60 frames",
        "a cancelled preview keeps the frames");
    slider.SetValue(4.0f);
    advance(1);
    Require(GetPreview(scene) == 6u, "the slider stops a running scene");
    Click(context, root, "Resume");
    advance(1);
    Require(GetPreview(scene).has_value() == false && panel.GetStateText() == "Recording: 6 / 60 frames",
        "resuming discards the newer frames");

    ph::DirectGravitySolver customGravity;
    scene.GetPhysicsSimulationWorld().GetAstroWorld().SetGravitySolver(&customGravity);
    advance(1);
    Require(panel.GetMessageText() == "Capture rejected: Unsupported physics feature: Astro", "the rejected reason is shown");
    scene.GetPhysicsSimulationWorld().GetAstroWorld().SetGravitySolver(nullptr);
    Click(context, root, "Disable");
    advance(1);
    Require(scene.GetRewindHistory() == nullptr && panel.GetStateText() == "Disabled" && panel.GetMessageText().empty() == true,
        "the rewind is disabled from the panel");
    panel.Detach();
    Require(panel.IsAttached() == false, "the panel is detached");
}

bool HasTab(const UIDockSpaceSnapshot& snapshot, EditorDockTabId tabId)
{
    return std::any_of(snapshot.Tabs.begin(), snapshot.Tabs.end(),
        [tabId](const UIDockTabRecord& record) { return record.Tab.Id == static_cast<std::uint64_t>(tabId); });
}

void TestDockLayout()
{
    const UIDockSpaceSnapshot layout = CreateDefaultEditorDockLayout();
    Require(HasTab(layout, EditorDockTabId::Rewind) == true, "the default layout has the rewind panel");
    UIDockSpaceSnapshot saved;
    std::string error;
    Require(BuildEditorDockLayoutForSave(layout, {}, saved, &error) == true, "the layout is saved: " + error);
    Require(HasTab(saved, EditorDockTabId::Rewind) == true, "the saved layout keeps the rewind panel");

    // 以前に保存した、Rewindを含まない配置もそのまま使えます。
    UIDockSpaceSnapshot previous = layout;
    std::erase_if(previous.Tabs, [](const UIDockTabRecord& record)
        { return record.Tab.Id == static_cast<std::uint64_t>(EditorDockTabId::Rewind); });
    Require(BuildEditorDockLayoutForSave(previous, {}, saved, &error) == true, "the previous layout is accepted: " + error);
    Require(HasTab(saved, EditorDockTabId::Rewind) == false && saved.Tabs.size() == previous.Tabs.size(),
        "the previous layout is not changed");
}
}

void RunRewindRavenPanelSelfTests()
{
    TestOperation();
    TestDockLayout();
}
}
