#pragma once

#include "Raven/UI/Immediate/UIImmediateContext.h"
#include "Raven/Physics/Debug/PhysicsDebugImmediatePanel.h"
#include "Raven/UI/Widgets/UIButton.h"
#include "Raven/UI/Widgets/UICheckbox.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace
{

void CheckImmediate(bool condition, const char* message)
{
    if (condition == false)
    {
        std::cerr << "Immediate UI: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void TestUIImmediateContext()
{
    Raven::UIContext context;
    Raven::UIImmediateContext immediate(context);
    CheckImmediate(immediate.EndFrame() == false, "EndFrame without BeginFrame");
    CheckImmediate(immediate.BeginFrame() == true, "first BeginFrame");
    CheckImmediate(immediate.BeginFrame() == false, "nested BeginFrame");

    auto* first = immediate.GetOrCreate<Raven::UIButton>("action");
    CheckImmediate(first != nullptr, "create button");
    CheckImmediate(immediate.GetOrCreate<Raven::UIButton>("action") == nullptr,
        "duplicate ID in frame");
    CheckImmediate(immediate.PushID("left") == true, "push left");
    auto* left = immediate.GetOrCreate<Raven::UIButton>("action");
    CheckImmediate(left != nullptr && left != first, "scoped ID");
    CheckImmediate(immediate.PopID() == true, "pop left");
    CheckImmediate(immediate.PopID() == false, "unbalanced pop");
    CheckImmediate(immediate.EndFrame() == true, "first EndFrame");
    CheckImmediate(immediate.GetCachedWidgetCount() == 2u, "cached widgets");

    CheckImmediate(immediate.BeginFrame() == true, "second BeginFrame");
    CheckImmediate(immediate.GetOrCreate<Raven::UIButton>("action") == first,
        "stable widget identity");
    CheckImmediate(immediate.EndFrame() == true, "second EndFrame");
    CheckImmediate(immediate.GetCachedWidgetCount() == 1u, "unused widget removed");

    CheckImmediate(immediate.BeginFrame() == true, "third BeginFrame");
    auto* container = immediate.BeginContainer<Raven::UIElement>("group");
    CheckImmediate(container != nullptr, "container created");
    auto* child = immediate.GetOrCreate<Raven::UIButton>("child");
    CheckImmediate(child != nullptr && child->GetParent() == container,
        "child belongs to container");
    CheckImmediate(immediate.PopID() == false, "container cannot be popped as ID");
    CheckImmediate(immediate.EndFrame() == false, "unclosed container");
    CheckImmediate(immediate.EndContainer() == true, "close container");
    CheckImmediate(immediate.EndFrame() == true, "third EndFrame");

    CheckImmediate(immediate.BeginFrame() == true, "fourth BeginFrame");
    CheckImmediate(immediate.EndFrame() == true, "fourth EndFrame");
    CheckImmediate(immediate.GetCachedWidgetCount() == 0u,
        "container and descendants safely removed");

    // Cacheからの再利用でも宣言順を描画順へ反映します。
    {
        Raven::UIContext orderContext;
        Raven::UIImmediateContext orderImmediate(orderContext);
        CheckImmediate(orderImmediate.BeginFrame() == true, "order first BeginFrame");
        auto* back = orderImmediate.GetOrCreate<Raven::UIButton>("back");
        auto* front = orderImmediate.GetOrCreate<Raven::UIButton>("front");
        CheckImmediate(orderImmediate.EndFrame() == true, "order first EndFrame");
        CheckImmediate(back != nullptr && front != nullptr, "order widgets created");
        CheckImmediate(orderImmediate.BeginFrame() == true, "order second BeginFrame");
        CheckImmediate(orderImmediate.GetOrCreate<Raven::UIButton>("front") == front,
            "front reused");
        CheckImmediate(orderImmediate.GetOrCreate<Raven::UIButton>("back") == back,
            "back reused");
        CheckImmediate(orderImmediate.EndFrame() == true, "order second EndFrame");
        const auto& ordered = orderContext.GetRootElement().GetChildren();
        // RootにはPopup等の内部Layerも存在します。Immediate Widgetの契約は
        // Root全体のChild数ではなく、宣言したWidget同士の相対描画順です。
        const auto frontPosition = std::find_if(
            ordered.begin(), ordered.end(),
            [front](const auto& item) { return item.get() == front; });
        const auto backPosition = std::find_if(
            ordered.begin(), ordered.end(),
            [back](const auto& item) { return item.get() == back; });
        CheckImmediate(frontPosition != ordered.end()
            && backPosition != ordered.end()
            && frontPosition < backPosition,
            "declaration order applied");
    }

    // Checkboxは外部boolを所有せず、クリックを次の宣言で一度だけ反映します。
    {
        Raven::UIContext checkContext;
        Raven::UIImmediateContext checkImmediate(checkContext);
        bool enabled = false;
        CheckImmediate(checkImmediate.BeginFrame() == true, "checkbox BeginFrame");
        CheckImmediate(checkImmediate.Checkbox("enabled", "Enabled", &enabled, nullptr) == false,
            "checkbox initial state");
        CheckImmediate(checkImmediate.EndFrame() == true, "checkbox EndFrame");
        auto* checkbox = dynamic_cast<Raven::UICheckbox*>(
            checkContext.GetRootElement().GetChildren().front().get());
        CheckImmediate(checkbox != nullptr && checkbox->IsChecked() == false &&
            checkContext.SetFocus(checkbox) == true,
            "checkbox focus");
        Raven::UIKeyEvent activate{};
        activate.Key = Raven::UIKey::Space;
        activate.Pressed = true;
        CheckImmediate(checkContext.RouteKeyEvent(activate) == true,
            "checkbox activate");
        CheckImmediate(checkImmediate.BeginFrame() == true, "checkbox consume BeginFrame");
        CheckImmediate(checkImmediate.Checkbox("enabled", "Enabled", &enabled, nullptr) == true &&
            enabled == true && checkbox->IsChecked() == true, "checkbox toggled");
        CheckImmediate(checkImmediate.EndFrame() == true, "checkbox consume EndFrame");
        CheckImmediate(checkImmediate.BeginFrame() == true, "checkbox one-shot BeginFrame");
        CheckImmediate(checkImmediate.Checkbox("enabled", "Enabled", &enabled, nullptr) == false &&
            enabled == true, "checkbox no replay");
        CheckImmediate(checkImmediate.EndFrame() == true, "checkbox one-shot EndFrame");
        enabled = false;
        CheckImmediate(checkImmediate.BeginFrame() == true, "checkbox external BeginFrame");
        CheckImmediate(checkImmediate.Checkbox("enabled", "Enabled", &enabled, nullptr) == false &&
            checkbox->IsChecked() == false, "checkbox external value synchronized");
        CheckImmediate(checkImmediate.EndFrame() == true, "checkbox external EndFrame");
    }

    // Physics Debugは既存Rendererと同じSettingsを参照し、独立した状態を持ちません。
    {
        Raven::UIContext debugContext;
        Raven::UIImmediateContext debugImmediate(debugContext);
        Raven::ph::PhysicsDebugSettings settings{};
        CheckImmediate(debugImmediate.BeginFrame() == true, "debug panel BeginFrame");
        CheckImmediate(Raven::ph::DrawPhysicsDebugImmediatePanel(
            debugImmediate, settings, nullptr) == false, "debug panel initially unchanged");
        CheckImmediate(debugImmediate.EndFrame() == true, "debug panel EndFrame");
        // Debug用Panel 15個（Panel自身と子14個）と、場の表示用Panel 19個（Panel自身と子18個）です。
        CheckImmediate(debugImmediate.GetCachedWidgetCount() == 34u,
            "debug panel widgets cached");
        CheckImmediate(debugImmediate.BeginFrame() == true, "debug panel reuse BeginFrame");
        CheckImmediate(Raven::ph::DrawPhysicsDebugImmediatePanel(
            debugImmediate, settings, nullptr) == false, "debug panel reused");
        CheckImmediate(debugImmediate.EndFrame() == true, "debug panel reuse EndFrame");
        CheckImmediate(debugImmediate.GetCachedWidgetCount() == 34u,
            "debug panel widget count stable");
        auto* debugPanel = dynamic_cast<Raven::UIPanel*>(
            debugContext.GetRootElement().GetChildren().front().get());
        if (debugPanel == nullptr)
        {
            CheckImmediate(false, "debug panel child count");
            return;
        }
        CheckImmediate(debugPanel->GetChildren().size() == 14u, "debug panel child count");
        settings.ContactNormalLength = 1.25f;
        settings.ContactPointRadius = 0.075f;
        CheckImmediate(debugImmediate.BeginFrame() == true, "debug external values BeginFrame");
        CheckImmediate(Raven::ph::DrawPhysicsDebugImmediatePanel(
            debugImmediate, settings, nullptr) == false, "debug external values");
        CheckImmediate(debugImmediate.EndFrame() == true, "debug external values EndFrame");
        auto* normalLabel = dynamic_cast<Raven::UILabel*>(debugPanel->GetChildren()[10].get());
        auto* radiusLabel = dynamic_cast<Raven::UILabel*>(debugPanel->GetChildren()[12].get());
        CheckImmediate(normalLabel != nullptr &&
            normalLabel->GetText() == "Normal Length: 1.25", "normal length text");
        CheckImmediate(radiusLabel != nullptr &&
            radiusLabel->GetText() == "Point Radius: 0.075", "point radius text");
        // Scene切替などでPanel宣言が消えると、子WidgetとFocusも同時に破棄します。
        auto* debugCheckbox = dynamic_cast<Raven::UICheckbox*>(
            debugPanel->GetChildren()[1].get());
        CheckImmediate(debugCheckbox != nullptr &&
            debugContext.SetFocus(debugCheckbox) == true, "debug checkbox focus");
        CheckImmediate(debugImmediate.BeginFrame() == true, "debug hidden BeginFrame");
        CheckImmediate(debugImmediate.EndFrame() == true, "debug hidden EndFrame");
        const auto& hiddenRootChildren =
            debugContext.GetRootElement().GetChildren();
        const bool panelRemoved = std::none_of(
            hiddenRootChildren.begin(), hiddenRootChildren.end(),
            [](const auto& item)
            {
                return dynamic_cast<Raven::UIPanel*>(item.get()) != nullptr;
            });
        CheckImmediate(debugImmediate.GetCachedWidgetCount() == 0u
            && panelRemoved == true
            && debugContext.GetFocusedElement() == nullptr,
            "debug panel removal clears focus");
        CheckImmediate(debugImmediate.BeginFrame() == true, "debug restored BeginFrame");
        CheckImmediate(Raven::ph::DrawPhysicsDebugImmediatePanel(
            debugImmediate, settings, nullptr) == false, "debug panel restored");
        CheckImmediate(debugImmediate.EndFrame() == true, "debug restored EndFrame");
        CheckImmediate(debugImmediate.GetCachedWidgetCount() == 34u,
            "debug panel rebuilt without stale cache");
    }

    // UIContextの描画Frame中はTree変更を許可しません。
    context.BeginFrame(Raven::math::Vec2(320.0f, 240.0f));
    CheckImmediate(immediate.BeginFrame() == false, "UIContext active rejects BeginFrame");
    context.EndFrame();

    // 入力通知はRetained Widgetに届き、次のImmediate宣言で一度だけ消費します。
    CheckImmediate(immediate.BeginFrame() == true, "widget API BeginFrame");
    auto* label = immediate.Text("caption", "Physics Debug");
    CheckImmediate(label != nullptr && label->GetText() == "Physics Debug",
        "Text creates label");
    CheckImmediate(immediate.Button("reset", "Reset", nullptr) == false, "button initially false");
    float gravity = 9.8f;
    CheckImmediate(immediate.SliderFloat("gravity", &gravity, 0.0f, 20.0f) == false,
        "slider initially unchanged");
    CheckImmediate(immediate.EndFrame() == true, "widget API EndFrame");

    Raven::UIButton* reset = nullptr;
    for (const auto& element : context.GetRootElement().GetChildren())
    {
        if (auto* candidate = dynamic_cast<Raven::UIButton*>(element.get()))
        {
            reset = candidate;
            break;
        }
    }
    if (reset == nullptr)
    {
        CheckImmediate(false, "button caption created");
        return;
    }
    CheckImmediate(reset->GetChildren().size() == 1u, "button caption created");
    auto* caption = dynamic_cast<Raven::UILabel*>(reset->GetChildren().front().get());
    CheckImmediate(caption != nullptr && caption->GetText() == "Reset",
        "button caption text");
    CheckImmediate(reset != nullptr && context.SetFocus(reset) == true,
        "focus immediate button");
    Raven::UIKeyEvent enter{};
    enter.Key = Raven::UIKey::Enter;
    enter.Pressed = true;
    CheckImmediate(context.RouteKeyEvent(enter) == true, "activate button");

    CheckImmediate(immediate.BeginFrame() == true, "consume input BeginFrame");
    CheckImmediate(immediate.Text("caption", "Updated") == label &&
        label->GetText() == "Updated", "label reused and updated");
    CheckImmediate(immediate.Button("reset") == true, "button click consumed");
    CheckImmediate(immediate.SliderFloat("gravity", &gravity, 0.0f, 20.0f) == false,
        "slider still unchanged");
    CheckImmediate(immediate.EndFrame() == true, "consume input EndFrame");

    CheckImmediate(immediate.BeginFrame() == true, "one-shot BeginFrame");
    CheckImmediate(immediate.Text("caption", "Updated") == label, "label remains stable");
    CheckImmediate(immediate.Button("reset") == false, "click not replayed");
    CheckImmediate(immediate.SliderFloat("gravity", &gravity, 0.0f, 20.0f) == false,
        "slider no replay");
    CheckImmediate(immediate.EndFrame() == true, "one-shot EndFrame");

    Raven::UISlider* slider = nullptr;
    for (const auto& element : context.GetRootElement().GetChildren())
    {
        if (auto* candidate = dynamic_cast<Raven::UISlider*>(element.get()))
        {
            slider = candidate;
            break;
        }
    }
    CheckImmediate(slider != nullptr && context.SetFocus(slider) == true,
        "focus immediate slider");
    Raven::UIKeyEvent right{};
    right.Key = Raven::UIKey::Right;
    right.Pressed = true;
    CheckImmediate(context.RouteKeyEvent(right) == true, "adjust slider");

    CheckImmediate(immediate.BeginFrame() == true, "slider input BeginFrame");
    CheckImmediate(immediate.Text("caption", "Updated") == label, "label kept");
    CheckImmediate(immediate.Button("reset") == false, "button kept");
    CheckImmediate(immediate.SliderFloat("gravity", &gravity, 0.0f, 20.0f) == true,
        "slider input consumed");
    CheckImmediate(gravity > 9.8f, "slider writes caller value");
    CheckImmediate(immediate.EndFrame() == true, "slider input EndFrame");

    CheckImmediate(immediate.BeginFrame() == true, "panel BeginFrame");
    auto* panel = immediate.BeginPanel("debug", Raven::math::Vec2(12.0f, 16.0f),
        Raven::math::Vec2(220.0f, 160.0f));
    CheckImmediate(panel != nullptr, "panel created");
    CheckImmediate(immediate.Text("heading", "Debug") != nullptr, "panel text");
    CheckImmediate(immediate.Button("apply", "Apply", nullptr) == false,
        "panel button");
    CheckImmediate(immediate.EndContainer() == true, "panel EndContainer");
    CheckImmediate(immediate.EndFrame() == true, "panel EndFrame");
    if (panel == nullptr)
    {
        CheckImmediate(false, "panel created");
        return;
    }
    CheckImmediate(panel->GetChildren().size() == 2u, "panel child count");

    std::string editText = "abc";
    CheckImmediate(immediate.BeginFrame() == true, "input BeginFrame");
    CheckImmediate(immediate.InputText("name", &editText) == false,
        "input initially unchanged");
    CheckImmediate(immediate.EndFrame() == true, "input EndFrame");
    Raven::UIInputText* input = nullptr;
    for (const auto& element : context.GetRootElement().GetChildren())
    {
        if (auto* candidate = dynamic_cast<Raven::UIInputText*>(element.get()))
        {
            input = candidate;
            break;
        }
    }
    if (input == nullptr)
    {
        CheckImmediate(false, "input initial text");
        return;
    }
    CheckImmediate(input->GetText() == "abc", "input initial text");
    CheckImmediate(context.SetFocus(input) == true, "focus input");
    CheckImmediate(context.RouteCharacterEvent(static_cast<std::uint32_t>('d')) == true,
        "type input character");
    CheckImmediate(immediate.BeginFrame() == true, "input consume BeginFrame");
    CheckImmediate(immediate.InputText("name", &editText) == true,
        "input changed");
    CheckImmediate(editText == input->GetText() && editText != "abc",
        "input writes caller string");
    CheckImmediate(immediate.EndFrame() == true, "input consume EndFrame");
    CheckImmediate(immediate.BeginFrame() == true, "input one-shot BeginFrame");
    CheckImmediate(immediate.InputText("name", &editText) == false,
        "input change not replayed");
    CheckImmediate(immediate.EndFrame() == true, "input one-shot EndFrame");

    // 中断Frameで作成した親子Widgetは破棄し、前Frame確定済みWidgetは維持します。
    {
        Raven::UIContext abortContext;
        Raven::UIImmediateContext abortImmediate(abortContext);
        CheckImmediate(abortImmediate.BeginFrame() == true, "abort baseline BeginFrame");
        auto* persistent = abortImmediate.GetOrCreate<Raven::UIButton>("persistent");
        CheckImmediate(persistent != nullptr, "abort baseline widget");
        CheckImmediate(abortImmediate.EndFrame() == true, "abort baseline EndFrame");
        CheckImmediate(abortImmediate.BeginFrame() == true, "abort new BeginFrame");
        CheckImmediate(abortImmediate.GetOrCreate<Raven::UIButton>("persistent") == persistent,
            "abort persistent reused");
        auto* temporary = abortImmediate.BeginContainer<Raven::UIElement>("temporary");
        CheckImmediate(temporary != nullptr, "abort temporary parent");
        CheckImmediate(abortImmediate.GetOrCreate<Raven::UIButton>("child") != nullptr,
            "abort temporary child");
        CheckImmediate(abortImmediate.EndFrame() == false, "abort unbalanced frame");
        abortImmediate.AbortFrame();
        CheckImmediate(abortImmediate.GetCachedWidgetCount() == 1u,
            "abort removes new cache entries");
        const auto& remaining = abortContext.GetRootElement().GetChildren();
        const auto persistentPosition = std::find_if(
            remaining.begin(), remaining.end(),
            [persistent](const auto& item) { return item.get() == persistent; });
        CheckImmediate(persistentPosition != remaining.end(),
            "abort preserves committed tree");
        CheckImmediate(abortImmediate.BeginFrame() == true, "abort recovery BeginFrame");
        CheckImmediate(abortImmediate.GetOrCreate<Raven::UIButton>("persistent") == persistent,
            "abort recovery persistent");
        CheckImmediate(abortImmediate.EndFrame() == true, "abort recovery EndFrame");
    }

    CheckImmediate(immediate.BeginFrame() == true, "abort BeginFrame");
    CheckImmediate(immediate.PushID("pending") == true, "abort PushID");
    immediate.AbortFrame();
    CheckImmediate(immediate.IsFrameActive() == false, "abort resets state");
    CheckImmediate(immediate.BeginFrame() == true, "restart after abort");
    CheckImmediate(immediate.EndFrame() == true, "restart EndFrame");
}

} // namespace
