#include "Raven/Core/Input.h"
#include "Raven/UI/Animation/UIAnimationBinding.h"
#include "Raven/UI/Navigation/UINavigationManager.h"
#include "Raven/UI/Screens/HUDScreen.h"
#include "Raven/UI/Screens/TitleScreen.h"
#include "Raven/UI/Screens/SettingsScreen.h"
#include "Raven/UI/Screens/PauseScreen.h"
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
// UIElementの幅制約付き再MeasureをGPU/Fontに依存せず検証する回帰テストです。
// 単独実行する場合はRaven UIのCore実装をリンクし、このファイルをテスト用exeの入口にしてください。
#include "Raven/UI/Core/UIContext.h"
#include "Raven/Core/Application.h"
#include "UIImmediateTests.h"
#include "UIPerformanceTests.h"
#include "Raven/Editor/EditorDockLayout.h"
#include "Raven/Editor/EditorShortcutRouter.h"
#include "Raven/Editor/EditorCommandHistory.h"
#include "Raven/Editor/Command/TransformCommand.h"
#include "Raven/Editor/Panels/InspectorRavenPanel.h"
#include "Raven/Editor/Panels/InspectorController.h"
#include "Raven/Editor/Tests/EditorEntityCommandSelfTests.h"
#include "Raven/Editor/Tests/InspectorSnapshotSelfTests.h"
#include "Raven/Editor/Panels/InspectorSnapshot.h"
#include "Raven/Editor/Command/RenameEntityCommand.h"
#include "Raven/Editor/Command/ReparentEntityCommand.h"
#include "Raven/Editor/Command/DeleteEntityCommand.h"
#include "Raven/Editor/Command/CreateEntityCommand.h"
#include "Raven/Editor/Panels/AnimationDebugActions.h"
#include "Raven/Editor/Panels/AnimationDebugRavenPanel.h"
#include "Raven/Editor/Panels/DiagnosticsRavenPanel.h"
#include "Raven/Diagnostics/Generated/MessageMetadata.generated.h"
#include "Raven/UI/Text/UIUtf8.h"
// Test専用の内部リンケージ実装で元FontのGlyphを調べます。RuntimeのSTBシンボルは公開しません。
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#include "Raven/Editor/Panels/AnimationDebugSnapshot.h"
#include "Raven/Editor/Panels/SceneHierarchyRavenPanel.h"
#include "Raven/Editor/Panels/SceneHierarchySnapshot.h"
#include "Raven/Editor/Panels/StatisticsRavenPanel.h"
#include "Raven/Editor/Panels/StatisticsActions.h"
#include "Raven/Editor/Panels/StatisticsSnapshot.h"
#include "Raven/UI/Rendering/UIRenderer.h"
#include "Raven/UI/Rendering/UITessellator.h"
#include "Raven/UI/Rendering/UIGeometryBuilder.h"
#include "Raven/Renderer/Texture/Texture.h"
#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"
#include "Raven/UI/Core/UIElement.h"
#include "Raven/UI/Text/UITextEditBuffer.h"
#include "Raven/UI/Text/UITextLayout.h"
#include "Raven/UI/Text/UITextMeasurement.h"
#include "Raven/UI/Widgets/UIInputNumber.h"
#include "Raven/UI/Widgets/UIButton.h"
#include "Raven/UI/Widgets/UIMenuBar.h"
#include "Raven/UI/Widgets/UICollapsibleSection.h"
#include "Raven/UI/Widgets/UISeparator.h"
#include "Raven/UI/Widgets/UILabel.h"
#include "Raven/UI/Widgets/UIPanel.h"
#include "Raven/UI/Widgets/UICircle.h"
#include "Raven/UI/Widgets/UIPolygon.h"
#include "Raven/UI/Widgets/UISlider.h"
#include "Raven/UI/Widgets/UIScrollView.h"
#include "Raven/UI/Widgets/UIInputText.h"
#include "Raven/UI/Widgets/UIComboBox.h"
#include "Raven/UI/Widgets/UITooltip.h"
#include "Raven/UI/Widgets/UITreeView.h"
#include "Raven/UI/Widgets/UITable.h"
#include "Raven/UI/Widgets/UITabView.h"
#include "Raven/UI/Widgets/UIWindow.h"
#include "Raven/UI/Widgets/UIImage.h"
#include "Raven/UI/Docking/UIDockLayout.h"
#include "Raven/UI/Docking/UIDockGeometry.h"
#include "Raven/UI/Docking/UIDockSpace.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cmath>
#include <memory>
#include <limits>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "Raven/Platform/Windows/WindowsWindow.h"
#endif

namespace
{
class WrappingElement final : public Raven::UIElement
{
protected:
    Raven::math::Vec2 OnMeasureContent() const override
    {
        return Raven::math::Vec2(100.0f, 10.0f);
    }

    Raven::math::Vec2 OnMeasureContentForWidth(float availableWidth) const override
    {
        // 一文字10px、10文字の仮想テキストで、Font Atlasを用意せず幅依存の高さを再現します。
        const float width = std::max(1.0f, availableWidth);
        const float lineCount = std::ceil(100.0f / width);
        return Raven::math::Vec2(std::min(100.0f, width), lineCount * 10.0f);
    }
};

void TestDockLayout();



bool Near(float actual, float expected)
{
    return std::abs(actual - expected) < 0.001f;
}

void CheckNear(const char* label, float actual, float expected)
{
    // Release構成でも検証が無効化されないよう、assertではなく終了コードで失敗を通知します。
    if (Near(actual, expected) == false)
    {
        std::cerr << label << ": expected " << expected << ", actual " << actual << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void Check(bool condition, const char* label)
{
    if (condition == false)
    {
        std::cerr << label << ": failed\n";
        std::exit(EXIT_FAILURE);
    }
}

void TestDPIFontBuildFailureDetails()
{
    Raven::UIFontAtlas atlas;
    Raven::UIFontAtlasBuildOptions options{};
    Raven::UIFontAtlasBuildFailure failure = Raven::UIFontAtlasBuildFailure::None;
    options.AtlasWidth = 0u;
    Check(Raven::UIFontAtlasBuilder::BuildFromFile("missing-font.ttf", { 65u },
        options, atlas, &failure) == false, "invalid atlas options rejected");
    Check(failure == Raven::UIFontAtlasBuildFailure::InvalidDPIOptions,
        "builder invalid options diagnostic");
    options.AtlasWidth = 1024u;
    Check(Raven::UIFontAtlasBuilder::BuildFromFile("missing-font.ttf", { 65u },
        options, atlas, &failure) == false, "missing font rejected before GPU work");
    Check(failure == Raven::UIFontAtlasBuildFailure::FontFileUnavailable,
        "builder missing file diagnostic");
    Raven::UIFontAtlasDPICache cache;
    float rasterScale = 1.0f;
    Check(cache.GetOrBuild("missing-font.ttf", { 65u }, options, 0.0f,
        rasterScale, &failure) == nullptr, "invalid dpi rejected");
    Check(failure == Raven::UIFontAtlasBuildFailure::InvalidDPIOptions,
        "cache invalid dpi diagnostic");
}

// Font解析とGlyph配置で失敗する場合はTexture::Createまで進まないため、GPUなしで診断を検証できます。
// RHI未初期化の検証はnative OpenGL呼び出し前に終了するためGPU Context不要です。
void TestTextureDeviceUnavailableDiagnostic()
{
    if (Raven::RenderCommand::GetDevice() != nullptr)
    {
        std::cout << "[SKIP] Texture Device diagnostic: RHI device already initialized\n";
        return;
    }
    Raven::TextureSpecification specification{};
    specification.Width = 1u;
    specification.Height = 1u;
    specification.Format = Raven::TextureFormat::RGBA8;
    specification.GenerateMips = false;
    const std::uint8_t pixels[4] = { 255u, 255u, 255u, 255u };
    Raven::TextureCreationFailure failure = Raven::TextureCreationFailure::None;
    Check(Raven::Texture::Create(specification, pixels, sizeof(pixels), &failure) == nullptr,
        "uninitialized RHI rejects diagnostic texture creation");
    Check(failure == Raven::TextureCreationFailure::DeviceUnavailable,
        "uninitialized RHI device diagnostic");
}

void TestDPIFontDataAndCapacityFailure()
{
    namespace fs = std::filesystem;
    const fs::path invalidFont = fs::temp_directory_path() /
        ("RavenInvalidFont_" + std::to_string(
            static_cast<std::uint64_t>(std::chrono::steady_clock::now()
                .time_since_epoch().count())) + ".ttf");
    {
        std::ofstream stream(invalidFont, std::ios::binary | std::ios::trunc);
        Check(stream.is_open(), "invalid font fixture created");
        stream << "not a TrueType font";
        Check(stream.good(), "invalid font fixture written");
    }
    Raven::UIFontAtlas atlas;
    Raven::UIFontAtlasBuildOptions options{};
    Raven::UIFontAtlasBuildFailure failure = Raven::UIFontAtlasBuildFailure::None;
    Check(Raven::UIFontAtlasBuilder::BuildFromFile(invalidFont.string(), { 65u },
        options, atlas, &failure) == false, "invalid font data rejected");
    Check(failure == Raven::UIFontAtlasBuildFailure::FontDataInvalid,
        "invalid font data diagnostic");
    std::error_code removeError;
    fs::remove(invalidFont, removeError);
    Check(removeError.value() == 0, "invalid font fixture removed");

    // CI/開発機のFontを使用し、存在しない環境では明示的にスキップします。
    // 1x1 AtlasにASCII 'A'を収められないため、GPU Texture生成前に容量不足が確定します。
    std::string fontPath;
#if defined(_MSC_VER)
    // MSVCではgetenvが非推奨のため、呼び出し側所有のコピーを取得して使用後に解放します。
    char* configured = nullptr;
    size_t configuredLength = 0u;
    const errno_t environmentResult = _dupenv_s(
        &configured, &configuredLength, "RAVEN_UI_TEST_FONT");
    if (environmentResult == 0 && configured != nullptr && configured[0] != '\0')
    {
        fontPath = configured;
    }
    std::free(configured);
#else
    const char* configured = std::getenv("RAVEN_UI_TEST_FONT");
    if (configured != nullptr && configured[0] != '\0')
    {
        fontPath = configured;
    }
#endif
    if (fontPath.empty() == true)
    {
        constexpr const char* candidates[] =
        {
            "C:/Windows/Fonts/arial.ttf",
            "C:/Windows/Fonts/meiryo.ttc",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf",
            "/System/Library/Fonts/Supplemental/Arial.ttf"
        };
        for (const char* candidate : candidates)
        {
            std::error_code existsError;
            if (fs::is_regular_file(candidate, existsError) == true)
            {
                fontPath = candidate;
                break;
            }
        }
    }
    std::error_code existsError;
    if (fontPath.empty() == true || fs::is_regular_file(fontPath, existsError) == false)
    {
        std::cout << "[SKIP] DPI Font capacity test: set RAVEN_UI_TEST_FONT to a valid TTF/TTC path\n";
        return;
    }
    options.AtlasWidth = 1u;
    options.AtlasHeight = 1u;
    options.Padding = 0u;
    Check(Raven::UIFontAtlasBuilder::BuildFromFile(fontPath, { 65u },
        options, atlas, &failure) == false, "one-pixel atlas rejects glyph A");
    Check(failure == Raven::UIFontAtlasBuildFailure::AtlasCapacityExceeded,
        "atlas capacity diagnostic before GPU creation");
}

void TestDPIFontBatchRefresh()
{
    Raven::UIContext context;
    auto cache = Raven::CreateRef<Raven::UIFontAtlasDPICache>();
    auto panel = std::make_unique<Raven::UIElement>();
    auto label = std::make_unique<Raven::UILabel>();
    Raven::UILabel* ptr = label.get();
    panel->AddChild(std::move(label));
    context.GetRootElement().AddChild(std::move(panel));
    Check(context.GetPendingDPIFontCount() == 0u, "initial pending font count");
    Raven::UIFontAtlasBuildOptions options{};
    ptr->BindDPIFontCache(cache, "missing-font.ttf", { 65u }, options);
    Check(context.GetPendingDPIFontCount() == 1u, "nested label pending count");
    Check(context.RefreshPendingDPIFonts() == 0u, "missing font batch refresh fails safely");
    Check(ptr->IsDPIFontPending(), "failed label retains pending state");
    Check(ptr->GetDPIFontFailure() == Raven::UIFontAtlasBuildFailure::FontFileUnavailable,
        "missing font failure diagnostic");
    Check(context.GetPendingDPIFontCount() == 0u, "failed batch suppresses automatic retry");
    Check(context.RefreshPendingDPIFonts() == 0u, "blocked batch does not retry");
    context.SetDPIScale(2.0f, 2.0f);
    Check(context.GetPendingDPIFontCount() == 1u, "new dpi permits a fresh attempt");
    Check(context.RefreshPendingDPIFonts() == 0u, "new dpi missing font still fails");
    Check(context.GetPendingDPIFontCount() == 0u, "new dpi failure is also blocked");
    ptr->RetryDPIFont();
    Check(ptr->GetDPIFontFailure() == Raven::UIFontAtlasBuildFailure::None,
        "explicit retry clears diagnostic");
    Check(context.GetPendingDPIFontCount() == 1u, "explicit retry schedules batch");
    ptr->SetFont(nullptr);
    Check(context.GetPendingDPIFontCount() == 0u, "legacy font clears batch pending");
    Check(context.RefreshPendingDPIFonts() == 0u, "empty batch refresh");
}

void TestDPIFontAutoRebind()
{
    Raven::UIContext context;
    auto cache = Raven::CreateRef<Raven::UIFontAtlasDPICache>();
    auto label = std::make_unique<Raven::UILabel>();
    Raven::UILabel* ptr = label.get();
    context.GetRootElement().AddChild(std::move(label));
    Raven::UIFontAtlasBuildOptions options{};
    ptr->BindDPIFontCache(cache, "missing-font.ttf", { 65u, 66u }, options);
    Check(ptr->IsDPIFontPending(), "uncached font waits for GPU context");
    Check(cache->GetEntryCount() == 0u, "dpi callback does not build atlas");
    context.SetDPIScale(2.0f, 2.0f);
    Check(ptr->IsDPIFontPending(), "dpi switch leaves uncached font pending");
    Check(cache->GetEntryCount() == 0u, "dpi switch remains GPU free");
    Check(ptr->RefreshDPIFont() == false, "missing font build fails safely");
    Check(ptr->IsDPIFontPending(), "failed build stays pending");
    Check(ptr->GetDPIFontFailure() == Raven::UIFontAtlasBuildFailure::FontFileUnavailable,
        "missing font is diagnosed");
    ptr->SetFont(nullptr);
    Check(ptr->IsDPIFontPending() == false, "legacy font clears pending binding");
    context.SetDPIScale(1.0f, 1.0f);
    Check(ptr->IsDPIFontPending() == false, "legacy font remains unbound");
}

void TestDPIAtlasLabelBinding()
{
    Raven::UILabel label;
    label.SetScaleGlyphsWithDPI(false);
    label.SetFontDPI(nullptr, 2.0f);
    Check(label.GetScaleGlyphsWithDPI(), "dpi atlas enables glyph scaling");
    label.SetScaleGlyphsWithDPI(false);
    label.SetFontDPI(nullptr, 0.0f);
    Check(label.GetScaleGlyphsWithDPI() == false, "invalid atlas raster scale rejected");
    label.SetFont(nullptr);
    Check(label.GetFont() == nullptr, "legacy atlas setter retained");
}

void TestDPIGlyphScale()
{
    Raven::UIContext context;
    auto label = std::make_unique<Raven::UILabel>();
    label->SetScaleGlyphsWithDPI(true);
    Raven::UILabel* ptr = label.get();
    context.GetRootElement().AddChild(std::move(label));
    context.BeginFrame(Raven::math::Vec2(640.0f, 480.0f));
    context.EndFrame();
    Check(ptr->IsMeasureDirty() == false, "glyph scale clean after frame");
    context.SetDPIScale(1.5f, 2.0f);
    Check(ptr->IsMeasureDirty(), "glyph scale dpi invalidates measure");
    context.BeginFrame(Raven::math::Vec2(640.0f, 480.0f));
    context.EndFrame();
    Check(ptr->IsMeasureDirty() == false, "glyph scale remeasured");
    context.SetUserScale(1.25f);
    Check(ptr->IsMeasureDirty(), "glyph scale user scale invalidates measure");
    ptr->SetScaleGlyphsWithDPI(false);
    context.BeginFrame(Raven::math::Vec2(640.0f, 480.0f));
    context.EndFrame();
    context.SetDPIScale(2.0f, 2.0f);
    Check(ptr->IsMeasureDirty() == false, "legacy glyph scale unaffected");

    Raven::UIFontAtlas atlas;
    Raven::UITextLayoutOptions options{};
    options.GlyphScale = Raven::math::Vec2(0.0f, 1.0f);
    Check(Raven::UITextLayout::Build(atlas, "A", options).Metrics.LineCount == 0u,
        "invalid glyph scale rejected");
}

void TestDPILabelTypographyMetrics()
{
    Raven::UIContext context;
    auto label = std::make_unique<Raven::UILabel>();
    label->SetBaselineOffsetDIP(12.0f);
    label->SetLineHeightDIP(18.0f);
    Raven::UILabel* ptr = label.get();
    context.GetRootElement().AddChild(std::move(label));
    context.SetDPIScale(1.5f, 2.0f);
    CheckNear("label baseline dpi y", ptr->GetBaselineOffset(), 24.0f);
    CheckNear("label line height dpi y", ptr->GetLineHeight(), 36.0f);
    context.SetUserScale(1.25f);
    CheckNear("label baseline user scale", ptr->GetBaselineOffset(), 30.0f);
    CheckNear("label line height user scale", ptr->GetLineHeight(), 45.0f);
    ptr->SetLineHeight(21.0f);
    context.SetDPIScale(2.0f, 1.5f);
    CheckNear("label legacy line height", ptr->GetLineHeight(), 21.0f);
    CheckNear("label dip baseline updated", ptr->GetBaselineOffset(), 22.5f);
    ptr->SetBaselineOffset(7.0f);
    context.SetUserScale(2.0f);
    CheckNear("label legacy baseline", ptr->GetBaselineOffset(), 7.0f);
    CheckNear("label legacy line height after scale", ptr->GetLineHeight(), 21.0f);
}

void TestDPIAbsolutePosition()
{
    Raven::UIContext context;
    auto container = std::make_unique<Raven::UIElement>();
    container->SetPositionDIP(Raven::math::Vec2(10.0f, 20.0f));
    container->SetPreferredSizeDIP(Raven::math::Vec2(100.0f, 80.0f));
    auto child = std::make_unique<Raven::UIElement>();
    child->SetPositionDIP(Raven::math::Vec2(5.0f, 7.0f));
    child->SetPreferredSizeDIP(Raven::math::Vec2(20.0f, 10.0f));
    Raven::UIElement* childPtr = child.get();
    container->AddChild(std::move(child));
    Raven::UIElement* containerPtr = context.GetRootElement().AddChild(std::move(container));
    context.SetDPIScale(1.5f, 2.0f);
    context.BeginFrame(Raven::math::Vec2(800.0f, 600.0f));
    context.EndFrame();
    CheckNear("dpi absolute parent x", containerPtr->GetPosition().x, 15.0f);
    CheckNear("dpi absolute parent y", containerPtr->GetPosition().y, 40.0f);
    CheckNear("dpi absolute child x", childPtr->GetPosition().x, 7.5f);
    CheckNear("dpi absolute child y", childPtr->GetPosition().y, 14.0f);
    context.SetUserScale(2.0f);
    context.BeginFrame(Raven::math::Vec2(800.0f, 600.0f));
    context.EndFrame();
    CheckNear("rescaled parent x", containerPtr->GetPosition().x, 30.0f);
    CheckNear("rescaled child x", childPtr->GetPosition().x, 15.0f);
    context.BeginFrame(Raven::math::Vec2(800.0f, 600.0f));
    context.EndFrame();
    CheckNear("no position accumulation", childPtr->GetPosition().x, 15.0f);
    childPtr->SetPosition(Raven::math::Vec2(9.0f, 11.0f));
    context.SetDPIScale(2.0f, 2.0f);
    context.BeginFrame(Raven::math::Vec2(800.0f, 600.0f));
    context.EndFrame();
    CheckNear("legacy position after dpi", childPtr->GetPosition().x, 9.0f);
    CheckNear("legacy position after dpi y", childPtr->GetPosition().y, 11.0f);
    // Flow Layoutは親の配置結果が優先され、Absolute指定は再配置時まで保存します。
    containerPtr->SetLayoutMode(Raven::UILayoutMode::Vertical);
    context.BeginFrame(Raven::math::Vec2(800.0f, 600.0f));
    context.EndFrame();
    CheckNear("flow overrides position", childPtr->GetPosition().x, 0.0f);
    containerPtr->SetLayoutMode(Raven::UILayoutMode::Absolute);
    context.BeginFrame(Raven::math::Vec2(800.0f, 600.0f));
    context.EndFrame();
    CheckNear("absolute restores position", childPtr->GetPosition().x, 9.0f);
}

void TestDPISizeConstraints()
{
    Raven::UIContext context;
    auto element = std::make_unique<Raven::UIElement>();
    element->SetPreferredSizeDIP(Raven::math::Vec2(80.0f, 40.0f));
    element->SetMinSizeDIP(Raven::math::Vec2(90.0f, 20.0f));
    element->SetMaxSizeDIP(Raven::math::Vec2(100.0f, 30.0f));
    Raven::UIElement* ptr = context.GetRootElement().AddChild(std::move(element));
    context.SetDPIScale(1.5f, 2.0f);
    CheckNear("dpi min clamps width", ptr->GetPreferredSize().x, 135.0f);
    CheckNear("dpi max clamps height", ptr->GetPreferredSize().y, 60.0f);
    context.SetUserScale(1.25f);
    CheckNear("user scale min width", ptr->GetPreferredSize().x, 168.75f);
    CheckNear("user scale max height", ptr->GetPreferredSize().y, 75.0f);
    // Legacy setterへの切替後はDPIが変わっても、その軸の制約は固定値のままです。
    ptr->SetMinSize(Raven::math::Vec2(10.0f, 10.0f));
    ptr->SetMaxSize(Raven::math::Vec2(120.0f, 80.0f));
    context.SetDPIScale(2.0f, 2.0f);
    CheckNear("legacy max clamps dip width", ptr->GetPreferredSize().x, 120.0f);
    CheckNear("legacy max clamps dip height", ptr->GetPreferredSize().y, 80.0f);
    // Contextを離れたElementはDIP等倍で再計算されます。
    Raven::Scope<Raven::UIElement> detached = context.GetRootElement().DetachChild(ptr);
    CheckNear("detached dip width", detached->GetPreferredSize().x, 80.0f);
    CheckNear("detached dip height", detached->GetPreferredSize().y, 40.0f);
}

void TestDPILayoutMetrics()
{
    Raven::UIContext context;
    auto container = std::make_unique<Raven::UIElement>();
    container->SetLayoutMode(Raven::UILayoutMode::Vertical);
    container->SetPaddingDIP(Raven::UIThickness(4.0f));
    container->SetSpacingDIP(3.0f);
    auto child = std::make_unique<Raven::UIElement>();
    child->SetPreferredSizeDIP(Raven::math::Vec2(80.0f, 20.0f));
    child->SetMarginDIP(Raven::UIThickness(2.0f));
    Raven::UIElement* childPtr = child.get();
    container->AddChild(std::move(child));
    Raven::UIElement* containerPtr = context.GetRootElement().AddChild(std::move(container));
    context.SetDPIScale(1.5f, 2.0f);
    context.BeginFrame(Raven::math::Vec2(800.0f, 600.0f));
    context.EndFrame();
    CheckNear("dpi preferred width", childPtr->GetPreferredSize().x, 120.0f);
    CheckNear("dpi preferred height", childPtr->GetPreferredSize().y, 40.0f);
    CheckNear("dpi padding x", containerPtr->GetPadding().Left, 6.0f);
    CheckNear("dpi padding y", containerPtr->GetPadding().Top, 8.0f);
    CheckNear("dpi margin x", childPtr->GetMargin().Left, 3.0f);
    CheckNear("dpi margin y", childPtr->GetMargin().Top, 4.0f);
    context.SetUserScale(1.25f);
    CheckNear("user scaled width", childPtr->GetPreferredSize().x, 150.0f);
    CheckNear("user scaled height", childPtr->GetPreferredSize().y, 50.0f);
    // 同じDPI通知ではLayoutを再度Dirtyにしません。
    context.BeginFrame(Raven::math::Vec2(800.0f, 600.0f));
    context.EndFrame();
    context.SetDPIScale(1.5f, 2.0f);
    Check(childPtr->IsMeasureDirty() == false, "unchanged dpi does not invalidate");
    // 従来のWindow座標setterでDIP指定を明示的に解除できます。
    childPtr->SetPreferredSize(Raven::math::Vec2(33.0f, 11.0f));
    context.SetDPIScale(2.0f, 2.0f);
    CheckNear("legacy size after dpi", childPtr->GetPreferredSize().x, 33.0f);
    CheckNear("legacy size after dpi y", childPtr->GetPreferredSize().y, 11.0f);
}

// GPU不要のRenderer Spyで、DPIとFramebuffer倍率が混同されないことを検証します。
class FramebufferSizeRenderer final : public Raven::UIRenderer
{
public:
    Raven::math::Vec2 LastViewport{};
    Raven::math::Vec2 LastFramebuffer{};
    std::size_t Calls = 0u;

    void Render(const Raven::UIDrawList&,
        const Raven::math::Vec2& viewportSize,
        const Raven::math::Vec2& framebufferSize) override
    {
        LastViewport = viewportSize;
        LastFramebuffer = framebufferSize;
        ++Calls;
    }
};

void TestRuntimeToolkitNavigation()
{
    int actions = 0;
    Raven::UIContext context;
    auto renderer = std::make_unique<FramebufferSizeRenderer>();
    auto* observed = renderer.get();
    context.SetRenderer(std::move(renderer));
    Raven::UINavigationManager navigation(context);
    auto hud = std::make_unique<Raven::HUDScreen>();
    Check(navigation.PushScreen(std::move(hud)), "runtime toolkit HUD");
    auto title = std::make_unique<Raven::TitleScreen>(nullptr, [] {}, [&actions] { ++actions; }, [] {});
    auto* screen = title.get();
    Check(navigation.PushScreen(std::move(title)), "runtime toolkit menu");
    auto& root = screen->GetRootElement();
    auto* settings = root.FindByPath("Menu/SettingsButton");
    Check(settings != nullptr, "runtime toolkit Settings button");
    Raven::PropertyAnimationTrack<float> track;
    track.Binding.TargetPath = "Menu/SettingsButton";
    track.Binding.Property = "Opacity";
    track.Curve.GetKeys().push_back({0.0f, 1.0f});
    track.Curve.GetKeys().push_back({1.0f, 0.5f});
    Raven::AnimationClip clip(1.0f);
    Check(clip.AddPropertyTrack(std::move(track)), "runtime toolkit animation track");
    Raven::UIAnimationBinding binding;
    Check(binding.Resolve(root, clip) && binding.Apply(clip, 1.0f),
        "runtime toolkit applies shared animation");
    CheckNear("runtime toolkit opacity", settings->GetOpacity(), 0.5f);
    context.BeginFrame({800.0f, 600.0f});
    context.EndFrame();
    Check(observed->Calls == 1u && context.GetDrawList().GetCommandCount() > 0u,
        "runtime toolkit submits UIContext draw list through UIRenderer");

    Raven::GamepadState state{};
    screen->UpdateGamepad(&state);
    for (int step = 0; step < 2; ++step)
    {
        state.LeftStickY = -1.0f;
        screen->UpdateGamepad(&state);
        screen->UpdateGamepad(&state);
        state.LeftStickY = 0.0f;
        screen->UpdateGamepad(&state);
    }
    Check(context.GetFocusedElement() == settings, "runtime toolkit stick moves focus once per press");
    state.ButtonA = true;
    screen->UpdateGamepad(&state);
    screen->UpdateGamepad(&state);
    Check(actions == 1, "runtime toolkit confirm uses existing button action once");
    screen->UpdateGamepad(nullptr);
    screen->UpdateGamepad(&state);
    Check(actions == 1, "runtime toolkit reconnect does not replay held confirm");
    int backs = 0;
    int resumes = 0;
    auto pause = std::make_unique<Raven::PauseScreen>(nullptr, [&resumes] { ++resumes; }, [] {}, [] {});
    auto* pauseScreen = pause.get();
    Check(navigation.PushScreen(std::move(pause)), "runtime toolkit Pause menu");
    auto settingsMenu = std::make_unique<Raven::SettingsScreen>(nullptr, [&backs] { ++backs; });
    auto* settingsScreen = settingsMenu.get();
    Check(navigation.PushScreen(std::move(settingsMenu)), "runtime toolkit Settings menu");
    context.BeginFrame({800.0f, 600.0f});
    context.EndFrame();
    const auto confirm = [&state](Raven::UIScreen& menu)
    {
        state.ButtonA = false;
        menu.UpdateGamepad(&state);
        state.ButtonA = true;
        menu.UpdateGamepad(&state);
        menu.UpdateGamepad(&state);
    };
    settingsScreen->UpdateGamepad(&state);
    Check(backs == 0, "opening Settings with held confirm does not close it");
    confirm(*settingsScreen);
    Check(backs == 0, "first Settings confirm focuses Back");
    confirm(*settingsScreen);
    Check(backs == 1, "Settings Back action fires once");
    navigation.PopScreen();
    pauseScreen->UpdateGamepad(&state);
    Check(resumes == 0, "returning to Pause with held confirm does not resume");
    confirm(*pauseScreen);
    confirm(*pauseScreen);
    Check(resumes == 1, "Pause Resume action fires once");
}

void TestWindowFramebufferMetrics()
{
    Raven::UIContext context;
    auto renderer = std::make_unique<FramebufferSizeRenderer>();
    FramebufferSizeRenderer* spy = renderer.get();
    context.SetRenderer(std::move(renderer));

    // Content ScaleとFramebuffer比率はOS/Monitorにより一致するとは限りません。
    context.BeginFrame(Raven::math::Vec2(800.0f, 600.0f),
        Raven::math::Vec2(1200.0f, 900.0f), 2.0f, 1.5f);
    CheckNear("window dpi x", context.GetDPIScaleX(), 2.0f);
    CheckNear("window dpi y", context.GetDPIScaleY(), 1.5f);
    CheckNear("window layout width", context.GetLayoutViewportSize().x, 400.0f);
    CheckNear("window layout height", context.GetLayoutViewportSize().y, 400.0f);
    context.EndFrame();
    Check(spy->Calls == 1u, "window renderer called");
    CheckNear("window logical width", spy->LastViewport.x, 800.0f);
    CheckNear("window framebuffer width", spy->LastFramebuffer.x, 1200.0f);

    // 最小化中の0 PixelをWindow論理サイズで代替しないことを確認します。
    context.BeginFrame(Raven::math::Vec2(800.0f, 600.0f),
        Raven::math::Vec2(0.0f, 0.0f), 1.0f, 1.0f);
    context.EndFrame();
    CheckNear("minimized framebuffer width", spy->LastFramebuffer.x, 0.0f);
    CheckNear("minimized framebuffer height", spy->LastFramebuffer.y, 0.0f);

    // 復帰後は以前のDPI/Framebuffer値を持ち越しません。
    context.BeginFrame(Raven::math::Vec2(640.0f, 480.0f),
        Raven::math::Vec2(640.0f, 480.0f), 1.0f, 1.0f);
    context.EndFrame();
    CheckNear("restored dpi", context.GetDPIScaleX(), 1.0f);
    CheckNear("restored framebuffer", spy->LastFramebuffer.x, 640.0f);

    // 補助Windowが別UIContextを所有する場合、DPI/Viewport/FramebufferがMainへ漏れません。
    Raven::UIContext auxiliary;
    auto auxiliaryRenderer = std::make_unique<FramebufferSizeRenderer>();
    FramebufferSizeRenderer* auxiliarySpy = auxiliaryRenderer.get();
    auxiliary.SetRenderer(std::move(auxiliaryRenderer));
    auxiliary.BeginFrame(Raven::math::Vec2(480.0f, 320.0f),
        Raven::math::Vec2(720.0f, 480.0f), 1.5f, 1.5f);
    auxiliary.EndFrame();
    CheckNear("auxiliary dpi", auxiliary.GetDPIScaleX(), 1.5f);
    CheckNear("auxiliary framebuffer", auxiliarySpy->LastFramebuffer.x, 720.0f);
    CheckNear("main dpi isolated", context.GetDPIScaleX(), 1.0f);
    CheckNear("main viewport isolated", context.GetViewportSize().x, 640.0f);
    CheckNear("main framebuffer isolated", spy->LastFramebuffer.x, 640.0f);

    // Root直下Widgetの所有権を補助Windowへ移し、同一ObjectをMainへ戻せます。
    auto movable = std::make_unique<Raven::UIElement>();
    Raven::UIElement* widget = movable.get();
    Check(context.GetRootElement().AddChild(std::move(movable)) == widget,
        "transfer source child added");
    Check(context.TransferRootChildTo(auxiliary, widget),
        "transfer to auxiliary");
    Check(widget->GetContext() == &auxiliary, "transfer updates context");
    Check(widget->GetParent() == &auxiliary.GetRootElement(),
        "transfer updates parent");
    Check(auxiliary.GetRootElement().GetChildren().back().get() != widget,
        "transfer keeps popup layer in front");
    Check(auxiliary.TransferRootChildTo(context, widget),
        "transfer back to main");
    Check(widget->GetContext() == &context, "transfer restores context");
    context.BeginFrame(Raven::math::Vec2(640.0f, 480.0f));
    Check(context.DetachRootChild(widget) == nullptr,
        "close child extraction rejects active frame");
    context.EndFrame();
    Raven::Scope<Raven::UIElement> saved = context.DetachRootChild(widget);
    Check(saved.get() == widget && widget->GetContext() == nullptr,
        "close child extraction preserves ownership");
    Check(context.AddRootChild(std::move(saved)) == widget,
        "close child extraction restores main root");
    Check(context.GetRootElement().GetChildren().back().get() != widget,
        "close child extraction retains popup front order");
    Check(context.TransferRootChildTo(context, widget) == false,
        "transfer rejects same context");
    context.BeginFrame(Raven::math::Vec2(640.0f, 480.0f));
    Check(context.TransferRootChildTo(auxiliary, widget) == false,
        "transfer rejects active frame");
    context.EndFrame();

    auxiliary.BeginFrame(Raven::math::Vec2(480.0f, 320.0f));
    Check(context.TransferRootChildTo(auxiliary, widget) == false,
        "transfer rejects destination active frame");
    auxiliary.EndFrame();

    Raven::UIContext unrelated;
    auto foreign = std::make_unique<Raven::UIElement>();
    Raven::UIElement* foreignWidget = foreign.get();
    unrelated.GetRootElement().AddChild(std::move(foreign));
    Check(context.TransferRootChildTo(auxiliary, foreignWidget) == false,
        "transfer rejects child of another context");
    Check(foreignWidget->GetContext() == &unrelated,
        "rejected transfer preserves ownership");
}

void TestDPIContextCoordinates()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(1200.0f, 800.0f));
    CheckNear("default layout viewport x", context.GetLayoutViewportSize().x, 1200.0f);
    CheckNear("default layout viewport y", context.GetLayoutViewportSize().y, 800.0f);

    // X/Y別DPIとユーザー倍率を合成しても、Window座標との往復変換が成立します。
    context.SetDPIScale(1.5f, 2.0f);
    context.SetUserScale(1.25f);
    CheckNear("effective dpi x", context.GetEffectiveScaleX(), 1.875f);
    CheckNear("effective dpi y", context.GetEffectiveScaleY(), 2.5f);
    CheckNear("layout viewport x", context.GetLayoutViewportSize().x, 640.0f);
    CheckNear("layout viewport y", context.GetLayoutViewportSize().y, 320.0f);
    const Raven::math::Vec2 window(375.0f, 250.0f);
    const Raven::math::Vec2 layout = context.WindowToLayoutPosition(window);
    CheckNear("window to layout x", layout.x, 200.0f);
    CheckNear("window to layout y", layout.y, 100.0f);
    const Raven::math::Vec2 restored = context.LayoutToWindowPosition(layout);
    CheckNear("layout to window x", restored.x, window.x);
    CheckNear("layout to window y", restored.y, window.y);
    // 既存APIの座標系を勝手に変えないことを保証します。
    CheckNear("window viewport unchanged", context.GetViewportSize().x, 1200.0f);
    context.SetDPIScale(0.0f, std::numeric_limits<float>::infinity());
    context.SetUserScale(-1.0f);
    CheckNear("invalid dpi x", context.GetEffectiveScaleX(), 1.0f);
    CheckNear("invalid dpi y", context.GetEffectiveScaleY(), 1.0f);
    context.EndFrame();
}

// Theme共有は外観だけを対象とし、入力状態とActionの所有権をInstance間で共有しません。
void TestButtonSharedStyle()
{
    Raven::UIButton detachedA, detachedB;
    Check(&detachedA.GetNormalColor() == &detachedB.GetNormalColor(), "detached buttons share immutable defaults");
    Raven::UIContext context, other;
    auto first = std::make_unique<Raven::UIButton>();
    auto second = std::make_unique<Raven::UIButton>();
    auto* a = first.get();
    auto* b = second.get();
    a->SetSize({80.0f, 24.0f});
    b->SetSize({80.0f, 24.0f});
    b->SetPosition({100.0f, 0.0f});
    int clicksA = 0, clicksB = 0;
    a->SetOnClick([&]() { ++clicksA; });
    b->SetOnClick([&]() { ++clicksB; });
    context.AddRootChild(std::move(first));
    context.AddRootChild(std::move(second));
    Check(&a->GetNormalColor() == &b->GetNormalColor(), "attached buttons share theme colors");
    const auto original = context.GetTheme().Button.NormalColor;
    Raven::AllocationMeasurement initial, subsequent;
    {
        Raven::AllocationMeasurementScope scope(initial);
        a->SetNormalColor(original);
    }
    {
        Raven::AllocationMeasurementScope scope(subsequent);
        a->SetNormalColor(original);
        a->SetHoveredColor({0.1f, 0.2f, 0.3f, 1.0f});
        a->SetPressedColor({0.2f, 0.3f, 0.4f, 1.0f});
    }
    if (initial.Available == true)
    {
        Check(initial.Count == 1u && subsequent.Count == 0u, "style allocates once per overridden button");
    }
    context.SetTheme(Raven::UITheme::CreateDefaultLight());
    Check(a->GetNormalColor() == original, "equal-value explicit override survives theme change");
    Check(&b->GetNormalColor() == &context.GetTheme().Button.NormalColor, "other button follows theme");
    Check(&a->GetFocusedColor() == &context.GetTheme().Button.FocusedColor, "unset color follows theme after other overrides");
    CheckNear("hover override", a->GetHoveredColor().x, 0.1f);
    CheckNear("pressed override", a->GetPressedColor().x, 0.2f);
    context.BeginFrame({240.0f, 100.0f});
    context.EndFrame();
    Check(context.SetFocus(a), "first button receives explicit keyboard focus");
    context.RouteMouseDown({10.0f, 10.0f}, Raven::UIMouseButton::Left);
    Check(a->IsHovered() && a->IsPressed() && a->IsFocused(), "first button receives input state");
    Check(b->IsHovered() == false && b->IsPressed() == false && b->IsFocused() == false, "shared style keeps input state independent");
    context.RouteMouseUp({10.0f, 10.0f}, Raven::UIMouseButton::Left);
    Check(clicksA == 1 && clicksB == 0, "shared style keeps click handler independent");
    auto moving = context.GetRootElement().DetachChild(a);
    Check(a->GetContext() == nullptr && a->IsHovered() == false && a->IsPressed() == false && a->IsFocused() == false,
        "detaching clears context-owned interaction state");
    Check(&a->GetFocusedColor() == &detachedA.GetFocusedColor(), "detached unset color returns shared default");
    other.AddRootChild(std::move(moving));
    Check(&a->GetFocusedColor() == &other.GetTheme().Button.FocusedColor, "moved unset color follows destination theme");
    a->SetFocusedColor({0.3f, 0.4f, 0.5f, 1.0f});
    other.SetTheme(Raven::UITheme::CreateDefaultLight());
    CheckNear("focus override", a->GetFocusedColor().x, 0.3f);
    Check(a->GetNormalColor() == original, "moved explicit override survives context transfer");
}

void TestUITheme()
{
    Raven::UIContext context;
    Raven::UIContext otherContext;
    auto button = std::make_unique<Raven::UIButton>();
    Raven::UIButton* buttonPtr = button.get();
    button->SetSize(Raven::math::Vec2(80.0f, 24.0f));
    context.GetRootElement().AddChild(std::move(button));

    auto panel = std::make_unique<Raven::UIPanel>();
    Raven::UIPanel* panelPtr = panel.get();
    panel->SetSize(Raven::math::Vec2(80.0f, 24.0f));
    context.GetRootElement().AddChild(std::move(panel));

    auto slider = std::make_unique<Raven::UISlider>();
    slider->SetSize(Raven::math::Vec2(80.0f, 24.0f));
    context.GetRootElement().AddChild(std::move(slider));

    auto input = std::make_unique<Raven::UIInputText>();
    input->SetSize(Raven::math::Vec2(80.0f, 24.0f));
    context.GetRootElement().AddChild(std::move(input));

    auto scroll = std::make_unique<Raven::UIScrollView>();
    Raven::UIScrollView* scrollPtr = scroll.get();
    scroll->SetSize(Raven::math::Vec2(80.0f, 24.0f));
    context.GetRootElement().AddChild(std::move(scroll));

    // Theme変更が既存Treeへ反映され、別Contextへ漏れないことを検証します。
    const Raven::UITheme light = Raven::UITheme::CreateDefaultLight();
    context.SetTheme(light);
    CheckNear("theme button light", buttonPtr->GetNormalColor().x, light.Button.NormalColor.x);
    CheckNear("theme panel light", panelPtr->GetBackgroundColor().x, light.Panel.BackgroundColor.x);
    CheckNear("theme scrollbar light", scrollPtr->GetScrollBarTrackColor().x, light.ScrollBar.TrackColor.x);
    CheckNear("other context dark", otherContext.GetTheme().Button.NormalColor.x, 0.24f);

    context.BeginFrame(Raven::math::Vec2(320.0f, 240.0f));
    context.EndFrame();
    const auto& commands = context.GetDrawList().GetCommands();
    Check(commands.size() >= 5u, "theme draw commands");
    CheckNear("theme button draw", commands[0u].Color.x, light.Button.NormalColor.x);
    CheckNear("theme panel draw", commands[1u].Color.x, light.Panel.BackgroundColor.x);
    CheckNear("theme slider draw", commands[2u].Color.x, light.Slider.TrackColor.x);
    CheckNear("theme input draw", commands[4u].Color.x, light.InputText.BackgroundColor.x);

    // 個別指定した状態だけThemeより優先し、未指定状態はTheme変更に追従します。
    buttonPtr->SetNormalColor(Raven::math::Vec4(0.11f, 0.22f, 0.33f, 1.0f));
    scrollPtr->SetScrollBarThumbColor(Raven::math::Vec4(0.15f, 0.25f, 0.35f, 1.0f));
    context.SetTheme(Raven::UITheme::CreateDefaultDark());
    CheckNear("theme button override", buttonPtr->GetNormalColor().x, 0.11f);
    CheckNear("theme button hover fallback", buttonPtr->GetHoveredColor().x, 0.32f);
    CheckNear("theme scrollbar override", scrollPtr->GetScrollBarThumbColor().x, 0.15f);
    CheckNear("theme scrollbar fallback", scrollPtr->GetScrollBarTrackColor().x, 0.06f);
    context.BeginFrame(Raven::math::Vec2(320.0f, 240.0f));
    context.EndFrame();
    CheckNear("theme button draw override",
        context.GetDrawList().GetCommands()[0u].Color.x, 0.11f);

    // Editor shell共通寸法はContext接続時に適用し、Panelごとの数値複製を防ぎます。
    Raven::UIContext editorContext;
    Raven::UITheme editorTheme = Raven::UITheme::CreateDefaultDark();
    editorTheme.Editor.MenuTriggerSize = Raven::math::Vec2(112.0f, 36.0f);
    editorTheme.Editor.MenuTriggerLabelOffset = Raven::math::Vec2(14.0f, 4.0f);
    editorTheme.Editor.MenuPopupWidth = 236.0f;
    editorTheme.Editor.MenuPopupPadding = 8.0f;
    editorTheme.Editor.MenuItemSpacing = 4.0f;
    editorTheme.Editor.MenuItemSize = Raven::math::Vec2(220.0f, 30.0f);
    editorTheme.Editor.CollapsibleHeaderSize = Raven::math::Vec2(280.0f, 38.0f);
    editorTheme.Editor.SeparatorSize = Raven::math::Vec2(180.0f, 2.0f);
    editorTheme.Editor.SeparatorColor = Raven::math::Vec4(0.21f, 0.31f, 0.41f, 1.0f);
    editorContext.SetTheme(editorTheme);
    editorContext.BeginFrame(Raven::math::Vec2(640.0f, 480.0f));

    auto menuBar = std::make_unique<Raven::UIMenuBar>();
    const std::size_t menuIndex = menuBar->AddMenu("File");
    Check(menuBar->AddItem(menuIndex, "Open", []() {}), "editor style menu item");
    Raven::UIMenuBar* menuBarPointer = menuBar.get();
    editorContext.GetRootElement().AddChild(std::move(menuBar));
    CheckNear("editor style menu width",
        menuBarPointer->GetChildren()[0u]->GetPreferredSize().x, 112.0f);
    CheckNear("editor style menu label x",
        menuBarPointer->GetChildren()[0u]->GetChildren()[0u]->GetPosition().x, 14.0f);
    Check(menuBarPointer->ToggleMenu(menuIndex), "editor style menu opens");
    CheckNear("editor style popup width",
        editorContext.GetOpenPopup()->GetPreferredSize().x, 236.0f);
    CheckNear("editor style popup item x",
        editorContext.GetOpenPopup()->GetChildren()[0u]->GetPosition().x, 8.0f);
    editorTheme.Editor.MenuPopupWidth = 248.0f;
    editorTheme.Editor.MenuPopupBackgroundColor =
        Raven::math::Vec4(0.27f, 0.37f, 0.47f, 1.0f);
    editorContext.SetTheme(editorTheme);
    Check(menuBarPointer->ToggleMenu(menuIndex), "editor style menu closes after theme update");
    Check(menuBarPointer->ToggleMenu(menuIndex), "editor style menu reopens after theme update");
    CheckNear("editor style existing popup width",
        editorContext.GetOpenPopup()->GetPreferredSize().x, 248.0f);
    const auto* styledPopup = static_cast<const Raven::UIPanel*>(editorContext.GetOpenPopup());
    CheckNear("editor style existing popup color",
        styledPopup->GetBackgroundColor().x, 0.27f);

    auto section = std::make_unique<Raven::UICollapsibleSection>();
    Raven::UICollapsibleSection* sectionPointer = section.get();
    editorContext.GetRootElement().AddChild(std::move(section));
    CheckNear("editor style section width",
        sectionPointer->GetHeader()->GetPreferredSize().x, 280.0f);
    CheckNear("editor style section height",
        sectionPointer->GetHeader()->GetPreferredSize().y, 38.0f);

    auto separator = std::make_unique<Raven::UISeparator>();
    Raven::UISeparator* separatorPointer = separator.get();
    editorContext.GetRootElement().AddChild(std::move(separator));
    CheckNear("editor style separator height", separatorPointer->GetPreferredSize().y, 2.0f);
    CheckNear("editor style separator color", separatorPointer->GetColor().x, 0.21f);
    editorTheme.Editor.SeparatorColor = Raven::math::Vec4(0.71f, 0.61f, 0.51f, 1.0f);
    editorContext.SetTheme(editorTheme);
    CheckNear("editor style separator theme update", separatorPointer->GetColor().x, 0.71f);
    separatorPointer->SetColor(Raven::math::Vec4(0.12f, 0.22f, 0.32f, 1.0f));
    CheckNear("editor style separator override", separatorPointer->GetColor().x, 0.12f);
    editorContext.EndFrame();
}

void TestStatisticsSnapshot()
{
    Raven::CPUProfileFrame profile{};
    profile.FrameIndex = 42u;
    profile.FrameTimeMilliseconds = 7.5;
    profile.Results.push_back(Raven::CPUProfileResult{ "Physics", 2.0, {}, 0u });
    profile.Results.push_back(Raven::CPUProfileResult{ "Render", 4.0, {}, 1u });
    profile.Results.push_back(Raven::CPUProfileResult{ "Physics", 3.0, {}, 1u });
    profile.Counters.push_back(Raven::CPUProfileCounter{ "Z.Counter", 1.0 });
    profile.Counters.push_back(Raven::CPUProfileCounter{ "A.Counter", 2.0 });
    profile.Counters.push_back(Raven::CPUProfileCounter{ "Z.Counter", 3.0 });

    Raven::StatisticsSnapshotInput input{};
    input.DeltaTime = 0.02f;
    input.WindowWidth = 1280u;
    input.WindowHeight = 720u;
    input.Renderer.DrawCalls = 12u;
    input.Renderer.IndexCount = 120u;
    input.Renderer.TriangleCount = 40u;
    input.UI.Available = true;
    input.UI.BuildMilliseconds = 1.25;
    input.UI.DrawCommandCount = 30u;
    input.UI.VertexCount = 120u;
    input.UI.IndexCount = 180u;
    input.UI.TextureSwitchCount = 4u;
    input.UI.FrameAllocationCount = 2u;
    input.UI.FrameAllocatedBytes = 2048u;
    input.UI.RetainedAllocationBytes = 4096u;
    input.UI.ElementCount = 80u;
    input.UI.PeakElementCount = 96u;
    input.CPUProfilerEnabled = true;
    input.CPUProfile = &profile;
    const Raven::StatisticsSnapshot snapshot = Raven::BuildStatisticsSnapshot(input);

    Check(snapshot.Runtime.FrameTimingAvailable == true,
        "statistics snapshot frame timing available");
    CheckNear("statistics snapshot fps", snapshot.Runtime.FramesPerSecond, 50.0f);
    CheckNear("statistics snapshot frame ms", snapshot.Runtime.FrameTimeMilliseconds, 20.0f);
    Check(snapshot.Runtime.WindowWidth == 1280u && snapshot.Runtime.WindowHeight == 720u,
        "statistics snapshot window");
    Check(snapshot.Renderer.DrawCalls == 12u && snapshot.Renderer.TriangleCount == 40u,
        "statistics snapshot renderer");
    Check(snapshot.UI.Available == true && snapshot.UI.DrawCommandCount == 30u &&
        snapshot.UI.VertexCount == 120u && snapshot.UI.IndexCount == 180u &&
        snapshot.UI.TextureSwitchCount == 4u &&
        snapshot.UI.FrameAllocationCount == 2u &&
        snapshot.UI.FrameAllocatedBytes == 2048u &&
        snapshot.UI.RetainedAllocationBytes == 4096u &&
        snapshot.UI.ElementCount == 80u && snapshot.UI.PeakElementCount == 96u,
        "statistics snapshot Raven UI metrics");
    CheckNear("statistics snapshot Raven UI build ms",
        static_cast<float>(snapshot.UI.BuildMilliseconds), 1.25f);
    Check(snapshot.Physics.Available == false, "statistics snapshot no scene");
    Check(snapshot.CPUProfiler.FrameAvailable == true,
        "statistics snapshot previous profiler frame available");
    Check(snapshot.CPUProfiler.FrameIndex == 42u, "statistics snapshot profile frame");
    Check(snapshot.CPUProfiler.ProfileAggregates.size() == 2u,
        "statistics snapshot profile aggregate count");
    Check(snapshot.CPUProfiler.ProfileAggregates[0u].Name == "Physics",
        "statistics snapshot profile sorted");
    CheckNear("statistics snapshot profile total",
        static_cast<float>(snapshot.CPUProfiler.ProfileAggregates[0u].TotalMilliseconds), 5.0f);
    CheckNear("statistics snapshot profile max",
        static_cast<float>(snapshot.CPUProfiler.ProfileAggregates[0u].MaxMilliseconds), 3.0f);
    Check(snapshot.CPUProfiler.ProfileAggregates[0u].CallCount == 2u,
        "statistics snapshot profile calls");
    Check(snapshot.CPUProfiler.CounterAggregates.size() == 2u,
        "statistics snapshot counter aggregate count");
    Check(snapshot.CPUProfiler.CounterAggregates[0u].Name == "A.Counter" &&
        snapshot.CPUProfiler.CounterAggregates[1u].Name == "Z.Counter",
        "statistics snapshot counters sorted");
    CheckNear("statistics snapshot counter total",
        static_cast<float>(snapshot.CPUProfiler.CounterAggregates[1u].Total), 4.0f);
    Check(snapshot.CPUProfiler.CounterAggregates[1u].SampleCount == 2u,
        "statistics snapshot counter samples");

    // Snapshotは元frameから値をコピーし、次frame開始時のbuffer更新に影響されません。
    profile.Results[0u].DurationMilliseconds = 99.0;
    CheckNear("statistics snapshot stable raw result",
        static_cast<float>(snapshot.CPUProfiler.RawResults[0u].DurationMilliseconds), 2.0f);

    input.DeltaTime = std::numeric_limits<float>::infinity();
    input.CPUProfilerEnabled = false;
    const Raven::StatisticsSnapshot disabled = Raven::BuildStatisticsSnapshot(input);
    CheckNear("statistics snapshot invalid delta fps", disabled.Runtime.FramesPerSecond, 0.0f);
    CheckNear("statistics snapshot invalid delta ms", disabled.Runtime.FrameTimeMilliseconds, 0.0f);
    Check(disabled.Runtime.FrameTimingAvailable == false,
        "statistics snapshot invalid delta unavailable");
    Check(disabled.CPUProfiler.FrameAvailable == false,
        "statistics snapshot disabled profiler frame unavailable");
    Check(disabled.CPUProfiler.ProfileAggregates.empty(),
        "statistics snapshot disabled profiler skips aggregation");
    Check(disabled.CPUProfiler.RawResults.empty(),
        "statistics snapshot disabled profiler skips copy");

    input.DeltaTime = 0.02f;
    input.CPUProfilerEnabled = true;
    input.CPUProfile = nullptr;
    const Raven::StatisticsSnapshot pending = Raven::BuildStatisticsSnapshot(input);
    Check(pending.CPUProfiler.Enabled == true && pending.CPUProfiler.FrameAvailable == false,
        "statistics snapshot enabled profiler without completed frame");
}

void TestCPUProfilerFrameAvailabilityReset()
{
    Raven::CPUProfiler& profiler = Raven::CPUProfiler::Get();
    const bool restoreEnabled = profiler.IsEnabled();
    profiler.SetEnabled(true);
    profiler.BeginFrame();
    profiler.BeginFrame();
    Check(profiler.GetLastFrame().FrameIndex > 0u,
        "CPU profiler publishes completed frame");

    profiler.SetEnabled(false);
    Check(profiler.GetLastFrame().FrameIndex == 0u,
        "CPU profiler disable invalidates completed frame");
    profiler.SetEnabled(true);
    Check(profiler.GetLastFrame().FrameIndex == 0u,
        "CPU profiler re-enable starts without completed frame");
    profiler.SetEnabled(restoreEnabled);
}

void TestStatisticsUIRecording()
{
    Raven::StatisticsUIRecording recording;
    Raven::StatisticsUISnapshot sample;
    sample.Available = true;
    sample.FrameIndex = 1u;
    sample.BuildMilliseconds = 2.0;
    sample.DrawCommandCount = 10u;
    sample.VertexCount = 20u;
    sample.IndexCount = 30u;
    sample.TextureSwitchCount = 4u;
    sample.FrameAllocationCount = 5u;
    sample.FrameAllocatedBytes = 60u;
    sample.RetainedAllocationBytes = 70u;
    sample.ElementCount = 8u;
    sample.PeakElementCount = 9u;
    recording.AddSample(sample);
    Check(recording.GetSampleCount() == 0u, "recording initially stopped");
    std::string message;
    Check(recording.SaveCSV("", message) == false, "recording empty save rejected");
    recording.Start();
    sample.Available = false;
    recording.AddSample(sample);
    sample.Available = true;
    sample.BuildMilliseconds = std::numeric_limits<double>::infinity();
    recording.AddSample(sample);
    sample.BuildMilliseconds = -1.0;
    recording.AddSample(sample);
    Check(recording.GetSampleCount() == 0u, "recording skips unavailable and invalid samples");
    sample.BuildMilliseconds = 2.0;
    recording.AddSample(sample);
    recording.AddSample(sample);
    sample.FrameIndex = 0u;
    recording.AddSample(sample);
    Check(recording.GetSampleCount() == 1u, "recording skips duplicate and old frames");
    sample.FrameIndex = 2u;
    sample.BuildMilliseconds = 4.0;
    sample.DrawCommandCount = 30u;
    recording.AddSample(sample);
    CheckNear("recording mean build", recording.GetAverages()[0], 3.0);
    CheckNear("recording max build", recording.GetMaxima()[0], 4.0);
    CheckNear("recording mean commands", recording.GetAverages()[1], 20.0);
    Check(recording.SaveCSV("", message) == false, "recording active save rejected");
    for (std::size_t index = 2u; index < 10u; ++index)
    {
        const double expected[] = { 20.0, 30.0, 4.0, 5.0, 60.0, 70.0, 8.0, 9.0 };
        CheckNear("recording metric mean", recording.GetAverages()[index], expected[index - 2u]);
        CheckNear("recording metric maximum", recording.GetMaxima()[index], expected[index - 2u]);
    }
    recording.Stop();
    sample.FrameIndex = 3u;
    recording.AddSample(sample);
    Check(recording.GetSampleCount() == 2u, "recording stop preserves samples");
    namespace fs = std::filesystem;
    const fs::path directory = fs::temp_directory_path() / ("raven-recording-test-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(directory);
    const fs::path output = directory / "session.csv";
    Check(recording.SaveCSV(output.string(), message), "recording saves CSV");
    std::ifstream stream(output);
    const std::string csv((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    stream.close();
    Check(csv.find("main_window_ui,build_ms,2,3,4") != std::string::npos,
        "recording CSV preserves sample count mean and max");
    Check(std::count(csv.begin(), csv.end(), '\n') == static_cast<std::ptrdiff_t>(Raven::StatisticsUIRecording::MetricCount + 1u), "recording CSV includes all metrics");
    Check(recording.SaveCSV(output.string(), message) == false, "recording refuses overwrite");
    Check(recording.SaveCSV((directory / "missing" / "session.csv").string(), message) == false,
        "recording reports file failure");
    fs::remove_all(directory);
    recording.Start();
    Check(recording.IsRecording() && recording.GetSampleCount() == 0u,
        "recording restart clears previous session");
    CheckNear("recording restart resets maximum", recording.GetMaxima()[0], 0.0);
}

void TestStatisticsActions()
{
    Raven::CPUProfiler& profiler = Raven::CPUProfiler::Get();
    const bool restoreEnabled = profiler.IsEnabled();
    const Raven::StatisticsActionResult disabled =
        Raven::SetCPUProfilerEnabledAction(false);
    Check(disabled.Succeeded == true && disabled.Enabled == false,
        "statistics action disables CPU profiler");
    Check(disabled.Message.empty() == false,
        "statistics disable action message");

    const Raven::StatisticsActionResult enabled =
        Raven::SetCPUProfilerEnabledAction(true);
    Check(enabled.Succeeded == true && enabled.Enabled == true,
        "statistics action enables CPU profiler");
    Check(enabled.Message.empty() == false,
        "statistics enable action message");
    Raven::SetCPUProfilerEnabledAction(restoreEnabled);
}

void TestAnimationDebugSnapshot()
{
    const Raven::AnimationDebugSnapshot noScene =
        Raven::CaptureAnimationDebugSnapshot(nullptr, 3u);
    Check(noScene.SceneAvailable == false, "animation snapshot no scene");
    Check(noScene.Locomotion.RuntimeAvailable == false,
        "animation snapshot no locomotion without scene");
    Check(noScene.Animator.AnimatorAvailable == false,
        "animation snapshot no animator without scene");

    Raven::AnimationDebugSnapshotInput emptySceneInput{};
    emptySceneInput.SceneAvailable = true;
    const Raven::AnimationDebugSnapshot emptyScene =
        Raven::BuildAnimationDebugSnapshot(emptySceneInput);
    Check(emptyScene.SceneAvailable == true &&
        emptyScene.Locomotion.RuntimeAvailable == false &&
        emptyScene.Animator.AnimatorAvailable == false,
        "animation snapshot scene without animation");

    Raven::CharacterLocomotionRuntimeDebugInfo locomotion{};
    locomotion.Active = true;
    locomotion.Mode = Raven::CharacterLocomotionRuntimeMode::MotionMatching;
    locomotion.MotionMatching.HasSelection = true;
    locomotion.MotionMatching.SelectedFrameIndex = 42u;

    std::vector<Raven::MotionTrajectoryPoint> trajectory(1u);
    trajectory[0u].TimeOffset = 0.25f;
    trajectory[0u].Position = Raven::math::Vec3(1.0f, 2.0f, 3.0f);
    std::vector<std::string> boneNames{ "Root", "Hip" };

    Raven::PoseInertializerBoneDebugInfo boneDebug{};
    boneDebug.Bone = 1u;
    boneDebug.InitialTranslationOffset = Raven::math::Vec3(4.0f, 5.0f, 6.0f);

    Raven::AnimatorStateMachineRuntimeDebugInfo animator{};
    animator.Current.HasState = true;
    animator.Current.StateName = "Run";
    animator.Nodes.push_back(Raven::AnimatorStateMachineNodeRuntimeDebugInfo{ "Run" });

    Raven::AnimationDebugSnapshotInput input{};
    input.SceneAvailable = true;
    input.LocomotionRuntimeAvailable = true;
    input.LocomotionMode = Raven::CharacterLocomotionRuntimeMode::MotionMatching;
    input.LocomotionRuntimeDebug = &locomotion;
    input.Trajectory = &trajectory;
    input.BoneNames = &boneNames;
    input.SelectedBoneIndex = 99u;
    input.SelectedBoneDebug = &boneDebug;
    input.AnimatorAvailable = true;
    input.AnimatorRuntimeDebug = &animator;
    const Raven::AnimationDebugSnapshot snapshot =
        Raven::BuildAnimationDebugSnapshot(input);

    Check(snapshot.SceneAvailable == true, "animation snapshot scene");
    Check(snapshot.Locomotion.RuntimeAvailable == true &&
        snapshot.Locomotion.RuntimeDebugAvailable == true,
        "animation snapshot locomotion availability");
    Check(snapshot.Locomotion.RuntimeDebug.MotionMatching.SelectedFrameIndex == 42u,
        "animation snapshot locomotion values");
    Check(snapshot.Locomotion.TrajectoryAvailable == true &&
        snapshot.Locomotion.Trajectory.size() == 1u,
        "animation snapshot trajectory");
    Check(snapshot.Locomotion.SelectedBoneIndex == 1u &&
        snapshot.Locomotion.BoneNames[1u] == "Hip",
        "animation snapshot clamps bone selection");
    Check(snapshot.Locomotion.SelectedBoneDebugAvailable == true &&
        snapshot.Locomotion.SelectedBoneDebug.Bone == 1u,
        "animation snapshot bone diagnostics");
    Check(snapshot.Animator.AnimatorAvailable == true &&
        snapshot.Animator.RuntimeDebugAvailable == true &&
        snapshot.Animator.RuntimeDebug.Current.StateName == "Run",
        "animation snapshot animator values");

    // 入力元が次Frameで更新されても、表示中Snapshotは同一Frameの値を維持します。
    locomotion.MotionMatching.SelectedFrameIndex = 99u;
    trajectory[0u].TimeOffset = 1.0f;
    boneNames[1u] = "Changed";
    animator.Current.StateName = "Idle";
    Check(snapshot.Locomotion.RuntimeDebug.MotionMatching.SelectedFrameIndex == 42u,
        "animation snapshot stable locomotion copy");
    CheckNear("animation snapshot stable trajectory copy",
        snapshot.Locomotion.Trajectory[0u].TimeOffset, 0.25f);
    Check(snapshot.Locomotion.BoneNames[1u] == "Hip",
        "animation snapshot stable bone copy");
    Check(snapshot.Animator.RuntimeDebug.Current.StateName == "Run",
        "animation snapshot stable animator copy");
}

void TestAnimationDebugActions()
{
    const Raven::AnimationDebugActionResult result =
        Raven::SetCharacterLocomotionModeAction(
            Raven::CharacterLocomotionRuntimeMode::MotionMatching);
    Check(result.Status == Raven::AnimationDebugActionStatus::RuntimeUnavailable,
        "animation action reports unavailable runtime");
    Check(result.Message.empty() == false,
        "animation action unavailable runtime message");
}

void TestSceneHierarchySnapshot()
{
    const Raven::EntityHandle root{ 1u, 2u };
    const Raven::EntityHandle child{ 2u, 4u };
    const Raven::EntityHandle cycleA{ 3u, 1u };
    const Raven::EntityHandle cycleB{ 4u, 1u };

    Raven::SceneHierarchySnapshotInput input{};
    input.SceneAvailable = true;
    input.Selected = child;
    input.Nodes =
    {
        { child, root, "Child" },
        { root, Raven::InvalidEntityHandle, "Root" },
        { cycleA, cycleB, "Cycle A" },
        { cycleB, cycleA, "Cycle B" },
        { root, Raven::InvalidEntityHandle, "Duplicate" },
        { Raven::InvalidEntityHandle, Raven::InvalidEntityHandle, "Invalid" }
    };

    const Raven::SceneHierarchySnapshot snapshot =
        Raven::BuildSceneHierarchySnapshot(input);
    Check(snapshot.SceneAvailable == true, "hierarchy snapshot scene state");
    Check(snapshot.Nodes.size() == 4u, "hierarchy snapshot filters invalid handles");
    Check(snapshot.Selected == child, "hierarchy snapshot selection");
    Check(snapshot.Nodes[0u].Parent == root, "hierarchy snapshot parent relation");
    Check(static_cast<bool>(snapshot.Nodes[2u].Parent) == false &&
        static_cast<bool>(snapshot.Nodes[3u].Parent) == false,
        "hierarchy snapshot cycle fallback");

    input.Selected = Raven::EntityHandle{ 99u, 1u };
    const Raven::SceneHierarchySnapshot missingSelection =
        Raven::BuildSceneHierarchySnapshot(input);
    Check(static_cast<bool>(missingSelection.Selected) == false,
        "hierarchy snapshot rejects missing selection");

    Raven::SceneHierarchySnapshotInput noSceneInput{};
    noSceneInput.Nodes = input.Nodes;
    const Raven::SceneHierarchySnapshot noScene =
        Raven::BuildSceneHierarchySnapshot(noSceneInput);
    Check(noScene.SceneAvailable == false && noScene.Nodes.empty() == true,
        "hierarchy snapshot no scene is empty");
}

void TestSceneHierarchyRenameCommand()
{
    Raven::Scene scene;
    Raven::Entity entity = scene.CreateEntity("Before");
    Raven::SetEditorCommandHistoryScene(&scene);

    Check(Raven::ExecuteAndRecordEditorCommand(
        std::make_unique<Raven::RenameEntityCommand>(
            entity, "Before", "After")) == true,
        "hierarchy rename command execute");
    Check(entity.GetComponent<Raven::TagComponent>().Tag == "After",
        "hierarchy rename command applies name");
    Check(Raven::UndoEditorCommand() == true &&
        entity.GetComponent<Raven::TagComponent>().Tag == "Before",
        "hierarchy rename command undo");
    Check(Raven::RedoEditorCommand() == true &&
        entity.GetComponent<Raven::TagComponent>().Tag == "After",
        "hierarchy rename command redo");

    const Raven::EntityIndex oldIndex = entity.GetIndex();
    scene.DestroyEntity(entity);
    Raven::Entity replacement = scene.CreateEntity("Replacement");
    Check(replacement.GetIndex() == oldIndex &&
        replacement.GetGeneration() != entity.GetGeneration(),
        "hierarchy rename replacement generation");
    Check(Raven::UndoEditorCommand() == false &&
        replacement.GetComponent<Raven::TagComponent>().Tag == "Replacement",
        "hierarchy rename rejects recycled entity");

    Raven::SetEditorCommandHistoryScene(nullptr);
}

void TestSceneHierarchyCreateRedoHistoryRemap()
{
    Raven::Scene scene;
    Raven::SetEditorCommandHistoryScene(&scene);

    auto create = std::make_unique<Raven::CreateEntityCommand>(&scene, "Before");
    Raven::CreateEntityCommand* createPtr = create.get();
    Check(Raven::ExecuteAndRecordEditorCommand(std::move(create)) == true,
        "create remap initial execute");
    Raven::Entity created = createPtr->GetCreatedEntity();
    const Raven::EntityHandle original = created.GetHandle();

    Check(Raven::ExecuteAndRecordEditorCommand(
        std::make_unique<Raven::RenameEntityCommand>(created, "Before", "After")) == true,
        "create remap rename execute");
    Check(Raven::UndoEditorCommand() == true, "create remap rename undo");
    Check(Raven::UndoEditorCommand() == true, "create remap create undo");

    Check(Raven::RedoEditorCommand() == true, "create remap create redo");
    Raven::Entity recreated = createPtr->GetCreatedEntity();
    Check(recreated.GetHandle() != original &&
        scene.IsEntityAlive(recreated.GetHandle()) == true,
        "create remap generation changed");
    Check(Raven::RedoEditorCommand() == true &&
        recreated.GetComponent<Raven::TagComponent>().Tag == "After",
        "create remap rename redo");

    Raven::SetEditorCommandHistoryScene(nullptr);
}

void TestSceneHierarchyDeleteHistoryRemap()
{
    Raven::Scene scene;
    Raven::Entity entity = scene.CreateEntity("Before");
    const Raven::EntityHandle original = entity.GetHandle();
    Raven::SetEditorCommandHistoryScene(&scene);
    Check(Raven::ExecuteAndRecordEditorCommand(
        std::make_unique<Raven::RenameEntityCommand>(entity, "Before", "After")) == true,
        "delete remap rename execute");
    Check(Raven::ExecuteAndRecordEditorCommand(
        std::make_unique<Raven::DeleteEntityCommand>(&scene, entity)) == true,
        "delete remap delete execute");
    Check(Raven::UndoEditorCommand() == true,
        "delete remap delete undo");
    Raven::Entity restored;
    for (auto [candidate, tag] : scene.View<Raven::TagComponent>())
    {
        if (tag.Tag == "After") { restored = candidate; }
    }
    Check(static_cast<bool>(restored) == true &&
        restored.GetHandle() != original,
        "delete remap restored entity generation");
    Check(Raven::UndoEditorCommand() == true &&
        restored.GetComponent<Raven::TagComponent>().Tag == "Before",
        "delete remap prior rename undo");
    Check(Raven::RedoEditorCommand() == true &&
        restored.GetComponent<Raven::TagComponent>().Tag == "After",
        "delete remap prior rename redo");
    Raven::SetEditorCommandHistoryScene(nullptr);
}

void TestSceneHierarchyDeleteParentUndo()
{
    Raven::Scene scene;
    Raven::Entity parent = scene.CreateEntity("Parent");
    Raven::Entity child = scene.CreateEntity("Child");
    Raven::Entity grandchild = scene.CreateEntity("Grandchild");
    Check(scene.SetEntityParent(child.GetHandle(), parent.GetHandle()) == true,
        "hierarchy delete parent setup");
    Check(scene.SetEntityParent(grandchild.GetHandle(), child.GetHandle()) == true,
        "hierarchy delete grandchild setup");

    Raven::SetEditorCommandHistoryScene(&scene);
    auto command = std::make_unique<Raven::DeleteEntityCommand>(&scene, parent);
    Check(Raven::ExecuteAndRecordEditorCommand(std::move(command)) == true,
        "hierarchy delete parent execute");
    Check(scene.IsEntityAlive(parent.GetHandle()) == false &&
        scene.GetEntityParent(child.GetHandle()).IsValid() == false,
        "hierarchy delete detaches child");

    Check(Raven::UndoEditorCommand() == true,
        "hierarchy delete parent undo");
    const Raven::EntityHandle restoredParent = scene.GetEntityParent(child.GetHandle());
    Check(scene.IsEntityAlive(restoredParent) == true &&
        restoredParent != parent.GetHandle(),
        "hierarchy undo remaps parent generation");
    Check(scene.GetEntityParent(grandchild.GetHandle()) == child.GetHandle(),
        "hierarchy undo preserves grandchildren");
    Check(Raven::RedoEditorCommand() == true &&
        scene.GetEntityParent(child.GetHandle()).IsValid() == false,
        "hierarchy delete parent redo");
    Check(Raven::UndoEditorCommand() == true &&
        scene.IsEntityAlive(scene.GetEntityParent(child.GetHandle())) == true,
        "hierarchy delete parent second undo");
    Raven::SetEditorCommandHistoryScene(nullptr);
}

void TestSceneHierarchyReparentCommand()
{
    Raven::Scene scene;
    Raven::Entity root = scene.CreateEntity("Root");
    Raven::Entity child = scene.CreateEntity("Child");
    Raven::Entity grandchild = scene.CreateEntity("Grandchild");

    Raven::SetEditorCommandHistoryScene(&scene);
    Check(Raven::ExecuteAndRecordEditorCommand(
        std::make_unique<Raven::ReparentEntityCommand>(
            &scene, child.GetHandle(), root.GetHandle())) == true,
        "hierarchy reparent execute");
    Check(scene.GetEntityParent(child.GetHandle()) == root.GetHandle(),
        "hierarchy reparent parent stored");
    Check(Raven::ExecuteAndRecordEditorCommand(
        std::make_unique<Raven::ReparentEntityCommand>(
            &scene, grandchild.GetHandle(), child.GetHandle())) == true,
        "hierarchy reparent grandchild execute");
    Check(scene.CanSetEntityParent(root.GetHandle(), grandchild.GetHandle()) == false,
        "hierarchy reparent cycle rejected");
    Check(scene.CanSetEntityParent(child.GetHandle(), child.GetHandle()) == false,
        "hierarchy reparent self rejected");

    const Raven::SceneHierarchySnapshot snapshot =
        Raven::CaptureSceneHierarchySnapshot(&scene, child);
    bool found = false;
    for (const auto& node : snapshot.Nodes)
    {
        if (node.Handle == child.GetHandle())
        {
            found = node.Parent == root.GetHandle();
        }
    }
    Check(found == true, "hierarchy reparent snapshot parent");

    Check(Raven::UndoEditorCommand() == true &&
        scene.GetEntityParent(grandchild.GetHandle()).IsValid() == false,
        "hierarchy reparent undo");
    Check(Raven::RedoEditorCommand() == true &&
        scene.GetEntityParent(grandchild.GetHandle()) == child.GetHandle(),
        "hierarchy reparent redo");

    scene.DestroyEntity(child);
    Check(scene.GetEntityParent(grandchild.GetHandle()).IsValid() == false,
        "hierarchy parent deletion detaches child");
    Check(scene.CanSetEntityParent(grandchild.GetHandle(), child.GetHandle()) == false,
        "hierarchy reparent stale generation rejected");
    Raven::SetEditorCommandHistoryScene(nullptr);
}

void MeasureLargeSceneHierarchy()
{
    using Clock = std::chrono::steady_clock;
    const auto milliseconds = [](Clock::time_point start)
    {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    };
    std::cout << "entities,capture_ms,rebuild_ms,draw_ms,select_scroll_ms,collapse_ms,expand_ms,commands,table_visible_reads\n";
    for (const std::size_t count : {1000u, 10000u})
    {
        Raven::Scene scene;
        const auto root = scene.CreateEntity("Root");
        auto selected = root;
        for (std::size_t i = 1; i < count; ++i)
        {
            selected = scene.CreateEntity("Entity");
            Check(scene.SetEntityParent(selected.GetHandle(), root.GetHandle()), "large scene parent");
        }
        Raven::UIContext context;
        Raven::SceneHierarchyRavenPanel panel;
        Check(panel.Attach(context, nullptr), "large scene panel attach");
        auto start = Clock::now();
        const auto snapshot = Raven::CaptureSceneHierarchySnapshot(&scene, selected);
        const double capture = milliseconds(start);
        start = Clock::now();
        panel.Update(snapshot);
        const double rebuild = milliseconds(start);
        Check(panel.GetNodeCount() == count && panel.GetSelectedHandle() == selected.GetHandle(),
            "large scene snapshot reaches hierarchy with selection");
        Raven::UITreeView* tree = nullptr;
        const auto find = [&](const auto& self, Raven::UIElement& node) -> void
        {
            if (auto* candidate = dynamic_cast<Raven::UITreeView*>(&node); candidate != nullptr)
            {
                tree = candidate;
            }
            for (const auto& child : node.GetChildren())
            {
                self(self, *child);
            }
        };
        find(find, context.GetRootElement());
        Check(tree != nullptr, "large scene hierarchy has TreeView");
        auto* rootNode = tree->FindNode(root.GetHandle().Value());
        auto* lastNode = tree->FindNode(selected.GetHandle().Value());
        Check(rootNode != nullptr && lastNode != nullptr && lastNode->Parent == rootNode,
            "large scene hierarchy resolves actual parent handle");
        const auto frame = [&context]()
        {
            context.BeginFrame({800.0f, 600.0f});
            context.EndFrame();
        };
        frame();
        double draw = 0.0;
        constexpr int samples = 30;
        for (int i = 0; i < samples; ++i)
        {
            start = Clock::now();
            frame();
            draw += milliseconds(start);
        }
        const auto commands = context.GetDrawList().GetCommandCount();
        start = Clock::now();
        Check(tree->Select(rootNode) && tree->Select(lastNode), "large scene selection round trip");
        tree->EnsureSelectedVisible();
        const double select = milliseconds(start);
        Check(tree->GetScrollOffset() > 0.0f, "large scene selection scrolls");
        start = Clock::now();
        Check(tree->SetExpanded(rootNode, false), "large scene collapse");
        const double collapse = milliseconds(start);
        Check(tree->GetSelectedNode() == rootNode && tree->GetScrollOffset() == 0.0f,
            "large scene collapse restores visible selection");
        start = Clock::now();
        Check(tree->SetExpanded(rootNode, true), "large scene expand");
        const double expand = milliseconds(start);
        std::size_t reads = 0u;
        Raven::UITable table;
        table.SetSize({240.0f, 96.0f});
        Check(table.AddColumn("Entity", 120.0f), "scene table column");
        Check(table.SetDataSource([&snapshot] { return snapshot.Nodes.size(); },
            [&snapshot, &reads](std::size_t row, std::size_t)
            {
                ++reads;
                return snapshot.Nodes.at(row).DisplayName;
            }), "scene table binds snapshot");
        Check(table.SelectRow(count - 1u), "scene table selects final row");
        table.SetScrollOffset(table.GetMaxScrollOffset());
        Raven::UIDrawList tableDraw;
        table.BuildDrawList(tableDraw);
        const auto range = table.GetVisibleRowRange();
        Check(range.second == count && reads > 0u && reads == range.second - range.first && reads < 10u,
            "scene table reads only visible snapshot rows");
        std::cout << count << ',' << capture << ',' << rebuild << ',' << draw / samples
            << ',' << select << ',' << collapse << ',' << expand << ',' << commands << ',' << reads << '\n';
    }
}

void TestSceneHierarchyRavenPanel()
{
    Raven::UIContext context;
    const std::size_t initialRootChildCount = context.GetRootElement().GetChildren().size();
    Raven::SceneHierarchyRavenPanel panel;

    Check(panel.Attach(context, nullptr) == true, "hierarchy Raven panel attach");
    Check(panel.IsAttached() == true, "hierarchy Raven panel attached state");
    Check(context.GetRootElement().GetChildren().size() == initialRootChildCount + 1u,
        "hierarchy Raven panel root ownership");

    Raven::SceneHierarchySnapshotInput input{};
    input.SceneAvailable = true;
    input.Selected = Raven::EntityHandle{ 2u, 1u };
    input.Nodes =
    {
        { Raven::EntityHandle{ 2u, 1u }, Raven::EntityHandle{ 1u, 1u }, "Child" },
        { Raven::EntityHandle{ 1u, 1u }, Raven::InvalidEntityHandle, "Root" }
    };
    panel.Update(Raven::BuildSceneHierarchySnapshot(input));
    Check(panel.GetNodeCount() == 2u, "hierarchy Raven panel node count");
    Check(panel.GetSelectedHandle() == input.Selected,
        "hierarchy Raven panel shared selection synchronization");

    Raven::UIElement* window = context.GetRootElement().GetChildren().back().get();
    Check(window->GetChildren().size() >= 7u,
        "hierarchy Raven panel editor controls");
    auto* renameInput = dynamic_cast<Raven::UIInputText*>(
        window->GetChildren()[5u].get());
    Check(renameInput != nullptr && renameInput->GetText() == "Child",
        "hierarchy Raven panel rename binding");

    Raven::EntityHandle requestedHandle = Raven::InvalidEntityHandle;
    std::string requestedName;
    panel.SetRenameRequestedHandler(
        [&requestedHandle, &requestedName](Raven::EntityHandle handle, const std::string& name)
        {
            requestedHandle = handle;
            requestedName = name;
            return true;
        });
    Check(context.SetFocus(renameInput) == true,
        "hierarchy Raven panel rename focus");
    Raven::UIKeyEvent selectAll{};
    selectAll.Key = Raven::UIKey::A;
    selectAll.Pressed = true;
    selectAll.Control = true;
    Check(context.RouteKeyEvent(selectAll) == true,
        "hierarchy Raven panel rename select all");
    for (const char character : std::string("Renamed"))
    {
        Check(context.RouteCharacterEvent(
            static_cast<std::uint32_t>(character)) == true,
            "hierarchy Raven panel rename character");
    }
    Raven::UIKeyEvent submit{};
    submit.Key = Raven::UIKey::Enter;
    submit.Pressed = true;
    Check(context.RouteKeyEvent(submit) == true &&
        requestedHandle == input.Selected && requestedName == "Renamed",
        "hierarchy Raven panel rename submit");

    input.Nodes[0u].DisplayName = "Renamed Child";
    panel.Update(Raven::BuildSceneHierarchySnapshot(input));
    Check(panel.GetSelectedHandle() == input.Selected,
        "hierarchy Raven panel keeps selection after rebuild");

    panel.SetVisible(false);
    Check(panel.IsVisible() == false, "hierarchy Raven panel hidden state");
    panel.SetVisible(true);
    Check(panel.IsVisible() == true, "hierarchy Raven panel visible state");

    panel.Update(Raven::SceneHierarchySnapshot{});
    Check(panel.GetNodeCount() == 0u &&
        static_cast<bool>(panel.GetSelectedHandle()) == false,
        "hierarchy Raven panel clears stale selection without scene");

    panel.Detach();
    Check(panel.IsAttached() == false, "hierarchy Raven panel detached state");
    Check(context.GetRootElement().GetChildren().size() == initialRootChildCount,
        "hierarchy Raven panel releases root ownership");
}

void TestDiagnosticDictionaryFontCoverage()
{
    std::ifstream file("C:/Windows/Fonts/meiryo.ttc", std::ios::binary);
    if (file.is_open() == false)
    {
        std::cout << "[SKIP] Diagnostics Japanese glyph coverage: meiryo.ttc unavailable\n";
        return;
    }
    const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    stbtt_fontinfo info{};
    const auto offset = stbtt_GetFontOffsetForIndex(bytes.data(), 0);
    Check(offset >= 0 && stbtt_InitFont(&info, bytes.data(), offset) != 0, "diagnostics Japanese font valid");
    for (const auto& definition : Raven::Diagnostics::GetMessageDefinitions())
    {
        std::size_t cursor = 0; std::uint32_t codepoint = 0;
        while (Raven::UIUtf8::DecodeNext(definition.Japanese, cursor, codepoint))
        {
            Check(stbtt_FindGlyphIndex(&info, static_cast<int>(codepoint)) != 0, "diagnostics dictionary glyph available");
        }
    }
}

void TestDiagnosticsRavenPanel()
{
    Raven::UIContext context;
    const auto roots = context.GetRootElement().GetChildren().size();
    auto store = std::make_shared<Raven::Diagnostics::DiagnosticEventStore>();
    Raven::Diagnostics::DiagnosticEvent event;
    event.Id = 1; event.ThreadId = 77; event.Payload = std::string("RHI test message");
    store->Append(event);
    Raven::DiagnosticsRavenPanel panel;
    Check(panel.Attach(context, nullptr, store), "diagnostics attach");
    Check(panel.GetModel().GetRows().size() == 1, "diagnostics snapshot ownership");
    Raven::UITable* table = nullptr;
    Raven::UIInputText* search = nullptr;
    std::function<void(Raven::UIElement&)> visit = [&](Raven::UIElement& element)
    {
        if (auto* candidate = dynamic_cast<Raven::UITable*>(&element); candidate != nullptr) { table = candidate; }
        if (search == nullptr) { search = dynamic_cast<Raven::UIInputText*>(&element); }
        for (const auto& child : element.GetChildren()) { visit(*child); }
    };
    visit(*panel.GetRootElement());
    Check(table != nullptr && search != nullptr, "diagnostics filter and table widgets");
    table->SelectRow(0);
    Check(panel.GetModel().GetSelectedEvent() != nullptr, "diagnostics table detail binding");
    Check(context.SetFocus(search), "diagnostics search focus");
    context.RouteCharacterEvent('z');
    Check(panel.GetModel().GetRows().empty() && panel.GetModel().GetSelectedEvent() != nullptr,
        "diagnostics search hides row without changing event identity");
    Raven::UIDrawList list;
    panel.GetRootElement()->BuildDrawList(list);
    Check(list.GetCommands().empty() == false, "diagnostics CPU draw commands");
    Raven::Diagnostics::DiagnosticMetric metric;
    metric.SetName("Counter"); metric.Value = 7;
    event.Payload = metric; store->Append(event);
    metric.Kind = Raven::Diagnostics::DiagnosticMetricKind::TraceBegin; metric.ScopeId = 1; metric.Value = 0;
    event.Payload = metric; event.TimestampNanoseconds = 10; store->Append(event);
    metric.Kind = Raven::Diagnostics::DiagnosticMetricKind::TraceEnd;
    event.Payload = metric; event.TimestampNanoseconds = 20; event.Sequence = 1; store->Append(event);
    panel.Update(1.0f);
    // 既定Storeを満たし、CPU側のGraph/Timelineが可視上限以上のGeometryを生成しないことを確認します。
    metric.Kind = Raven::Diagnostics::DiagnosticMetricKind::Counter; metric.ScopeId = 0;
    for (std::uint64_t i = 0; i < 2048; ++i)
    {
        metric.Value = static_cast<double>(i); event.Payload = metric;
        event.TimestampNanoseconds = i; store->Append(event);
    }
    metric.Value = 0;
    for (std::uint64_t i = 0; i < 3072; ++i)
    {
        metric.ScopeId = i + 2; metric.Kind = Raven::Diagnostics::DiagnosticMetricKind::TraceBegin;
        event.ThreadId = i % 40 + 1; event.TimestampNanoseconds = i * 10; event.Sequence = i * 2 + 2;
        event.Payload = metric; store->Append(event);
        metric.Kind = Raven::Diagnostics::DiagnosticMetricKind::TraceEnd;
        event.TimestampNanoseconds += 5; ++event.Sequence; event.Payload = metric; store->Append(event);
    }
    const auto drawBegin = std::chrono::steady_clock::now();
    panel.Update(1.0f);
    Check(panel.GetModel().GetSnapshot()->Events.size() == 8192, "diagnostics production history cap");
    std::size_t charts = 0;
    std::function<void(Raven::UIElement&)> drawCharts = [&](Raven::UIElement& element)
    {
        if (element.GetName() == "DiagnosticsCounterGraph" || element.GetName() == "DiagnosticsTraceTimeline")
        {
            Raven::UIDrawList chart;
            element.BuildDrawList(chart);
            Check(chart.GetCommands().size() >= 2 && chart.GetCommands().size() <= 2049,
                "diagnostics chart emits bounded geometry for actual measurements");
            ++charts;
        }
        for (const auto& child : element.GetChildren()) { drawCharts(*child); }
    };
    drawCharts(*panel.GetRootElement());
    Check(charts == 2, "diagnostics counter and CPU timeline rendered");
    std::cout << "diagnostics_ui_snapshot_model_charts_ms=" <<
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - drawBegin).count() << '\n';
    auto localized = Raven::Diagnostics::Messages::MakePhysicsGravityUpdated(0, -9.5, 0);
    event.Id = Raven::Diagnostics::Messages::PhysicsGravityUpdated; event.Payload = localized;
    store->Append(event); panel.Update(1.0f);
    Raven::UIComboBox* language = nullptr;
    std::function<void(Raven::UIElement&)> findLanguage = [&](Raven::UIElement& element)
    {
        if (element.GetName() == "DiagnosticsLanguage") { language = dynamic_cast<Raven::UIComboBox*>(&element); }
        for (const auto& child : element.GetChildren()) { findLanguage(*child); }
    };
    findLanguage(*panel.GetRootElement());
    Check(language != nullptr && language->SetSelectedIndex(1), "diagnostics Japanese UI selection");
    Check(panel.GetModel().GetFilter().Language == Raven::Diagnostics::DiagnosticLanguage::Japanese,
        "diagnostics language selection updates model");
    const auto& savedMessage = panel.GetModel().GetSnapshot()->Events.back().Event;
    Check(std::get<Raven::Diagnostics::DiagnosticMessage>(savedMessage.Payload) == localized &&
        Raven::DiagnosticsViewModel::EventText(savedMessage, panel.GetModel().GetFilter().Language).find("物理") == 0,
        "diagnostics UI translation preserves original event");

    panel.Detach();
    Check(panel.IsAttached() == false && context.GetRootElement().GetChildren().size() == roots,
        "diagnostics detaches callbacks before model destruction");
    store->Append(event);
    Check(store->TrySnapshot(0)->Events.size() == 8192, "collector store outlives panel");
}

void TestAnimationDebugRavenPanel()
{
    Raven::UIContext context;
    const std::size_t initialRootChildCount = context.GetRootElement().GetChildren().size();
    Raven::AnimationDebugRavenPanel panel;

    Check(panel.Attach(context, nullptr) == true, "animation Raven panel attach");
    Check(panel.IsAttached() == true, "animation Raven panel attached state");
    Check(context.GetRootElement().GetChildren().size() == initialRootChildCount + 1u,
        "animation Raven panel root ownership");

    Raven::AnimationDebugSnapshot noScene{};
    panel.Update(noScene);
    Check(panel.GetDisplayRowCount() == 1u, "animation Raven panel no scene row");

    Raven::AnimationDebugSnapshot snapshot{};
    snapshot.SceneAvailable = true;
    snapshot.Locomotion.RuntimeAvailable = true;
    snapshot.Locomotion.Mode = Raven::CharacterLocomotionRuntimeMode::MotionMatching;
    snapshot.Locomotion.RuntimeDebugAvailable = true;
    snapshot.Locomotion.RuntimeDebug.Active = true;
    snapshot.Locomotion.RuntimeDebug.MotionMatching.HasSelection = true;
    snapshot.Locomotion.RuntimeDebug.MotionMatching.SelectedFrameIndex = 12u;
    snapshot.Locomotion.BoneNames = { "Root", "Hip" };
    snapshot.Locomotion.SelectedBoneIndex = 1u;
    snapshot.Animator.AnimatorAvailable = true;
    snapshot.Animator.RuntimeDebugAvailable = true;
    snapshot.Animator.RuntimeDebug.Current.HasState = true;
    snapshot.Animator.RuntimeDebug.Current.StateName = "Run";
    snapshot.Animator.RuntimeDebug.Nodes.push_back(
        Raven::AnimatorStateMachineNodeRuntimeDebugInfo{ "Run" });
    panel.Update(snapshot);
    Check(panel.GetDisplayRowCount() > 8u, "animation Raven panel diagnostic rows");
    Check(panel.GetSelectedBoneIndex() == 1u, "animation Raven panel selected bone");

    panel.SetVisible(false);
    Check(panel.IsVisible() == false, "animation Raven panel hidden state");
    panel.SetVisible(true);
    Check(panel.IsVisible() == true, "animation Raven panel visible state");

    panel.Detach();
    Check(panel.IsAttached() == false, "animation Raven panel detached state");
    Check(context.GetRootElement().GetChildren().size() == initialRootChildCount,
        "animation Raven panel releases root ownership");
}

void TestStatisticsRavenPanel()
{
    Raven::UIContext context;
    const std::size_t initialRootChildCount = context.GetRootElement().GetChildren().size();
    Raven::StatisticsRavenPanel panel;

    Check(panel.Attach(context, nullptr) == true, "statistics Raven panel attach");
    Check(panel.IsAttached() == true, "statistics Raven panel attached state");
    Check(context.GetRootElement().GetChildren().size() == initialRootChildCount + 1u,
        "statistics Raven panel root ownership");

    Raven::CPUProfileFrame profile{};
    profile.FrameIndex = 1u;
    profile.Results.push_back(Raven::CPUProfileResult{ "Physics", 2.0, {}, 0u });
    profile.Results.push_back(Raven::CPUProfileResult{ "Render", 4.0, {}, 0u });
    profile.Counters.push_back(Raven::CPUProfileCounter{ "Draw Calls", 12.0 });

    Raven::StatisticsSnapshotInput input{};
    input.CPUProfilerEnabled = true;
    input.CPUProfile = &profile;
    panel.Update(Raven::BuildStatisticsSnapshot(input));
    Check(panel.GetProfileRowCount() == 2u, "statistics Raven panel profile rows");
    Check(panel.GetCounterRowCount() == 1u, "statistics Raven panel counter rows");
    Check(panel.GetRawProfileRowCount() == 2u,
        "statistics Raven panel raw profile rows");

    panel.SetVisible(false);
    Check(panel.IsVisible() == false, "statistics Raven panel hidden state");
    panel.SetVisible(true);
    Check(panel.IsVisible() == true, "statistics Raven panel visible state");

    panel.Detach();
    Check(panel.IsAttached() == false, "statistics Raven panel detached state");
    Check(context.GetRootElement().GetChildren().size() == initialRootChildCount,
        "statistics Raven panel releases root ownership");
}


Raven::UILabel* FindStatisticsLabel(Raven::UIElement& root, const std::string& text)
{
    auto* label = dynamic_cast<Raven::UILabel*>(&root);
    if (label != nullptr && label->GetText() == text)
    {
        return label;
    }
    for (const auto& child : root.GetChildren())
    {
        auto* found = FindStatisticsLabel(*child, text);
        if (found != nullptr)
        {
            return found;
        }
    }
    return nullptr;
}

// Widgetから実際のKeyboard Actionを通し、Panelが記録状態を所有する契約を検証します。
// GPU/FontとOS Windowは使わないため、Windows CIのCPUテストでも実行できます。
void TestStatisticsRecordingPanelLifecycle()
{
    namespace fs = std::filesystem;
    Raven::UIContext context;
    Raven::UIContext auxiliaryContext;
    Raven::StatisticsRavenPanel panel;
    Check(panel.Attach(context, nullptr), "recording panel attaches");
    auto* root = panel.GetRootElement();
    if (root == nullptr)
    {
        return;
    }
    const auto activate = [&](Raven::UIContext& owner, const char* caption)
    {
        auto* label = FindStatisticsLabel(*root, caption);
        auto* button = label != nullptr ? dynamic_cast<Raven::UIButton*>(label->GetParent()) : nullptr;
        Check(button != nullptr, "recording button exists");
        if (button != nullptr)
        {
            Check(owner.SetFocus(button), "recording button receives focus");
            Raven::UIKeyEvent event{};
            event.Key = Raven::UIKey::Enter;
            event.Pressed = true;
            Check(owner.RouteKeyEvent(event), "recording button handles Enter");
        }
    };

    // Saveボタンは作業ディレクトリへ出力するため、他の記録と混ざらない一時領域を使います。
    const fs::path directory = fs::temp_directory_path() / ("raven-panel-recording-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(directory);
    struct WorkingDirectoryGuard
    {
        fs::path Original;
        ~WorkingDirectoryGuard() { fs::current_path(Original); }
    } guard{ fs::current_path() };
    fs::current_path(directory);

    activate(context, "Start / Restart");
    Check(panel.IsRecording(), "recording button starts session");
    Raven::StatisticsSnapshot snapshot{};
    snapshot.UI.Available = true;
    snapshot.UI.FrameIndex = 1u;
    snapshot.UI.BuildMilliseconds = 2.0;
    panel.Update(snapshot);
    Check(FindStatisticsLabel(*root, "Recording / Samples: 1") != nullptr,
        "recording panel displays sample count");
    activate(context, "Save CSV");
    Check(fs::is_empty(directory), "recording save button rejects active session");

    panel.SetVisible(false);
    snapshot.UI.FrameIndex = 2u;
    snapshot.UI.BuildMilliseconds = 4.0;
    panel.Update(snapshot);
    Check(panel.IsRecording(), "hidden panel keeps recording");
    Check(FindStatisticsLabel(*root, "Recording / Samples: 2") != nullptr,
        "hidden panel accepts new frame");
    panel.SetVisible(true);

    // Dock切り離しと同じ所有権移動。PanelはUIContext参照から記録を取得しません。
    auto detached = root->GetParent()->DetachChild(root);
    auxiliaryContext.GetRootElement().AddChild(std::move(detached));
    snapshot.UI.FrameIndex = 3u;
    snapshot.UI.BuildMilliseconds = 6.0;
    panel.Update(snapshot);
    Check(FindStatisticsLabel(*root, "Recording / Samples: 3") != nullptr,
        "recording survives transfer to auxiliary context");
    activate(auxiliaryContext, "Stop");
    Check(panel.IsRecording() == false, "recording button stops session");
    snapshot.UI.FrameIndex = 4u;
    panel.Update(snapshot);
    Check(FindStatisticsLabel(*root, "Stopped / Samples: 3") != nullptr,
        "stopped panel retains completed session");
    activate(auxiliaryContext, "Save CSV");
    std::size_t fileCount = 0u;
    for (const auto& entry : fs::directory_iterator(directory))
    {
        ++fileCount;
        Check(entry.path().extension() == ".csv", "recording button writes CSV file");
        std::ifstream stream(entry.path());
        const std::string csv((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        Check(csv.find("main_window_ui,build_ms,3,4,6") != std::string::npos,
            "recording button saves retained session aggregates");
    }
    Check(fileCount == 1u, "recording button saves exactly one file");

    detached = root->GetParent()->DetachChild(root);
    context.GetRootElement().AddChild(std::move(detached));
    activate(context, "Start / Restart");
    snapshot.UI.FrameIndex = 5u;
    panel.Update(snapshot);
    Check(FindStatisticsLabel(*root, "Recording / Samples: 1") != nullptr,
        "recording restart resets panel sample count after return");
    panel.Detach();
    Check(panel.IsRecording() == false, "recording detach resets session");
    Check(panel.Attach(context, nullptr), "recording panel reattaches");
    Check(panel.IsRecording() == false, "recording reattach starts stopped");
    panel.Detach();
    fs::current_path(guard.Original);
    fs::remove_all(directory);
}



// UTF-8のCursor/SelectionとUndo/Redoを描画・GPUなしで検証します。




// Editor既定配置とPrimary / Backup / Defaultの復旧順を検証します。
void TestEditorDockLayoutPolicy()
{
    namespace fs = std::filesystem;
    const Raven::UIDockSpaceSnapshot defaults = Raven::CreateDefaultEditorDockLayout();
    Check(Raven::kUIDockSnapshotVersion == 1u, "editor dock snapshot version");
    Check(defaults.Structure.size() == 7u && defaults.Tabs.size() == 7u &&
        defaults.Selections.size() == 4u, "editor dock default shape");
    Check(std::all_of(defaults.Tabs.begin(), defaults.Tabs.end(),
        [](const Raven::UIDockTabRecord& record)
        {
            return record.Tab.Closable == false;
        }), "editor dock panels use view menu visibility");

    Raven::UIDockSpace restored;
    int created = 0;
    const auto factory = [&created](std::uint64_t, const Raven::UITabItem&)
        -> Raven::Scope<Raven::UIElement>
    {
        ++created;
        return std::make_unique<Raven::UIElement>();
    };
    Check(restored.RestoreSnapshot(defaults, factory), "editor dock default restores");
    Check(created == 7, "editor dock creates every panel");

    // CI/Sandboxでも原子的renameが許可されるWorkspace配下に一時Directoryを作ります。
    const fs::path directory = fs::current_path() /
        ("RavenEditorDockPolicyTest_" + std::to_string(
            static_cast<std::uint64_t>(std::chrono::steady_clock::now()
                .time_since_epoch().count())));
    Check(fs::create_directory(directory), "editor dock policy directory");
    const fs::path path = directory / std::string(Raven::kEditorDockLayoutFileName);

    Raven::UIDockSpaceSnapshot loaded;
    Raven::EditorDockLayoutLoadResult result =
        Raven::LoadEditorDockLayoutOrDefault(path.string(), loaded);
    Check(result.Source == Raven::EditorDockLayoutSource::DefaultFirstRun &&
        loaded.Tabs.size() == defaults.Tabs.size(), "editor dock first run default");

    std::string error;
    const bool savedDefault = Raven::SaveDockSnapshot(path.string(), defaults, &error);
    if (savedDefault == false)
    {
        std::cerr << "editor dock save diagnostic: " << error << '\n';
    }
    Check(savedDefault, "editor dock save default");
    result = Raven::LoadEditorDockLayoutOrDefault(path.string(), loaded);
    Check(result.Source == Raven::EditorDockLayoutSource::SavedSnapshot,
        "editor dock saved snapshot preferred");

    Raven::UIDockSpaceSnapshot changed = defaults;
    for (auto& selection : changed.Selections)
    {
        if (selection.second == static_cast<std::uint64_t>(Raven::EditorDockTabId::SceneView))
        {
            selection.second = static_cast<std::uint64_t>(Raven::EditorDockTabId::GameView);
        }
    }
    Check(Raven::SaveDockSnapshot(path.string(), changed, &error),
        "editor dock save changed layout");
    {
        std::ofstream corrupt(path, std::ios::binary | std::ios::trunc);
        corrupt << "{";
    }
    result = Raven::LoadEditorDockLayoutOrDefault(path.string(), loaded);
    Check(result.Source == Raven::EditorDockLayoutSource::BackupSnapshot &&
        result.Diagnostic.empty() == false, "editor dock corrupt primary uses backup");
    Check(loaded.Selections == defaults.Selections,
        "editor dock backup preserves previous valid layout");

    {
        std::ofstream corrupt(path.string() + ".bak", std::ios::binary | std::ios::trunc);
        corrupt << "{";
    }
    result = Raven::LoadEditorDockLayoutOrDefault(path.string(), loaded);
    Check(result.Source == Raven::EditorDockLayoutSource::DefaultRecovery &&
        loaded.Selections == defaults.Selections,
        "editor dock corrupt snapshots use default");
    fs::remove_all(directory);
}

void TestEditorDetachedLayoutSave()
{
    auto initial = Raven::CreateDefaultEditorDockLayout();
    const auto id = [](Raven::EditorDockTabId tab) { return static_cast<std::uint64_t>(tab); };
    const auto scene = id(Raven::EditorDockTabId::SceneView);
    const auto game = id(Raven::EditorDockTabId::GameView);
    const auto inspector = id(Raven::EditorDockTabId::Inspector);
    const auto animation = id(Raven::EditorDockTabId::AnimationDebug);
    // 非表示Panelは保存対象から外れている状態を再現します。統合で再表示しません。
    initial.Tabs.erase(std::remove_if(initial.Tabs.begin(), initial.Tabs.end(),
        [animation](const auto& record) { return record.Tab.Id == animation; }), initial.Tabs.end());
    for (auto& selection : initial.Selections)
    {
        if (selection.second == scene)
        {
            selection.second = game;
        }
    }
    Raven::UIContext source;
    auto dock = std::make_unique<Raven::UIDockSpace>();
    auto* dockPtr = dock.get();
    Check(dock->RestoreSnapshot(initial, [](std::uint64_t, const Raven::UITabItem&)
        { return std::make_unique<Raven::UIElement>(); }), "detached save restores fixture");
    source.AddRootChild(std::move(dock));
    std::vector<Raven::UIDockTabRestoreRecord> detached;
    std::vector<Raven::Scope<Raven::UIElement>> contents;
    for (const auto tab : { scene, game, inspector })
    {
        const auto record = std::find_if(initial.Tabs.begin(), initial.Tabs.end(),
            [tab](const auto& value) { return value.Tab.Id == tab; });
        auto* view = dockPtr->GetTabView(record->LeafId);
        const auto& items = view->GetModel().GetTabs();
        const auto at = std::find_if(items.begin(), items.end(),
            [tab](const auto& value) { return value.Id == tab; });
        Raven::UIDockTabRestoreRecord state;
        state.Record = *record;
        state.TabIndex = static_cast<std::size_t>(at - items.begin());
        state.SelectedTabId = view->GetModel().GetSelectedTabId();
        state.DetachOrder = detached.size() + 1u;
        Raven::UITabItem metadata;
        auto content = dockPtr->ExtractTabForWindow(record->LeafId, tab, metadata);
        Check(content != nullptr, "detached save extracts actual content");
        contents.push_back(std::move(content));
        detached.push_back(state);
    }
    const auto current = dockPtr->SaveSnapshot();
    std::string before;
    std::string error;
    Check(Raven::SerializeDockSnapshot(current, before, &error), "detached live snapshot validates");
    Raven::UIDockSpaceSnapshot saved;
    // Registryのunordered_map反復順には依存せず、抽出順から元順序を復元します。
    std::swap(detached[0], detached[2]);
    Check(Raven::BuildEditorDockLayoutForSave(current, detached, saved, &error), "build detached save");
    std::string expected;
    std::string actual;
    Raven::SerializeDockSnapshot(initial, expected);
    Raven::SerializeDockSnapshot(saved, actual);
    Check(actual == expected, "same-pane order/selection and other panes restored without hidden tab");
    Raven::SerializeDockSnapshot(dockPtr->SaveSnapshot(), actual);
    Check(actual == before && contents.size() == 3u, "save does not mutate live dock or transfer ownership");
    for (const auto& content : contents)
    {
        Check(content->GetContext() == nullptr && content->GetParent() == nullptr,
            "save leaves detached ownership unchanged");
    }
    // JSON/Fileを経由し、再起動相当のContent Factoryで欠落・重複なく復元します。
    namespace fs = std::filesystem;
    const auto directory = fs::temp_directory_path() / ("RavenDetachedSave_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Check(fs::create_directory(directory), "detached save test directory");
    const auto path = directory / "layout.json";
    Check(Raven::SaveDockSnapshot(path.string(), saved, &error), "write detached layout");
    Raven::UIDockSpaceSnapshot loaded;
    Check(Raven::LoadEditorDockLayoutOrDefault(path.string(), loaded).Source ==
        Raven::EditorDockLayoutSource::SavedSnapshot, "restart reads saved layout without fallback");
    Raven::UIDockSpace restarted;
    std::vector<std::uint64_t> created;
    Check(restarted.RestoreSnapshot(loaded, [&](std::uint64_t, const Raven::UITabItem& tab)
    {
        created.push_back(tab.Id);
        return std::make_unique<Raven::UIElement>();
    }), "restart reconstructs all visible content");
    Check(created.size() == initial.Tabs.size() && std::count(created.begin(), created.end(), inspector) == 1 &&
        std::count(created.begin(), created.end(), animation) == 0, "restart tab identities are exact");
    auto duplicate = detached;
    duplicate.push_back(detached.front());
    Check(Raven::BuildEditorDockLayoutForSave(saved, duplicate, loaded, &error), "already restored/duplicate tabs ignored");
    Raven::SerializeDockSnapshot(loaded, actual);
    Check(actual == expected, "duplicate records do not change live selection or order");
    auto partial = current;
    // 現在選択されたTabは、古い切り離し情報より優先します。
    partial.Tabs.push_back({ 5u, { game, "Game View", false } });
    for (auto& selection : partial.Selections)
    {
        if (selection.first == 5u)
        {
            selection.second = game;
        }
    }
    Check(Raven::BuildEditorDockLayoutForSave(partial, detached, loaded, &error), "merge into occupied pane");
    const auto selected = std::find_if(loaded.Selections.begin(), loaded.Selections.end(),
        [](const auto& value) { return value.first == 5u; });
    Check(selected->second == game, "live selection takes precedence");
    Raven::UIDockSpaceSnapshot missing;
    missing.Structure = { { 900u, Raven::UIDockNodeKind::Tabs, Raven::UIDockSplitAxis::Horizontal, 0.5f, 0u } };
    missing.Tabs = { { 900u, { id(Raven::EditorDockTabId::SceneHierarchy), "Hierarchy", false } } };
    missing.Selections = { { 900u, id(Raven::EditorDockTabId::SceneHierarchy) } };
    const auto inspectorRecord = std::find_if(detached.begin(), detached.end(),
        [inspector](const auto& value) { return value.Record.Tab.Id == inspector; });
    Check(Raven::BuildEditorDockLayoutForSave(missing, { *inspectorRecord }, loaded, &error), "missing pane fallback");
    Check(loaded.Tabs.size() == 2u && loaded.Tabs[0].LeafId == 900u && loaded.Tabs[1].LeafId == 900u &&
        loaded.Selections == missing.Selections, "missing pane uses first live leaf and preserves selection");
    auto moved = *inspectorRecord;
    moved.Record.LeafId = 999u;
    Check(Raven::BuildEditorDockLayoutForSave(current, { moved }, loaded, &error), "prefer existing default pane fallback");
    const auto returned = std::find_if(loaded.Tabs.begin(), loaded.Tabs.end(),
        [inspector](const auto& value) { return value.Tab.Id == inspector; });
    Check(returned != loaded.Tabs.end() && returned->LeafId == 7u, "default Inspector pane selected");
    auto invalid = detached;
    invalid.front().Record.Tab.Id = 999999u;
    loaded = saved;
    Check(Raven::BuildEditorDockLayoutForSave(current, invalid, loaded, &error) == false && error.empty() == false,
        "invalid detached metadata rejected");
    Raven::SerializeDockSnapshot(loaded, actual);
    Check(actual == expected, "failed merge leaves output intact");
    auto bad = current;
    bad.Selections.clear();
    Check(Raven::BuildEditorDockLayoutForSave(bad, detached, loaded, &error) == false, "invalid live layout rejected");
    Raven::SerializeDockSnapshot(loaded, actual);
    Check(actual == expected, "invalid live layout leaves output intact");
    bad = initial;
    auto duplicateId = bad.Tabs.front();
    duplicateId.LeafId = 7u;
    bad.Tabs.push_back(duplicateId);
    Check(Raven::BuildEditorDockLayoutForSave(bad, detached, loaded, &error) == false,
        "duplicate live Tab ID across panes rejected");
    fs::remove(path);
    fs::remove(directory);
}

// 保存失敗で旧版を壊さず、退避中のクラッシュを想定したBackup読み込みを確認します。
void TestDockSnapshotFileRecovery()
{
    namespace fs = std::filesystem;
    const fs::path directory = fs::temp_directory_path() /
        ("RavenDockSnapshotTest_" + std::to_string(
            static_cast<std::uint64_t>(std::chrono::steady_clock::now()
                .time_since_epoch().count())));
    Check(fs::create_directory(directory), "dock file test directory");
    const fs::path path = directory / "layout.json";
    const fs::path backup = directory / "layout.json.bak";
    Raven::UIDockSpace dock;
    const std::uint64_t leaf = dock.GetLayout().GetRoot()->GetId();
    Check(dock.CreateTabView(leaf) != nullptr, "dock file test view");
    Check(dock.AddTab(leaf, 901u, "Before",
        std::make_unique<Raven::UIElement>()), "dock file first tab");
    const Raven::UIDockSpaceSnapshot before = dock.SaveSnapshot();
    std::string error;
    const bool savedBefore = Raven::SaveDockSnapshot(path.string(), before, &error);
    if (savedBefore == false)
    {
        std::cerr << "dock file first save diagnostic: " << error << '\n';
    }
    Check(savedBefore, "dock file first save");
    Check(dock.AddTab(leaf, 902u, "After",
        std::make_unique<Raven::UIElement>()), "dock file second tab");
    const Raven::UIDockSpaceSnapshot after = dock.SaveSnapshot();
    Check(Raven::SaveDockSnapshot(path.string(), after, &error),
        "dock file replacement save");
    Raven::UIDockSpaceSnapshot loaded;
    Check(Raven::LoadDockSnapshot(path.string(), loaded, &error) &&
        loaded.Tabs.size() == 2u, "dock file newest snapshot");
    Check(Raven::LoadDockSnapshot(backup.string(), loaded, &error) &&
        loaded.Tabs.size() == 1u, "dock file previous snapshot retained");
    fs::remove(path);
    Check(Raven::LoadDockSnapshot(path.string(), loaded, &error) &&
        loaded.Tabs.size() == 1u, "dock file missing primary fallback");
    Check(Raven::SaveDockSnapshot(path.string(), after, &error),
        "dock file recovery save");
    {
        std::ofstream corrupt(path, std::ios::binary | std::ios::trunc);
        corrupt << "{";
    }
    const auto originalCount = loaded.Tabs.size();
    Check(Raven::LoadDockSnapshot(path.string(), loaded, &error) == false,
        "dock file corrupted primary rejected");
    Check(loaded.Tabs.size() == originalCount,
        "dock file corrupted primary leaves output unchanged");
    Check(Raven::SaveDockSnapshot((directory / "missing" / "layout.json").string(),
        after, &error) == false, "dock file write failure");
    fs::remove_all(directory);
}

// Factory失敗時は復元先の既存Split比率とIDを変更しません。
void TestDockRestoreFailurePreservesStructure()
{
    Raven::UIDockSpace source;
    const std::uint64_t leaf = source.GetLayout().GetRoot()->GetId();
    Check(source.CreateTabView(leaf) != nullptr, "dock rollback source view");
    Check(source.AddTab(leaf, 702u, "Scene",
        std::make_unique<Raven::UIElement>()), "dock rollback source tab");
    const Raven::UIDockSpaceSnapshot saved = source.SaveSnapshot();

    Raven::UIDockSpace target;
    Raven::UIDockNode* newLeaf = target.Split(
        target.GetLayout().GetRoot()->GetId(),
        Raven::UIDockSplitAxis::Vertical, 0.37f);
    Check(newLeaf != nullptr, "dock rollback initial split");
    const auto before = target.GetLayout().SaveStructure();
    const auto failFactory = [](std::uint64_t, const Raven::UITabItem&)
        -> Raven::Scope<Raven::UIElement>
    {
        return nullptr;
    };
    Check(target.RestoreSnapshot(saved, failFactory) == false,
        "dock rollback factory rejected");
    const auto after = target.GetLayout().SaveStructure();
    Check(after.size() == before.size(), "dock rollback node count");
    for (std::size_t i = 0u; i < before.size(); ++i)
    {
        Check(after[i].Id == before[i].Id &&
            after[i].Ratio == before[i].Ratio &&
            after[i].Depth == before[i].Depth,
            "dock rollback structure unchanged");
    }
    Check(target.GetSplitter(before[0u].Id) != nullptr,
        "dock rollback existing splitter preserved");
}

void TestDockSnapshotJson()
{
    Raven::UIDockSpace dock;
    const std::uint64_t first = dock.GetLayout().GetRoot()->GetId();
    Raven::UIDockNode* second = dock.Split(first, Raven::UIDockSplitAxis::Vertical, 0.3f);
    if (second == nullptr)
    {
        Check(false, "dock json split");
        return;
    }
    Check(dock.CreateTabView(first) != nullptr, "dock json first view");
    Check(dock.CreateTabView(second->GetId()) != nullptr, "dock json second view");
    const std::uint64_t largeId = UINT64_MAX - 10u;
    Check(dock.AddTab(first, largeId, "Scene 日本語",
        std::make_unique<Raven::UIElement>(), false), "dock json large id");
    const Raven::UIDockSpaceSnapshot original = dock.SaveSnapshot();
    std::string json;
    std::string error;
    Check(Raven::SerializeDockSnapshot(original, json, &error), "dock json serialize");
    Raven::UIDockSpaceSnapshot decoded;
    Check(Raven::DeserializeDockSnapshot(json, decoded, &error), "dock json parse");
    Check(decoded.Tabs.size() == 1u && decoded.Tabs[0u].Tab.Id == largeId &&
        decoded.Tabs[0u].Tab.Title == "Scene 日本語" &&
        decoded.Tabs[0u].Tab.Closable == false, "dock json exact tab data");
    Raven::UIDockSpace restored;
    const auto factory = [](std::uint64_t, const Raven::UITabItem&)
        -> Raven::Scope<Raven::UIElement>
    {
        return std::make_unique<Raven::UIElement>();
    };
    Check(restored.RestoreSnapshot(decoded, factory), "dock json restore");
    Check(restored.GetTabView(first)->GetTabContent(largeId) != nullptr,
        "dock json content factory");
    const auto before = decoded;
    Check(Raven::DeserializeDockSnapshot("{", decoded, &error) == false,
        "dock json malformed rejected");
    Check(decoded.Tabs.size() == before.Tabs.size() &&
        decoded.Tabs[0u].Tab.Id == before.Tabs[0u].Tab.Id,
        "dock json parse failure atomic");
    Check(Raven::DeserializeDockSnapshot(
        "{\"type\":\"RavenDockSnapshot\",\"version\":2,"
        "\"structure\":[],\"tabs\":[],\"selections\":[]}",
        decoded, &error) == false, "dock json version rejected");
}

void TestDockFullSnapshot()
{
    Raven::UIDockSpace source;
    const std::uint64_t first = source.GetLayout().GetRoot()->GetId();
    Raven::UIDockNode* second = source.Split(first,
        Raven::UIDockSplitAxis::Horizontal, 0.4f);
    if (second == nullptr)
    {
        Check(false, "dock full snapshot split");
        return;
    }
    const std::uint64_t secondId = second->GetId();
    Check(source.CreateTabView(first) != nullptr, "dock full snapshot first view");
    Check(source.CreateTabView(secondId) != nullptr, "dock full snapshot second view");
    Check(source.AddTab(first, 91u, "Scene", std::make_unique<Raven::UIElement>(), false),
        "dock full snapshot scene");
    Check(source.AddTab(first, 92u, "Game", std::make_unique<Raven::UIElement>()),
        "dock full snapshot game");
    Check(source.AddTab(secondId, 93u, "Inspector",
        std::make_unique<Raven::UIElement>()), "dock full snapshot inspector");
    Check(source.SelectTab(first, 92u), "dock full snapshot select game");
    const Raven::UIDockSpaceSnapshot saved = source.SaveSnapshot();
    Raven::UIDockSpace restored;
    int created = 0;
    const auto factory = [&created](std::uint64_t, const Raven::UITabItem&)
        -> Raven::Scope<Raven::UIElement>
    {
        ++created;
        return std::make_unique<Raven::UIElement>();
    };
    Check(restored.RestoreSnapshot(saved, factory), "dock full snapshot restore");
    Check(created == 3, "dock full snapshot factory count");
    Check(restored.GetTabView(first)->GetModel().GetTabs()[0u].Id == 91u &&
        restored.GetTabView(first)->GetModel().GetTabs()[1u].Id == 92u,
        "dock full snapshot order");
    Check(restored.GetTabView(first)->GetModel().GetSelectedTabId() == 92u,
        "dock full snapshot selection");
    Check(restored.CloseTab(first, 91u) == false,
        "dock full snapshot fixed tab");
    Check(restored.GetTabView(secondId)->GetTabContent(93u) != nullptr,
        "dock full snapshot recreated content");
    Raven::UIDockSpace rejected;
    const auto invalidFactory = [](std::uint64_t, const Raven::UITabItem&)
        -> Raven::Scope<Raven::UIElement>
    {
        return nullptr;
    };
    Check(rejected.RestoreSnapshot(saved, invalidFactory) == false,
        "dock full snapshot factory failure");
    Check(rejected.GetLayout().GetRoot()->GetId() == 1u &&
        rejected.GetTabView(first) == nullptr,
        "dock full snapshot failure leaves empty space");
    auto duplicate = saved;
    duplicate.Tabs.push_back(duplicate.Tabs[0u]);
    Check(rejected.RestoreSnapshot(duplicate, factory) == false,
        "dock full snapshot duplicate tab rejected");
    Check(rejected.RestoreSnapshot(saved, factory),
        "dock full snapshot retry after failure");
    Check(rejected.RestoreSnapshot(saved, factory) == false,
        "dock full snapshot refuses live pane");
}

void TestDockStructureSnapshot()
{
    Raven::UIDockSpace source;
    source.SetSize(Raven::math::Vec2(500.0f, 300.0f));
    const std::uint64_t originalId = source.GetLayout().GetRoot()->GetId();
    Raven::UIDockNode* second = source.Split(originalId,
        Raven::UIDockSplitAxis::Horizontal, 0.35f);
    if (second == nullptr)
    {
        Check(false, "dock snapshot split");
        return;
    }
    const std::uint64_t secondId = second->GetId();
    Raven::UIDockNode* third = source.Split(secondId,
        Raven::UIDockSplitAxis::Vertical, 0.7f);
    if (third == nullptr)
    {
        Check(false, "dock snapshot nested split");
        return;
    }
    const auto records = source.GetLayout().SaveStructure();
    Raven::UIDockSpace restored;
    restored.SetSize(Raven::math::Vec2(500.0f, 300.0f));
    Check(restored.RestoreStructure(records), "dock snapshot restore");
    const auto roundtrip = restored.GetLayout().SaveStructure();
    Check(roundtrip.size() == records.size(), "dock snapshot count");
    for (std::size_t i = 0u; i < records.size(); ++i)
    {
        Check(roundtrip[i].Id == records[i].Id &&
            roundtrip[i].Kind == records[i].Kind &&
            roundtrip[i].Axis == records[i].Axis &&
            roundtrip[i].Ratio == records[i].Ratio &&
            roundtrip[i].Depth == records[i].Depth, "dock snapshot preorder identity");
    }
    Check(restored.GetSplitter(records[0u].Id) != nullptr,
        "dock snapshot splitter rebuilt");
    Check(restored.CreateTabView(originalId) != nullptr,
        "dock snapshot original pane binding");
    Check(restored.CreateTabView(secondId) != nullptr,
        "dock snapshot second pane binding");
    Check(restored.CreateTabView(third->GetId()) != nullptr,
        "dock snapshot third pane binding");
    Check(restored.RestoreStructure(records) == false,
        "dock snapshot refuses live panes");
    Raven::UIDockLayout layout;
    auto invalid = records;
    invalid[1u].Id = invalid[0u].Id;
    const auto before = layout.SaveStructure();
    Check(layout.RestoreStructure(invalid) == false, "dock snapshot duplicate rejected");
    Check(layout.SaveStructure()[0u].Id == before[0u].Id,
        "dock snapshot failure atomic");
    invalid = records;
    invalid[0u].Ratio = 0.0f;
    Check(layout.RestoreStructure(invalid) == false, "dock snapshot ratio rejected");
    Check(layout.RestoreStructure(records), "dock snapshot layout restored");
    Check(layout.FindNode(third->GetId()) != nullptr,
        "dock snapshot leaf ids preserved");
    Check(layout.Split(third->GetId(), Raven::UIDockSplitAxis::Horizontal) != nullptr,
        "dock snapshot next id valid");
}

// 空Paneを畳んだときSiblingのID/Contentと祖先の配置を保持します。
void TestDockCollapse()
{
    Raven::UIDockSpace dock;
    dock.SetSize(Raven::math::Vec2(600.0f, 400.0f));
    const std::uint64_t leftId = dock.GetLayout().GetRoot()->GetId();
    Check(dock.CloseEmptyPane(leftId) == false, "dock root cannot collapse");
    Raven::UIDockNode* right = dock.Split(leftId, Raven::UIDockSplitAxis::Horizontal);
    if (right == nullptr)
    {
        Check(false, "dock collapse first split");
        return;
    }
    const std::uint64_t rightId = right->GetId();
    const std::uint64_t splitId = dock.GetLayout().GetRoot()->GetId();
    Raven::UIDockNode* bottom = dock.Split(rightId, Raven::UIDockSplitAxis::Vertical);
    if (bottom == nullptr)
    {
        Check(false, "dock collapse nested split");
        return;
    }
    const std::uint64_t bottomId = bottom->GetId();
    const std::uint64_t nestedId = dock.GetLayout().FindNode(rightId)->GetParent()->GetId();
    Check(dock.CreateTabView(rightId) != nullptr, "dock collapse right view");
    Check(dock.CreateTabView(bottomId) != nullptr, "dock collapse bottom view");
    auto page = std::make_unique<Raven::UIElement>();
    Raven::UIElement* original = page.get();
    Check(dock.AddTab(rightId, 81u, "Keep", std::move(page)), "dock collapse keep tab");
    Check(dock.CloseEmptyPane(rightId) == false, "dock nonempty cannot collapse");
    Check(dock.CloseEmptyPane(bottomId), "dock collapse empty bottom");
    Check(dock.GetLayout().FindNode(bottomId) == nullptr, "dock removed leaf id");
    Check(dock.GetLayout().FindNode(nestedId) == nullptr, "dock removed split id");
    Check(dock.GetSplitter(nestedId) == nullptr, "dock removed splitter widget");
    Check(dock.GetLayout().FindNode(rightId)->GetParent()->GetId() == splitId,
        "dock promoted sibling parent");
    Check(dock.GetTabView(rightId)->GetTabContent(81u) == original,
        "dock promoted content preserved");
    Check(dock.CloseEmptyPane(leftId), "dock collapse other empty pane");
    Check(dock.GetLayout().GetRoot()->GetId() == rightId, "dock promoted root id");
    Check(dock.GetSplitter(splitId) == nullptr, "dock old root splitter removed");
    Check(dock.CloseEmptyPane(rightId) == false, "dock last leaf retained");
}

// Pane間移動ではTabのContentインスタンスとClosable設定を保持します。
void TestDockTabTransfer()
{
    Raven::UIDockSpace dock;
    dock.SetSize(Raven::math::Vec2(400.0f, 300.0f));
    const std::uint64_t firstId = dock.GetLayout().GetRoot()->GetId();
    Raven::UIDockNode* second = dock.Split(firstId, Raven::UIDockSplitAxis::Horizontal);
    if (second == nullptr)
    {
        Check(false, "dock transfer split");
        return;
    }
    const std::uint64_t secondId = second->GetId();
    Raven::UITabView* firstView = dock.CreateTabView(firstId);
    Raven::UITabView* secondView = dock.CreateTabView(secondId);
    Check(firstView != nullptr && secondView != nullptr, "dock transfer views");
    auto content = std::make_unique<Raven::UIElement>();
    Raven::UIElement* original = content.get();
    Check(dock.AddTab(firstId, 71u, "Persistent", std::move(content), false),
        "dock transfer add");
    Check(dock.MoveTabToPane(firstId, firstId, 71u) == false,
        "dock transfer same pane rejected");
    Check(dock.MoveTabToPane(firstId, secondId, 71u), "dock transfer to second");
    Check(firstView->GetTabContent(71u) == nullptr, "dock transfer source removed");
    Check(secondView->GetTabContent(71u) == original,
        "dock transfer content address stable");
    Check(dock.GetLayout().FindNode(firstId)->GetTabs()->GetTabCount() == 0u,
        "dock transfer source model");
    Check(dock.GetLayout().FindNode(secondId)->GetTabs()->GetSelectedTabId() == 71u,
        "dock transfer destination selection");
    Check(dock.CloseTab(secondId, 71u) == false,
        "dock transfer closable retained");
    Check(dock.MoveTabToPane(secondId, firstId, 71u),
        "dock transfer back");
    Check(firstView->GetTabContent(71u) == original,
        "dock transfer round trip");
    Raven::UIDrawList drawList;
    dock.BuildDrawList(drawList);
    Raven::UIDragDropPayload payload{ "Raven/UITab", "71" };
    Raven::UIDragDropEvent over;
    over.Type = Raven::UIDragDropEventType::Over;
    over.Payload = &payload;
    over.Source = firstView->GetTabBar();
    over.ScreenPosition = Raven::math::Vec2(300.0f, 100.0f);
    Check(dock.HandleDragDropEvent(over), "dock preview over accepted");
    Check(over.Accepted, "dock preview event accepted");
    over.Type = Raven::UIDragDropEventType::Drop;
    Check(dock.HandleDragDropEvent(over), "dock drop transfer");
    Check(secondView->GetTabContent(71u) == original,
        "dock drop content preserved");
}

// DockSpace経由とView上の操作の両方で論理Tab状態を同期します。
void TestDockTabView()
{
    Raven::UIDockSpace dock;
    dock.SetSize(Raven::math::Vec2(500.0f, 300.0f));
    const std::uint64_t leafId = dock.GetLayout().GetRoot()->GetId();
    Raven::UITabView* view = dock.CreateTabView(leafId);
    Check(view != nullptr, "dock tabview create");
    Check(dock.GetPane(leafId) == view, "dock tabview pane");
    Check(dock.CreateTabView(leafId) == nullptr, "dock duplicate tabview");
    Check(dock.AddTab(leafId, 11u, "Scene", std::make_unique<Raven::UIElement>()),
        "dock add scene");
    Check(dock.AddTab(leafId, 12u, "Console", std::make_unique<Raven::UIElement>()),
        "dock add console");
    Check(dock.GetLayout().GetRoot()->GetTabs()->GetTabCount() == 2u,
        "dock model tab count");
    Check(dock.SelectTab(leafId, 12u), "dock select console");
    Check(dock.GetLayout().GetRoot()->GetTabs()->GetSelectedTabId() == 12u,
        "dock model selection synced");
    Check(dock.MoveTab(leafId, 12u, 0u), "dock reorder");
    Check(dock.GetLayout().GetRoot()->GetTabs()->GetTabs()[0u].Id == 12u,
        "dock model order synced");
    Check(view->CloseTab(12u), "dock view close callback");
    Check(dock.GetLayout().GetRoot()->GetTabs()->GetTabCount() == 1u,
        "dock model close synced");
    Check(dock.GetLayout().GetRoot()->GetTabs()->GetSelectedTabId() == 11u,
        "dock model fallback selection");
    Check(dock.CloseTab(leafId, 11u), "dock close last");
    Check(dock.GetLayout().GetRoot()->GetTabs()->GetSelectedTabId() == 0u,
        "dock empty selection");
    Check(dock.AddTab(leafId, 13u, "Inspector",
        std::make_unique<Raven::UIElement>(), false), "dock nonclosable tab");
    Check(dock.CloseTab(leafId, 13u) == false, "dock nonclosable respected");
}

// Phase 9-3: Dockingの配置をUIElement/UISplitterへ反映する経路を検証します。
void TestDockSpace()
{
    Raven::UIDockSpace dock;
    dock.SetSize(Raven::math::Vec2(400.0f, 300.0f));
    const std::uint64_t leftId = dock.GetLayout().GetRoot()->GetId();
    auto left = std::make_unique<Raven::UIElement>();
    Raven::UIElement* leftRaw = left.get();
    Check(dock.SetPane(leftId, std::move(left)), "dockspace first pane");
    Check(dock.SetPane(leftId, std::make_unique<Raven::UIElement>()) == false,
        "dockspace duplicate pane");
    Raven::UIDockNode* right = dock.Split(leftId, Raven::UIDockSplitAxis::Horizontal, 0.5f);
    if (right == nullptr)
    {
        Check(false, "dockspace split");
        return;
    }
    const std::uint64_t splitId = dock.GetLayout().GetRoot()->GetId();
    Check(dock.GetSplitter(splitId) != nullptr, "dockspace splitter created");
    Check(dock.GetSplitter(splitId)->GetOrientation() == Raven::UISplitterOrientation::Vertical,
        "dockspace splitter orientation");
    Check(dock.SetPane(right->GetId(), std::make_unique<Raven::UIElement>()),
        "dockspace second pane");
    Raven::UIDrawList drawList;
    dock.BuildDrawList(drawList);
    dock.BuildDrawList(drawList);
    CheckNear("dockspace first width", leftRaw->GetSize().x, 197.5f);
    CheckNear("dockspace second x", dock.GetPane(right->GetId())->GetPosition().x, 202.5f);
    CheckNear("dockspace splitter x", dock.GetSplitter(splitId)->GetPosition().x, 197.5f);
    Check(dock.SetPane(splitId, std::make_unique<Raven::UIElement>()) == false,
        "dockspace split cannot host pane");
}

void TestDockContentLayout()
{
    Raven::UIContext context;
    auto tabs = std::make_unique<Raven::UITabView>();
    auto* tabView = tabs.get();
    tabView->SetSize(Raven::math::Vec2(400.0f, 200.0f));
    auto page = std::make_unique<Raven::UIElement>();
    auto* pagePtr = page.get();
    page->SetClipChildren(true);
    auto button = std::make_unique<Raven::UIButton>();
    auto* buttonPtr = button.get();
    button->SetAffectsParentMeasure(false);
    button->SetHorizontalAlignment(Raven::UIAlignment::Stretch);
    button->SetVerticalAlignment(Raven::UIAlignment::Stretch);
    button->SetSize(Raven::math::Vec2(1000.0f, 1000.0f));
    bool clicked = false;
    button->SetOnClick([&clicked]() { clicked = true; });
    page->AddChild(std::move(button));
    Check(tabView->AddTab(1u, "Content", std::move(page), false), "layout adds first page");
    Check(tabView->AddTab(2u, "Empty", std::make_unique<Raven::UIElement>(), false),
        "layout adds empty page");
    context.GetRootElement().AddChild(std::move(tabs));
    const auto frame = [&]()
    {
        context.BeginFrame(Raven::math::Vec2(600.0f, 400.0f));
        context.EndFrame();
    };
    frame();
    const float header = tabView->GetTabBar()->GetSize().y;
    CheckNear("dock content width", pagePtr->GetSize().x, 400.0f);
    CheckNear("dock content remaining height", pagePtr->GetSize().y, 200.0f - header);
    CheckNear("dock child fills absolute page", buttonPtr->GetSize().y, pagePtr->GetSize().y);
    Check(context.RouteMouseDown(Raven::math::Vec2(20.0f, header + 20.0f),
        Raven::UIMouseButton::Left), "docked content receives mouse down");
    context.RouteMouseUp(Raven::math::Vec2(20.0f, header + 20.0f), Raven::UIMouseButton::Left);
    Check(clicked, "docked content click is actionable");
    tabView->SetSize(Raven::math::Vec2(220.0f, 100.0f));
    frame();
    CheckNear("dock resized width same frame", buttonPtr->GetSize().x, 220.0f);
    CheckNear("dock resized height same frame", buttonPtr->GetSize().y, 100.0f - header);
    Check(tabView->SelectTab(2u), "layout selects empty page");
    frame();
    CheckNear("empty dock page still fills viewport", tabView->GetTabContent(2u)->GetSize().y,
        100.0f - header);
    Check(tabView->SelectTab(1u), "layout returns to first page");
    frame();
    CheckNear("restored dock page height", pagePtr->GetSize().y, 100.0f - header);
}

void TestStatisticsDockViewport()
{
    Raven::UIContext context;
    Raven::StatisticsRavenPanel panel;
    Check(panel.Attach(context, nullptr), "dock statistics attaches");
    auto* window = panel.GetRootElement();
    auto content = context.GetRootElement().DetachChild(window);
    window->SetPosition(Raven::math::Vec2(0.0f, 0.0f));
    window->SetHorizontalAlignment(Raven::UIAlignment::Stretch);
    window->SetVerticalAlignment(Raven::UIAlignment::Stretch);
    auto* dockedWindow = dynamic_cast<Raven::UIWindow*>(window);
    Check(dockedWindow != nullptr, "dock statistics uses window");
    dockedWindow->SetDocked(true);
    auto tabs = std::make_unique<Raven::UITabView>();
    tabs->SetSize(Raven::math::Vec2(400.0f, 200.0f));
    auto page = std::make_unique<Raven::UIElement>();
    page->AddChild(std::move(content));
    Check(tabs->AddTab(1u, "Statistics", std::move(page), false), "dock statistics adds page");
    context.GetRootElement().AddChild(std::move(tabs));
    context.BeginFrame(Raven::math::Vec2(600.0f, 400.0f));
    context.EndFrame();
    Raven::UIScrollView* scroll = nullptr;
    for (const auto& child : window->GetChildren())
    {
        auto* candidate = dynamic_cast<Raven::UIScrollView*>(child.get());
        if (candidate != nullptr)
        {
            scroll = candidate;
        }
    }
    Check(scroll != nullptr, "dock statistics has scroll viewport");
    CheckNear("dock statistics scroll width fits", scroll->GetSize().x, window->GetSize().x - 16.0f);
    CheckNear("dock statistics scroll height fits", scroll->GetSize().y, window->GetSize().y - 40.0f);
    auto* label = FindStatisticsLabel(*window, "Start / Restart");
    Check(label != nullptr, "dock statistics recording control exists");
    auto* button = label->GetParent();
    Check(scroll->EnsureVisible(button), "dock statistics can reach recording control");
    context.BeginFrame(Raven::math::Vec2(600.0f, 400.0f));
    context.EndFrame();
    Raven::math::Vec2 point(10.0f, 10.0f);
    for (auto* current = button; current != nullptr; current = current->GetParent())
    {
        point = point + current->GetPosition();
    }
    context.RouteMouseDown(point, Raven::UIMouseButton::Left);
    context.RouteMouseUp(point, Raven::UIMouseButton::Left);
    Check(panel.IsRecording(), "docked recording button responds to scrolled mouse click");
}

void TestDockTabWindowExtraction()
{
    Raven::UIContext context;
    auto dock = std::make_unique<Raven::UIDockSpace>();
    Raven::UIDockSpace* dockPtr = dock.get();
    context.GetRootElement().AddChild(std::move(dock));
    const std::uint64_t leafId = dockPtr->GetLayout().GetRoot()->GetId();
    Check(dockPtr->CreateTabView(leafId) != nullptr,
        "window extraction creates dock tab view");
    auto page = std::make_unique<Raven::UIElement>();
    Raven::UIElement* original = page.get();
    Check(dockPtr->AddTab(leafId, 1001u, "Inspector", std::move(page), false),
        "window extraction adds nonclosable tab");

    Raven::UITabItem metadata;
    context.BeginFrame(Raven::math::Vec2(640.0f, 480.0f));
    Check(dockPtr->ExtractTabForWindow(leafId, 1001u, metadata) == nullptr,
        "window extraction rejects active frame");
    context.EndFrame();
    Check(dockPtr->ExtractTabForWindow(leafId, 9999u, metadata) == nullptr,
        "window extraction rejects unknown tab");
    Raven::Scope<Raven::UIElement> extracted =
        dockPtr->ExtractTabForWindow(leafId, 1001u, metadata);
    Check(extracted.get() == original, "window extraction retains page identity");
    Check(extracted->GetContext() == nullptr && extracted->GetParent() == nullptr,
        "window extraction detaches page from source context");
    Check(metadata.Id == 1001u && metadata.Title == "Inspector" &&
        metadata.Closable == false, "window extraction retains tab metadata");
    Check(dockPtr->GetTabView(leafId)->GetModel().FindTab(1001u) == nullptr &&
        dockPtr->GetLayout().FindNode(leafId)->GetTabs()->FindTab(1001u) == nullptr,
        "window extraction synchronizes view and logical model");
    Check(dockPtr->AddTab(leafId, metadata.Id, metadata.Title,
        std::move(extracted), metadata.Closable), "window extraction can restore tab");
    Check(dockPtr->GetTabView(leafId)->GetTabContent(1001u) == original,
        "window extraction restore retains page identity");
}

// TabをDockSpace外でReleaseした場合だけ、Editor/Applicationへ切り離し要求を通知します。
// Request callbackの段階ではContentを移動せず、Window生成失敗時に元Paneを維持できる契約です。
void TestDockTabOutsideDetachRequest()
{
    Raven::UIContext context;
    auto dock = std::make_unique<Raven::UIDockSpace>();
    Raven::UIDockSpace* dockPtr = dock.get();
    dock->SetPosition(Raven::math::Vec2(40.0f, 30.0f));
    dock->SetSize(Raven::math::Vec2(300.0f, 220.0f));
    const std::uint64_t leafId = dock->GetLayout().GetRoot()->GetId();
    Check(dock->CreateTabView(leafId) != nullptr,
        "outside detach creates tab view");
    auto page = std::make_unique<Raven::UIElement>();
    Raven::UIElement* original = page.get();
    Check(dock->AddTab(leafId, 1101u, "Scene View", std::move(page), false),
        "outside detach adds tab");

    std::size_t requestCount = 0u;
    std::uint64_t requestedLeaf = 0u;
    std::uint64_t requestedTab = 0u;
    Raven::math::Vec2 requestedPosition{};
    dock->SetOnTabDetachRequested(
        [&](std::uint64_t candidateLeaf, std::uint64_t candidateTab,
            const Raven::math::Vec2& position)
        {
            ++requestCount;
            requestedLeaf = candidateLeaf;
            requestedTab = candidateTab;
            requestedPosition = position;
        });
    context.GetRootElement().AddChild(std::move(dock));
    context.BeginFrame(Raven::math::Vec2(640.0f, 480.0f));
    context.EndFrame();

    // 同じDock内のReleaseは通常のTab並べ替え/Dock操作として扱います。
    context.RouteMouseDown(Raven::math::Vec2(60.0f, 45.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(180.0f, 45.0f));
    context.RouteMouseUp(Raven::math::Vec2(180.0f, 45.0f), Raven::UIMouseButton::Left);
    Check(requestCount == 0u, "inside dock does not request detach");

    context.RouteMouseDown(Raven::math::Vec2(60.0f, 45.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(420.0f, 280.0f));
    context.RouteMouseUp(Raven::math::Vec2(420.0f, 280.0f), Raven::UIMouseButton::Left);
    Check(requestCount == 1u && requestedLeaf == leafId && requestedTab == 1101u,
        "outside dock requests tab detach once");
    CheckNear("outside detach request x", requestedPosition.x, 420.0f);
    CheckNear("outside detach request y", requestedPosition.y, 280.0f);
    Check(dockPtr->GetTabView(leafId)->GetTabContent(1101u) == original,
        "outside detach request preserves content until transfer");
}

// WindowManagerを起動しないCPU側の復帰シミュレーション。
// 複数補助WindowのClose順が変わってもContentの所有権とTabメタデータを保持します。
void TestDockTabMultipleWindowRestore()
{
    Raven::UIContext main;
    Raven::UIContext firstWindow;
    Raven::UIContext secondWindow;
    auto dock = std::make_unique<Raven::UIDockSpace>();
    Raven::UIDockSpace* dockPtr = dock.get();
    main.GetRootElement().AddChild(std::move(dock));
    const std::uint64_t leaf = dockPtr->GetLayout().GetRoot()->GetId();
    Check(dockPtr->CreateTabView(leaf) != nullptr, "multiwindow creates tab view");

    auto firstPage = std::make_unique<Raven::UIElement>();
    auto secondPage = std::make_unique<Raven::UIElement>();
    Raven::UIElement* firstRaw = firstPage.get();
    Raven::UIElement* secondRaw = secondPage.get();
    Check(dockPtr->AddTab(leaf, 2001u, "First", std::move(firstPage), false),
        "multiwindow adds first tab");
    Check(dockPtr->AddTab(leaf, 2002u, "Second", std::move(secondPage), true),
        "multiwindow adds second tab");

    Raven::UITabItem firstTab;
    Raven::UITabItem secondTab;
    Raven::Scope<Raven::UIElement> first =
        dockPtr->ExtractTabForWindow(leaf, 2001u, firstTab);
    Raven::Scope<Raven::UIElement> second =
        dockPtr->ExtractTabForWindow(leaf, 2002u, secondTab);
    Check(first.get() == firstRaw && second.get() == secondRaw,
        "multiwindow extracts both original pages");
    Check(firstWindow.AddRootChild(std::move(first)) == firstRaw,
        "multiwindow attaches first page");
    Check(secondWindow.AddRootChild(std::move(second)) == secondRaw,
        "multiwindow attaches second page");

    // 先に2番目のWindowを閉じ、続いて1番目を閉じる順序を模擬します。
    Raven::Scope<Raven::UIElement> returnedSecond =
        secondWindow.DetachRootChild(secondRaw);
    Raven::Scope<Raven::UIElement> returnedFirst =
        firstWindow.DetachRootChild(firstRaw);
    Check(returnedSecond.get() == secondRaw && returnedFirst.get() == firstRaw,
        "multiwindow close keeps both contents alive");
    Check(dockPtr->AddTab(leaf, secondTab.Id, secondTab.Title,
        std::move(returnedSecond), secondTab.Closable),
        "multiwindow restores second tab");
    Check(dockPtr->AddTab(leaf, firstTab.Id, firstTab.Title,
        std::move(returnedFirst), firstTab.Closable),
        "multiwindow restores first tab");
    Check(dockPtr->GetTabView(leaf)->GetTabContent(2001u) == firstRaw &&
        dockPtr->GetTabView(leaf)->GetTabContent(2002u) == secondRaw,
        "multiwindow restore preserves both identities");
    const Raven::UITabItem* restoredFirst =
        dockPtr->GetTabView(leaf)->GetModel().FindTab(2001u);
    const Raven::UITabItem* restoredSecond =
        dockPtr->GetTabView(leaf)->GetModel().FindTab(2002u);
    Check(restoredFirst != nullptr && restoredSecond != nullptr &&
        restoredFirst->Title == "First" && restoredFirst->Closable == false &&
        restoredSecond->Title == "Second" && restoredSecond->Closable == true,
        "multiwindow restore preserves metadata");
}

// 元DockSpaceがWindow Close前に削除された場合はMain Rootへ退避します。
void TestDockTabMissingSourceFallback()
{
    Raven::UIContext main;
    Raven::UIContext auxiliary;
    auto dock = std::make_unique<Raven::UIDockSpace>();
    Raven::UIDockSpace* dockPtr = dock.get();
    main.GetRootElement().AddChild(std::move(dock));
    const std::uint64_t leaf = dockPtr->GetLayout().GetRoot()->GetId();
    Check(dockPtr->CreateTabView(leaf) != nullptr,
        "missing source creates tab view");
    auto page = std::make_unique<Raven::UIElement>();
    Raven::UIElement* raw = page.get();
    Check(dockPtr->AddTab(leaf, 3001u, "Detached", std::move(page)),
        "missing source adds tab");
    Raven::UITabItem tab;
    Raven::Scope<Raven::UIElement> content =
        dockPtr->ExtractTabForWindow(leaf, 3001u, tab);
    Check(auxiliary.AddRootChild(std::move(content)) == raw,
        "missing source attaches auxiliary page");
    Check(main.GetRootElement().RemoveChild(dockPtr),
        "missing source removes original dock");
    Raven::Scope<Raven::UIElement> returned = auxiliary.DetachRootChild(raw);
    Check(returned.get() == raw && returned->GetContext() == nullptr,
        "missing source close retains detached content");
    returned->SetVisible(true);
    Check(main.AddRootChild(std::move(returned)) == raw,
        "missing source returns content to main root");
    Check(raw->GetContext() == &main &&
        main.GetRootElement().GetChildren().back().get() != raw,
        "missing source fallback preserves context and popup order");
}

// Phase 9-1: Docking論理Treeの所有権・安定ID・不正Split拒否を検証します。
void TestDockLayout()
{
    Raven::UIDockLayout layout;
    Raven::UIDockNode* original = layout.GetRoot();
    const std::uint64_t originalId = original->GetId();
    Check(original->GetTabs() != nullptr, "dock root tabs");
    Check(original->GetTabs()->AddTab(101u, "Scene"), "dock tab add");
    Raven::UIDockNode* right = layout.Split(originalId, Raven::UIDockSplitAxis::Horizontal, 0.35f);
    if (right == nullptr)
    {
        Check(false, "dock split");
        return;
    }
    Check(layout.GetRoot()->GetKind() == Raven::UIDockNodeKind::Split, "dock split kind");
    Check(layout.GetRoot()->GetFirst() == original, "dock leaf address stable");
    Check(layout.GetRoot()->GetSecond() == right, "dock second leaf");
    Check(original->GetParent() == layout.GetRoot(), "dock parent");
    Check(original->GetTabs()->GetSelectedTabId() == 101u, "dock selection preserved");
    CheckNear("dock split ratio", layout.GetRoot()->GetSplitRatio(), 0.35f);
    Check(layout.GetRoot()->SetSplitRatio(0.0f) == false, "dock zero ratio rejected");
    Check(layout.GetRoot()->SetSplitRatio(0.7f), "dock ratio update");
    Check(layout.Split(originalId, Raven::UIDockSplitAxis::Vertical, 0.5f, true) != nullptr,
        "dock nested split");
    Check(layout.FindNode(originalId) == original, "dock nested stable ID");
    Check(layout.FindNode(right->GetId()) == right, "dock sibling stable ID");
    Check(layout.Split(layout.GetRoot()->GetId(), Raven::UIDockSplitAxis::Horizontal) == nullptr,
        "dock split nonleaf rejected");
    Check(layout.Split(0u, Raven::UIDockSplitAxis::Horizontal) == nullptr,
        "dock unknown ID rejected");
    Check(layout.Split(right->GetId(), Raven::UIDockSplitAxis::Horizontal, 1.0f) == nullptr,
        "dock endpoint rejected");
    Check(layout.FindNode(999999u) == nullptr, "dock missing node");
    // 既存Leafは入れ子SplitのSecond側にあり、再配置してもIDは変わりません。
    const Raven::UIDockRect viewport{ 10.0f, 20.0f, 400.0f, 300.0f };
    auto placements = Raven::UIDockGeometry::Calculate(layout, viewport);
    Check(placements.size() == 5u, "dock nested placement count");
    Check(placements[0u].NodeId == layout.GetRoot()->GetId(), "dock root placement");
    CheckNear("dock root splitter x", placements[0u].Splitter.X, 10.0f + 395.0f * 0.7f);
    CheckNear("dock root splitter width", placements[0u].Splitter.Width, 5.0f);
    CheckNear("dock right pane x", placements[4u].Bounds.X, 10.0f + 395.0f * 0.7f + 5.0f);
    CheckNear("dock right pane width", placements[4u].Bounds.Width, 395.0f * 0.3f);
    Check(Raven::UIDockGeometry::Resize(*layout.GetRoot(), viewport, 39.5f),
        "dock resize horizontal");
    CheckNear("dock resize ratio", layout.GetRoot()->GetSplitRatio(), 0.8f);
    Check(Raven::UIDockGeometry::Resize(*layout.GetRoot(), viewport, 10000.0f),
        "dock resize clamp");
    CheckNear("dock resize minimum pane", layout.GetRoot()->GetSplitRatio(),
        1.0f - 32.0f / 395.0f);
    Check(Raven::UIDockGeometry::Resize(*layout.GetRoot(),
        Raven::UIDockRect{ 0.0f, 0.0f, 30.0f, 20.0f }, 1.0f) == false,
        "dock resize insufficient extent");
    Check(Raven::UIDockGeometry::Calculate(layout,
        Raven::UIDockRect{ 0.0f, 0.0f, -1.0f, 20.0f }).empty(),
        "dock negative viewport rejected");
    const auto tiny = Raven::UIDockGeometry::Calculate(layout,
        Raven::UIDockRect{ 0.0f, 0.0f, 2.0f, 2.0f });
    Check(tiny.size() == 5u, "dock tiny viewport traversal");
    for (const auto& placement : tiny)
    {
        Check(placement.Bounds.Width >= 0.0f && placement.Bounds.Height >= 0.0f,
            "dock tiny viewport nonnegative");
    }

}

void TestTextEditBuffer()
{
    Raven::UITextEditBuffer buffer;
    buffer.SetText("A\xE3\x81\x82" "B");
    Check(buffer.GetLength() == 3u, "UTF-8 codepoint length");
    buffer.MoveCursor(1u);
    buffer.MoveCursor(2u, true);
    Check(buffer.GetSelectedText() == "\xE3\x81\x82", "UTF-8 selected text");
    Check(buffer.InsertText("X"), "replace selection");
    Check(buffer.GetText() == "AXB", "replace UTF-8 selection");
    Check(buffer.Undo(), "undo replace");
    Check(buffer.GetText() == "A\xE3\x81\x82" "B", "undo restores text");
    Check(buffer.GetCursor() == 2u && buffer.GetAnchor() == 1u, "undo restores selection");
    Check(buffer.Redo(), "redo replace");
    Check(buffer.GetText() == "AXB", "redo restores text");
    Check(buffer.Backspace(), "backspace");
    Check(buffer.GetText() == "AB", "backspace text");
    Check(buffer.Undo(), "undo backspace");
    Check(buffer.GetText() == "AXB", "undo backspace text");
    Check(buffer.InsertText("!"), "insert after undo");
    Check(buffer.Redo() == false, "new edit invalidates redo");
    buffer.SetText("reset");
    Check(buffer.Undo() == false, "SetText clears history");
}

// 数値確定・範囲制限・Stepと通知を、Window/Fontなしで検証します。
void TestInputNumber()
{
    Raven::UIInputNumber number;
    int notifications = 0;
    int commitNotifications = 0;
    double lastCommitBefore = 0.0;
    double lastCommitAfter = 0.0;
    number.SetOnValueChanged([&notifications](double)
        {
            ++notifications;
        });
    number.SetOnValueCommitted(
        [&commitNotifications, &lastCommitBefore, &lastCommitAfter](double before, double after)
        {
            ++commitNotifications;
            lastCommitBefore = before;
            lastCommitAfter = after;
        });
    number.SetRange(-10.0, 10.0);
    number.SetValue(2.0);
    number.SetStep(0.5);
    number.Increment();
    CheckNear("step up", static_cast<float>(number.GetValue()), 2.5f);
    number.Decrement();
    CheckNear("step down", static_cast<float>(number.GetValue()), 2.0f);
    Check(notifications == 2, "step change notifications");
    Check(commitNotifications == 2, "step commit notifications");
    CheckNear("step commit before", static_cast<float>(lastCommitBefore), 2.5f);
    CheckNear("step commit after", static_cast<float>(lastCommitAfter), 2.0f);
    number.SetValue(100.0);
    CheckNear("SetValue clamp", static_cast<float>(number.GetValue()), 10.0f);
    number.Increment();
    CheckNear("step at maximum", static_cast<float>(number.GetValue()), 10.0f);
    Check(notifications == 2, "no notification at limit");
    number.GetInputText().SetText("-4.25");
    number.Commit();
    CheckNear("commit valid value", static_cast<float>(number.GetValue()), -4.25f);
    Check(number.GetEditText() == "-4.25", "commit normalizes text");
    Check(commitNotifications == 3, "text commit notification");
    CheckNear("text commit before", static_cast<float>(lastCommitBefore), 10.0f);
    CheckNear("text commit after", static_cast<float>(lastCommitAfter), -4.25f);
    number.GetInputText().SetText("-");
    number.Commit();
    CheckNear("incomplete input retains value", static_cast<float>(number.GetValue()), -4.25f);
    Check(number.GetEditText() == "-4.25", "incomplete input restores text");
    Check(commitNotifications == 3, "incomplete input does not commit");
    number.GetInputText().SetText("999");
    number.Commit();
    CheckNear("commit clamp", static_cast<float>(number.GetValue()), 10.0f);
    Check(number.GetEditText() == "10", "commit clamp normalizes text");
    Check(commitNotifications == 4, "clamped input commits once");
    number.Commit();
    Check(commitNotifications == 4, "repeated commit is idempotent");
    number.GetInputText().SetText("1e2");
    number.Commit();
    CheckNear("exponent clamp", static_cast<float>(number.GetValue()), 10.0f);
    number.SetStep(0.0);
    CheckNear("invalid step ignored", static_cast<float>(number.GetStep()), 0.5f);
}

Raven::UIKeyEvent Press(Raven::UIKey key, bool control = false, bool shift = false)
{
    Raven::UIKeyEvent event;
    event.Key = key;
    event.Pressed = true;
    event.Control = control;
    event.Shift = shift;
    return event;
}

void TestContextClipboard()
{
    Raven::UIContext first;
    Raven::UIContext second;
    std::string firstText = "first";
    std::string secondText = "second";
    first.SetClipboard([&]() { return firstText; }, [&](const std::string& text) { firstText = text; });
    second.SetClipboard([&]() { return secondText; }, [&](const std::string& text) { secondText = text; });
    auto input = std::make_unique<Raven::UIInputText>();
    auto* edit = input.get();
    first.GetRootElement().AddChild(std::move(input));
    first.SetFocus(edit);
    first.RouteKeyEvent(Press(Raven::UIKey::V, true));
    Check(edit->GetText() == "first", "default paste uses owning context");
    auto moved = first.GetRootElement().DetachChild(edit);
    second.GetRootElement().AddChild(std::move(moved));
    second.SetFocus(edit);
    second.RouteKeyEvent(Press(Raven::UIKey::A, true));
    second.RouteKeyEvent(Press(Raven::UIKey::V, true));
    Check(edit->GetText() == "second", "moved widget uses destination clipboard");
    second.RouteKeyEvent(Press(Raven::UIKey::A, true));
    second.RouteKeyEvent(Press(Raven::UIKey::X, true));
    Check(edit->GetText().empty() && secondText == "second" && firstText == "first",
        "cut writes only destination clipboard");
    edit->SetText("keep");
    second.SetClipboard({}, {});
    second.RouteKeyEvent(Press(Raven::UIKey::A, true));
    second.RouteKeyEvent(Press(Raven::UIKey::X, true));
    Check(edit->GetText() == "keep", "unconnected cut preserves text");
    edit->SetClipboard([]() { return std::string("override"); }, {});
    second.RouteKeyEvent(Press(Raven::UIKey::V, true));
    Check(edit->GetText() == "override", "widget clipboard injection remains preferred");
}

void TestInspectorCommitHistoryRouting()
{
    Raven::Scene scene;
    auto entity = scene.CreateEntity("Inspector target");
    Raven::SetEditorCommandHistoryScene(&scene);
    Raven::UIContext context;
    context.SetClipboard([]() { return std::string("12"); }, {});
    Raven::InspectorRavenPanel panel;
    int commits = 0;
    panel.SetTransformPreviewRequestedHandler([&](Raven::EntityHandle handle,
        const Raven::InspectorTransformSnapshot& value)
    {
        Check(handle == entity.GetHandle(), "inspector preview uses selected handle");
        entity.GetComponent<Raven::TransformComponent>().Position = value.Position;
        return true;
    });
    panel.SetTransformCommitRequestedHandler([&](Raven::EntityHandle,
        const Raven::InspectorTransformSnapshot& original)
    {
        ++commits;
        const auto after = entity.GetComponent<Raven::TransformComponent>();
        auto before = after;
        before.Position = original.Position;
        return Raven::RecordAlreadyExecutedEditorCommand(
            std::make_unique<Raven::TransformCommand>(entity, before, after));
    });
    Check(panel.Attach(context, nullptr), "history inspector attaches");
    panel.Update(Raven::CaptureInspectorSnapshot(entity));
    std::function<Raven::UIInputNumber*(Raven::UIElement&)> findNumber;
    findNumber = [&](Raven::UIElement& element) -> Raven::UIInputNumber*
    {
        if (auto* number = dynamic_cast<Raven::UIInputNumber*>(&element); number != nullptr)
        {
            return number;
        }
        for (const auto& child : element.GetChildren())
        {
            auto* found = findNumber(*child);
            if (found != nullptr)
            {
                return found;
            }
        }
        return nullptr;
    };
    auto* number = findNumber(*panel.GetRootElement());
    Check(number != nullptr, "history inspector has transform input");
    context.SetFocus(&number->GetInputText());
    context.RouteKeyEvent(Press(Raven::UIKey::A, true));
    context.RouteKeyEvent(Press(Raven::UIKey::V, true));
    CheckNear("paste previews runtime transform", entity.GetComponent<Raven::TransformComponent>().Position.x, 12.0f);
    panel.Update(Raven::CaptureInspectorSnapshot(entity));
    Check(number->GetEditText() == "12", "snapshot preserves focused edit");
    Check(Raven::CanUndoEditorCommand() == false, "preview does not record command");
    context.RouteKeyEvent(Press(Raven::UIKey::Enter));
    context.RouteKeyEvent(Press(Raven::UIKey::Enter));
    Check(commits == 1, "Enter records exactly one edit");
    Raven::EditorShortcutRoutingContext routing;
    routing.Panel = panel.GetRootElement();
    Check(Raven::TryHandleEditorHistoryShortcut(context, routing, Press(Raven::UIKey::Z, true)) == false,
        "focused text owns Undo before editor");
    context.ClearFocus();
    Check(commits == 1, "focus loss after Enter does not duplicate command");
    Check(Raven::TryHandleEditorHistoryShortcut(context, routing, Press(Raven::UIKey::Z, true)),
        "editor Undo works without viewport focus");
    CheckNear("editor Undo restores original", entity.GetComponent<Raven::TransformComponent>().Position.x, 0.0f);
    Check(Raven::CanUndoEditorCommand() == false, "single Undo exhausts single edit");
    Check(Raven::TryHandleEditorHistoryShortcut(context, routing, Press(Raven::UIKey::Z, true, true)),
        "Ctrl Shift Z redoes edit");
    CheckNear("editor Redo restores edit", entity.GetComponent<Raven::TransformComponent>().Position.x, 12.0f);
    routing.GizmoActive = true;
    Check(Raven::TryHandleEditorHistoryShortcut(context, routing, Press(Raven::UIKey::Z, true)) == false,
        "gizmo interaction blocks history shortcut");
    routing.GizmoActive = false;
    context.SetClipboard([]() { return std::string("15"); }, {});
    context.SetFocus(&number->GetInputText());
    context.RouteKeyEvent(Press(Raven::UIKey::A, true));
    context.RouteKeyEvent(Press(Raven::UIKey::V, true));
    context.ClearFocus();
    Check(commits == 2, "focus loss commits second edit once");
    Raven::TryHandleEditorHistoryShortcut(context, routing, Press(Raven::UIKey::Z, true));
    CheckNear("second Undo preserves prior edit", entity.GetComponent<Raven::TransformComponent>().Position.x, 12.0f);
    Raven::TryHandleEditorHistoryShortcut(context, routing, Press(Raven::UIKey::Y, true));
    CheckNear("Ctrl Y redoes second edit", entity.GetComponent<Raven::TransformComponent>().Position.x, 15.0f);
    Raven::UIContext auxiliary;
    auto* panelRoot = panel.GetRootElement();
    auxiliary.AddRootChild(context.DetachRootChild(panelRoot));
    auxiliary.SetClipboard([]() { return std::string("1e-"); }, {});
    auxiliary.SetFocus(&number->GetInputText());
    auxiliary.RouteKeyEvent(Press(Raven::UIKey::A, true));
    auxiliary.RouteKeyEvent(Press(Raven::UIKey::V, true));
    panel.Update(Raven::CaptureInspectorSnapshot(entity));
    Check(number->GetEditText() == "1e-", "moved Inspector preserves incomplete input across snapshot");
    auxiliary.SetClipboard([]() { return std::string("17"); }, {});
    auxiliary.RouteKeyEvent(Press(Raven::UIKey::A, true));
    auxiliary.RouteKeyEvent(Press(Raven::UIKey::V, true));
    panel.Update(Raven::CaptureInspectorSnapshot(entity));
    auxiliary.RouteKeyEvent(Press(Raven::UIKey::Enter));
    auxiliary.ClearFocus();
    Check(commits == 3, "moved Inspector commits once after snapshot");
    Check(Raven::TryHandleEditorHistoryShortcut(auxiliary, routing, Press(Raven::UIKey::Z, true)),
        "moved Inspector Undo");
    CheckNear("moved Inspector Undo restores before", entity.GetComponent<Raven::TransformComponent>().Position.x, 15.0f);
    Raven::TryHandleEditorHistoryShortcut(auxiliary, routing, Press(Raven::UIKey::Y, true));
    CheckNear("moved Inspector Redo", entity.GetComponent<Raven::TransformComponent>().Position.x, 17.0f);
    context.AddRootChild(auxiliary.DetachRootChild(panelRoot));
    context.SetClipboard([]() { return std::string("19"); }, {});
    context.SetFocus(&number->GetInputText());
    context.RouteKeyEvent(Press(Raven::UIKey::A, true));
    context.RouteKeyEvent(Press(Raven::UIKey::V, true));
    panel.Update(Raven::CaptureInspectorSnapshot(entity));
    context.ClearFocus();
    Check(commits == 4, "restored Inspector focus-loss commits once");
    Raven::TryHandleEditorHistoryShortcut(context, routing, Press(Raven::UIKey::Z, true));
    CheckNear("restored Inspector Undo", entity.GetComponent<Raven::TransformComponent>().Position.x, 17.0f);
    panel.Detach();
    Raven::SetEditorCommandHistoryScene(nullptr);
}

void TestInputProviderLifetime()
{
    class TestInput final : public Raven::Input
    {
    public:
        explicit TestInput(int id) : Id(id) {}
    private:
        int Id;
        bool IsKeyPressedImpl(int key) override { return key == Id; }
        bool IsMousePressedImpl(int button) override { return button == Id; }
        std::pair<float, float> GetMousePositionImpl() override
        {
            return { static_cast<float>(Id), 0.0f };
        }
        bool IsGamepadConnectedImpl(int index) override { return index == Id; }
        bool GetGamepadStateImpl(int, Raven::GamepadState& state) override
        {
            state.LeftStickX = static_cast<float>(Id);
            return true;
        }
    };
    Check(Raven::Input::IsKeyPressed(1) == false, "no input provider is neutral");
    auto main = std::make_unique<TestInput>(1);
    auto first = std::make_unique<TestInput>(2);
    auto second = std::make_unique<TestInput>(3);
    Check(Raven::Input::IsKeyPressed(1), "auxiliary creation preserves main polling");
    Check(Raven::Input::IsMouseButtonPressed(1), "main owns mouse polling");
    Check(Raven::Input::IsGamepadConnected(1), "main owns gamepad polling");
    Raven::GamepadState state;
    Check(Raven::Input::GetGamepadState(0, state), "main gamepad state available");
    CheckNear("main gamepad state", state.LeftStickX, 1.0f);
    first.reset();
    Check(Raven::Input::IsKeyPressed(1), "closing middle provider preserves main");
    main.reset();
    Check(Raven::Input::IsKeyPressed(3), "main close promotes surviving provider");
    auto third = std::make_unique<TestInput>(4);
    CheckNear("new provider does not replace survivor", Raven::Input::GetMouseX(), 3.0f);
    third.reset();
    Check(Raven::Input::IsKeyPressed(3), "closing newest provider preserves survivor");
    second.reset();
    Check(Raven::Input::IsKeyPressed(3) == false, "final provider close leaves neutral polling");
    CheckNear("final close neutral mouse", Raven::Input::GetMouseX(), 0.0f);
    Check(Raven::Input::GetGamepadState(0, state) == false, "final close neutral gamepad");
    CheckNear("final close clears gamepad state", state.LeftStickX, 0.0f);
    for (int iteration = 0; iteration < 8; ++iteration)
    {
        auto primary = std::make_unique<TestInput>(5);
        auto auxiliary = std::make_unique<TestInput>(6);
        auxiliary.reset();
        Check(Raven::Input::IsKeyPressed(5), "repeated auxiliary close keeps live provider");
    }
    Check(Raven::Input::IsKeyPressed(5) == false, "repeated session cleanup is neutral");
}

void TestDetachedInspectorViewport()
{
    Raven::Scene scene;
    auto entity = scene.CreateEntity("Detached Inspector");
    Raven::UIContext source;
    Raven::UIContext destination;
    Raven::InspectorRavenPanel panel;
    Check(panel.Attach(source, nullptr), "detached Inspector attaches");
    panel.Update(Raven::CaptureInspectorSnapshot(entity));
    auto dock = std::make_unique<Raven::UIDockSpace>();
    auto* dockPtr = dock.get();
    dock->SetSize({ 900.0f, 700.0f });
    const auto leaf = dock->GetLayout().GetRoot()->GetId();
    Check(dock->CreateTabView(leaf) != nullptr, "detached Inspector pane exists");
    auto page = std::make_unique<Raven::UIElement>();
    auto* pagePtr = page.get();
    page->SetHorizontalAlignment(Raven::UIAlignment::Stretch);
    page->SetVerticalAlignment(Raven::UIAlignment::Stretch);
    page->SetClipChildren(true);
    auto* root = panel.GetRootElement();
    root->SetPosition({ 0.0f, 0.0f });
    root->SetHorizontalAlignment(Raven::UIAlignment::Stretch);
    root->SetVerticalAlignment(Raven::UIAlignment::Stretch);
    static_cast<Raven::UIWindow*>(root)->SetDocked(true);
    page->AddChild(source.DetachRootChild(root));
    Check(dock->AddTab(leaf, 9001u, "Inspector", std::move(page), false), "Inspector tab added");
    source.AddRootChild(std::move(dock));
    source.BeginFrame({ 1280.0f, 800.0f });
    source.EndFrame();
    Raven::UITabItem metadata;
    auto detached = dockPtr->ExtractTabForWindow(leaf, 9001u, metadata);
    Check(detached != nullptr, "Inspector page extracted");
    destination.AddRootChild(std::move(detached));
    for (const auto size : { Raven::math::Vec2(480.0f, 720.0f), Raven::math::Vec2(640.0f, 480.0f) })
    {
        destination.BeginFrame(size, size * 2.0f, 1.5f, 1.5f);
        destination.EndFrame();
        CheckNear("auxiliary root viewport width", destination.GetRootElement().GetSize().x, size.x);
        CheckNear("detached page width", pagePtr->GetSize().x, size.x);
        CheckNear("detached page height", pagePtr->GetSize().y, size.y);
        CheckNear("detached Inspector width", root->GetSize().x, size.x);
        CheckNear("detached Inspector height", root->GetSize().y, size.y);
        bool visibleClip = false;
        for (const auto& command : destination.GetDrawList().GetCommands())
        {
            if (command.Clip.Enabled == true && command.Clip.Rect.Max.x > command.Clip.Rect.Min.x &&
                command.Clip.Rect.Max.y > command.Clip.Rect.Min.y)
            {
                visibleClip = true;
            }
        }
        Check(visibleClip, "detached Inspector has nonempty clip");
    }
    auto returned = destination.DetachRootChild(pagePtr);
    Check(dockPtr->AddTab(leaf, metadata.Id, metadata.Title, std::move(returned), false),
        "Inspector restores to original pane");
    source.BeginFrame({ 1280.0f, 800.0f });
    source.EndFrame();
    Check(root->GetContext() == &source, "restored Inspector context");
    panel.Detach();
}

void TestWindowUIKeyRouting()
{
    class HistoryLayer final : public Raven::Layer
    {
    public:
        Raven::EditorShortcutRoutingContext Routing;
        Raven::UIContext* LastContext = nullptr;
        int Calls = 0;
        bool OnUIKeyEvent(const Raven::UIKeyEvent& event) override
        {
            ++Calls;
            LastContext = event.Context;
            return event.Context != nullptr &&
                Raven::TryHandleEditorHistoryShortcut(*event.Context, Routing, event);
        }
    };
    Raven::Scene scene;
    auto entity = scene.CreateEntity("Auxiliary history");
    Raven::SetEditorCommandHistoryScene(&scene);
    auto before = entity.GetComponent<Raven::TransformComponent>();
    auto after = before;
    after.Position.x = 4.0f;
    Check(Raven::ExecuteAndRecordEditorCommand(
        std::make_unique<Raven::TransformCommand>(entity, before, after)), "record window routing edit");
    Raven::UIContext main;
    Raven::UIContext auxiliary;
    auto input = std::make_unique<Raven::UIInputText>();
    auto* edit = input.get();
    main.AddRootChild(std::move(input));
    main.SetFocus(edit);
    std::vector<Raven::Scope<Raven::Layer>> layers;
    auto background = std::make_unique<HistoryLayer>();
    auto* behind = background.get();
    layers.push_back(std::move(background));
    auto foreground = std::make_unique<HistoryLayer>();
    auto* front = foreground.get();
    layers.push_back(std::move(foreground));
    auto undo = Press(Raven::UIKey::Z, true);
    undo.Context = &main;
    // MainのText Focusを補助Contextへ持ち込まず、同じ履歴を一度だけ操作します。
    Check(Raven::Application::RouteUIKeyEvent(auxiliary, undo, layers), "auxiliary Undo routed");
    Check(front->LastContext == &auxiliary && front->Calls == 1 && behind->Calls == 0,
        "window routing binds source and stops at first consumer");
    CheckNear("auxiliary Undo", entity.GetComponent<Raven::TransformComponent>().Position.x, 0.0f);
    Check(Raven::Application::RouteUIKeyEvent(auxiliary, Press(Raven::UIKey::Y, true), layers),
        "auxiliary Ctrl Y routed");
    CheckNear("auxiliary Redo", entity.GetComponent<Raven::TransformComponent>().Position.x, 4.0f);
    auto transferred = main.GetRootElement().DetachChild(edit);
    auxiliary.AddRootChild(std::move(transferred));
    auxiliary.SetClipboard([]() { return std::string("moved"); }, {});
    auxiliary.SetFocus(edit);
    const int callsBeforePaste = front->Calls;
    Check(Raven::Application::RouteUIKeyEvent(auxiliary, Press(Raven::UIKey::V, true), layers),
        "auxiliary text consumes Paste");
    Check(edit->GetText() == "moved" && front->Calls == callsBeforePaste,
        "destination clipboard without layer delivery");
    Raven::Application::RouteUIKeyEvent(auxiliary, undo, layers);
    CheckNear("text focus preserves scene", entity.GetComponent<Raven::TransformComponent>().Position.x, 4.0f);
    auxiliary.ClearFocus();
    auto popup = std::make_unique<Raven::UIPanel>();
    auto* popupHandle = auxiliary.AddPopup(std::move(popup));
    Check(auxiliary.OpenPopup(popupHandle), "auxiliary popup opens");
    Check(Raven::Application::RouteUIKeyEvent(auxiliary, undo, layers) == false,
        "auxiliary popup blocks history");
    auxiliary.ClosePopup();
    Check(auxiliary.CaptureMouse(edit), "auxiliary capture starts");
    Check(Raven::Application::RouteUIKeyEvent(auxiliary, undo, layers) == false,
        "auxiliary capture blocks history");
    auxiliary.ReleaseMouseCapture(edit);
    Check(auxiliary.BeginDrag(edit, { "test", "payload" }, { 0.0f, 0.0f }), "pending drag starts");
    Check(Raven::Application::RouteUIKeyEvent(auxiliary, undo, layers) == false,
        "pending drag blocks history");
    auxiliary.CancelDrag();
    front->Routing.GizmoActive = true;
    behind->Routing.GizmoActive = true;
    Check(Raven::Application::RouteUIKeyEvent(auxiliary, undo, layers) == false, "gizmo blocks history");
    front->Routing.GizmoActive = false;
    behind->Routing.GizmoActive = false;
    auto repeat = undo;
    repeat.Repeat = true;
    Check(Raven::Application::RouteUIKeyEvent(auxiliary, repeat, layers) == false, "ignore repeat");
    auto release = undo;
    release.Pressed = false;
    Check(Raven::Application::RouteUIKeyEvent(auxiliary, release, layers) == false, "ignore release");
    CheckNear("blocked shortcuts preserve scene", entity.GetComponent<Raven::TransformComponent>().Position.x, 4.0f);
    Check(Raven::Application::RouteUIKeyEvent(main, undo, layers), "main shares same history route");
    CheckNear("main Undo", entity.GetComponent<Raven::TransformComponent>().Position.x, 0.0f);
    Check(Raven::Application::RouteUIKeyEvent(auxiliary, Press(Raven::UIKey::Z, true, true), layers),
        "auxiliary Ctrl Shift Z");
    CheckNear("auxiliary Shift Redo", entity.GetComponent<Raven::TransformComponent>().Position.x, 4.0f);
    Raven::SetEditorCommandHistoryScene(nullptr);
}

#if defined(_WIN32)
// No-API WindowのWndProc→GLFW→Core Eventを確認します。Cursorの操作やGPUは不要です。
// 位置が異なるmessageを先にqueueへ積むため、配送時の現在位置取得では成功しません。
void TestWindowsMouseMessageCoordinates()
{
    Raven::WindowProps props("Raven Mouse message regression", 640u, 480u,
        Raven::RHIBackend::DirectX12);
    props.Maximized = false;
    Raven::WindowsWindow window(props);
    Check(window.GetNativeWindow() != nullptr, "native mouse no-API window");
    window.Hide();
    window.PollEvents();
    HWND handle = static_cast<HWND>(window.GetPlatformWindowHandle());
    std::vector<Raven::math::Vec2> downs;
    std::vector<Raven::math::Vec2> ups;
    std::vector<Raven::math::Vec2> wheels;
    window.SetEventCallback([&](Event& event)
    {
        if (event.GetEventType() == EventType::MouseButtonPressed)
        {
            const auto& mouse = static_cast<const MouseButtonPressedEvent&>(event);
            downs.emplace_back(mouse.GetX(), mouse.GetY());
        }
        else if (event.GetEventType() == EventType::MouseButtonReleased)
        {
            const auto& mouse = static_cast<const MouseButtonReleasedEvent&>(event);
            ups.emplace_back(mouse.GetX(), mouse.GetY());
        }
        else if (event.GetEventType() == EventType::MouseScrolled)
        {
            const auto& mouse = static_cast<const MouseScrolledEvent&>(event);
            wheels.emplace_back(mouse.GetX(), mouse.GetY());
        }
    });
    Check(PostMessageW(handle, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(23, 47)) != FALSE, "queue Down");
    Check(PostMessageW(handle, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(173, 92)) != FALSE, "queue Move");
    Check(PostMessageW(handle, WM_LBUTTONUP, 0, MAKELPARAM(173, 92)) != FALSE, "queue Up");
    POINT wheelPoint{ 59, 71 };
    Check(ClientToScreen(handle, &wheelPoint) != FALSE, "wheel client to screen");
    Check(PostMessageW(handle, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA),
        MAKELPARAM(wheelPoint.x, wheelPoint.y)) != FALSE, "queue Wheel");
    Check(PostMessageW(handle, WM_MOUSEHWHEEL, MAKEWPARAM(0, WHEEL_DELTA),
        MAKELPARAM(wheelPoint.x, wheelPoint.y)) != FALSE, "queue horizontal Wheel");
    window.PollEvents();
    Check(downs.size() == 1u && ups.size() == 1u && wheels.size() == 2u, "native callback counts");
    CheckNear("queued Down x", downs[0].x, 23.0f);
    CheckNear("queued Down y", downs[0].y, 47.0f);
    CheckNear("queued Up x", ups[0].x, 173.0f);
    CheckNear("queued Up y", ups[0].y, 92.0f);
    for (const auto& wheel : wheels)
    {
        CheckNear("wheel client x", wheel.x, 59.0f);
        CheckNear("wheel client y", wheel.y, 71.0f);
    }
    SendMessageW(handle, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(-11, -19));
    SendMessageW(handle, WM_LBUTTONUP, 0, MAKELPARAM(-13, -29));
    CheckNear("negative Down x", downs.back().x, -11.0f);
    CheckNear("negative Down y", downs.back().y, -19.0f);
    CheckNear("negative Up x", ups.back().x, -13.0f);
    CheckNear("negative Up y", ups.back().y, -29.0f);
    window.SetEventCallback({});
}
#endif

// UIContextを通して実際のFocus/Keyboard/Character/Clipboard配送を検証します。
void TestInputEventRouting()
{
    Raven::UIContext context;
    auto number = std::make_unique<Raven::UIInputNumber>();
    Raven::UIInputNumber* numberPtr = number.get();
    number->SetRange(-10.0, 10.0);
    number->SetValue(2.0);
    number->SetStep(0.5);
    std::string clipboard;
    number->SetClipboard([&clipboard]() { return clipboard; },
        [&clipboard](const std::string& text) { clipboard = text; });
    context.GetRootElement().AddChild(std::move(number));

    auto other = std::make_unique<Raven::UIInputText>();
    Raven::UIInputText* otherPtr = other.get();
    other->SetText("other");
    context.GetRootElement().AddChild(std::move(other));

    Raven::UIInputText* edit = &numberPtr->GetInputText();
    Check(context.SetFocus(edit), "focus numeric input");
    Check(context.GetFocusedElement() == edit, "numeric input focused");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::A, true)), "select all");
    Check(context.RouteCharacterEvent(static_cast<std::uint32_t>('-')), "type minus");
    Check(numberPtr->GetEditText() == "-", "incomplete numeric prefix");
    Check(context.RouteCharacterEvent(static_cast<std::uint32_t>('x')), "reject invalid character");
    Check(numberPtr->GetEditText() == "-", "invalid character unchanged");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Enter)), "commit invalid number");
    Check(numberPtr->GetEditText() == "2", "Enter restores committed value");

    Check(context.RouteKeyEvent(Press(Raven::UIKey::Up)), "step up routed");
    CheckNear("routed step up", static_cast<float>(numberPtr->GetValue()), 2.5f);
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Down)), "step down routed");
    CheckNear("routed step down", static_cast<float>(numberPtr->GetValue()), 2.0f);

    Check(context.RouteKeyEvent(Press(Raven::UIKey::A, true)), "select numeric value");
    clipboard = "4.5";
    Check(context.RouteKeyEvent(Press(Raven::UIKey::V, true)), "paste numeric value");
    Check(numberPtr->GetEditText() == "4.5", "numeric clipboard paste");
    clipboard = "invalid";
    Check(context.RouteKeyEvent(Press(Raven::UIKey::A, true)), "select pasted number");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::V, true)), "reject invalid paste");
    Check(numberPtr->GetEditText() == "4.5", "invalid paste is atomic");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Z, true)), "undo paste");
    Check(numberPtr->GetEditText() == "2", "undo paste restores text");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Y, true)), "redo paste");
    Check(numberPtr->GetEditText() == "4.5", "redo paste restores text");

    Check(context.RouteKeyEvent(Press(Raven::UIKey::A, true)), "select for copy");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::C, true)), "copy numeric value");
    Check(clipboard == "4.5", "clipboard copy");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::A, true)), "select for cut");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::X, true)), "cut numeric value");
    Check(numberPtr->GetEditText().empty(), "cut clears edit text");
    Check(context.SetFocus(otherPtr), "focus other widget");
    Check(numberPtr->GetEditText() == "4.5", "Focus Lost restores incomplete edit");
    Check(context.GetFocusedElement() == otherPtr, "focus transferred");
    Check(context.SetFocus(edit), "refocus numeric input");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::A, true)), "select before focus loss");
    Check(context.RouteCharacterEvent(static_cast<std::uint32_t>('-')), "type invalid prefix");
    context.ClearFocus();
    Check(context.GetFocusedElement() == nullptr, "focus cleared");
    Check(numberPtr->GetEditText() == "4.5", "ClearFocus commits number");
    Check(context.SetFocus(edit), "focus before outside click");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::A, true)), "select before outside click");
    Check(context.RouteCharacterEvent(static_cast<std::uint32_t>('-')), "incomplete before outside click");
    context.RouteMouseDown(Raven::math::Vec2(-100.0f, -100.0f), Raven::UIMouseButton::Left);
    Check(context.GetFocusedElement() == nullptr, "outside click clears focus");
    Check(numberPtr->GetEditText() == "4.5", "outside click commits number");
}
// Popupの開閉・Painter順・外側入力消費・Focus/Capture破棄をGPUなしで検証します。
void TestPopupRouting()
{
    Raven::UIContext context;
    auto behind = std::make_unique<Raven::UIButton>();
    behind->SetPosition(Raven::math::Vec2(10.0f, 10.0f));
    behind->SetSize(Raven::math::Vec2(120.0f, 80.0f));
    int behindClicks = 0;
    behind->SetOnClick([&behindClicks]() { ++behindClicks; });
    Raven::UIElement* behindPtr = context.GetRootElement().AddChild(std::move(behind));

    auto popup = std::make_unique<Raven::UIElement>();
    popup->SetPosition(Raven::math::Vec2(10.0f, 10.0f));
    popup->SetSize(Raven::math::Vec2(120.0f, 80.0f));
    auto item = std::make_unique<Raven::UIButton>();
    item->SetPosition(Raven::math::Vec2(5.0f, 5.0f));
    item->SetSize(Raven::math::Vec2(60.0f, 30.0f));
    item->SetFocusable(true);
    int itemClicks = 0;
    item->SetOnClick([&itemClicks]() { ++itemClicks; });
    Raven::UIButton* itemPtr = item.get();
    popup->AddChild(std::move(item));
    Raven::UIElement* popupPtr = context.AddPopup(std::move(popup));
    if (popupPtr == nullptr)
    {
        Check(false, "popup registered");
        return;
    }
    Check(context.OpenPopup(behindPtr) == false, "reject non-popup element");
    Check(context.OpenPopup(popupPtr), "open popup");
    Check(context.GetOpenPopup() == popupPtr, "open popup identity");
    Check(context.SetFocus(itemPtr), "focus popup item");
    context.RouteMouseDown(Raven::math::Vec2(20.0f, 20.0f), Raven::UIMouseButton::Left);
    context.RouteMouseUp(Raven::math::Vec2(20.0f, 20.0f), Raven::UIMouseButton::Left);
    Check(itemClicks == 1 && behindClicks == 0, "popup is topmost");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Escape)), "Escape closes popup");
    Check(context.GetOpenPopup() == nullptr && popupPtr->IsVisible() == false, "popup hidden");
    Check(context.GetFocusedElement() == nullptr, "popup focus cleared");

    Check(context.OpenPopup(popupPtr), "reopen popup");
    Check(context.CaptureMouse(itemPtr), "capture popup item");
    Check(context.RouteMouseDown(Raven::math::Vec2(200.0f, 200.0f), Raven::UIMouseButton::Left),
        "outside Down consumed");
    Check(context.HasMouseCapture() == false, "popup capture cancelled");
    Check(context.GetOpenPopup() == nullptr, "outside Down closes popup");
    context.RouteMouseUp(Raven::math::Vec2(200.0f, 200.0f), Raven::UIMouseButton::Left);
    Check(behindClicks == 0, "outside Down not forwarded");

    // Viewport右下のAnchorでは左へClampし、下側に収まらない場合は上へ反転します。
    auto anchor = std::make_unique<Raven::UIElement>();
    anchor->SetPosition(Raven::math::Vec2(170.0f, 130.0f));
    anchor->SetSize(Raven::math::Vec2(20.0f, 20.0f));
    Raven::UIElement* anchorPtr = context.GetRootElement().AddChild(std::move(anchor));
    context.BeginFrame(Raven::math::Vec2(200.0f, 160.0f));
    Check(context.OpenPopupAt(popupPtr, anchorPtr), "anchor popup opens");
    CheckNear("anchor right clamp", popupPtr->GetPosition().x, 80.0f);
    CheckNear("anchor above flip", popupPtr->GetPosition().y, 46.0f);
    context.ClosePopup();
    Check(context.OpenPopup(popupPtr), "reopen for detach");
    Check(context.GetRootElement().GetChildren().size() >= 2u, "popup layer attached");
    // Layerの所有権をContextが保持するため、通常のRoot Childを消してもPopupは生存します。
    Check(context.GetRootElement().RemoveChild(behindPtr), "remove ordinary child");
    Check(context.GetOpenPopup() == popupPtr, "popup survives ordinary removal");
    context.ClosePopup();
    context.ClosePopup();
}

// Editor Shortcutの所有者とPanel/Viewport単位のInteraction StateをGPUなしで検証します。
void TestEditorShortcutRouting()
{
    Raven::UIContext context;
    auto panel = std::make_unique<Raven::UIElement>();
    Raven::UIElement* panelPtr = panel.get();
    panel->SetPosition(Raven::math::Vec2(10.0f, 10.0f));
    panel->SetSize(Raven::math::Vec2(300.0f, 220.0f));
    panel->SetFocusable(true);

    auto viewport = std::make_unique<Raven::UIElement>();
    Raven::UIElement* viewportPtr = viewport.get();
    viewport->SetSize(Raven::math::Vec2(200.0f, 80.0f));
    viewport->SetFocusable(true);
    panel->AddChild(std::move(viewport));

    auto input = std::make_unique<Raven::UIInputText>();
    Raven::UIInputText* inputPtr = input.get();
    input->SetPosition(Raven::math::Vec2(0.0f, 100.0f));
    input->SetSize(Raven::math::Vec2(180.0f, 30.0f));
    panel->AddChild(std::move(input));
    context.GetRootElement().AddChild(std::move(panel));

    Raven::EditorShortcutRoutingContext routing;
    routing.Panel = panelPtr;
    routing.Viewport = viewportPtr;
    Check(Raven::ResolveEditorShortcutTarget(context, routing) ==
        Raven::EditorShortcutTarget::Global, "shortcut defaults to global");

    context.RouteMouseMove(Raven::math::Vec2(20.0f, 20.0f));
    Raven::UIInteractionState viewportState = context.GetInteractionState(viewportPtr);
    Check(viewportState.Hovered == true, "viewport subtree reports hover");
    Check(context.SetFocus(viewportPtr), "shortcut viewport focus");
    Check(context.CaptureMouse(viewportPtr), "shortcut viewport capture");
    viewportState = context.GetInteractionState(viewportPtr);
    Check(viewportState.Focused == true && viewportState.Captured == true &&
        viewportState.Active == true, "viewport reports focus active capture");
    const Raven::UIInteractionState panelState = context.GetInteractionState(panelPtr);
    Check(panelState.Focused == true && panelState.Captured == true,
        "panel aggregates descendant interaction");
    Check(Raven::ResolveEditorShortcutTarget(context, routing) ==
        Raven::EditorShortcutTarget::Viewport, "viewport owns focused shortcut");
    context.ReleaseMouseCapture(viewportPtr);

    Check(context.SetFocus(inputPtr), "shortcut text input focus");
    Check(context.IsTextInputFocused() == true, "text input intent exposed by core");
    Check(Raven::ResolveEditorShortcutTarget(context, routing) ==
        Raven::EditorShortcutTarget::TextInput, "text input precedes viewport and panel");

    auto popup = std::make_unique<Raven::UIElement>();
    popup->SetSize(Raven::math::Vec2(120.0f, 80.0f));
    Raven::UIElement* popupPtr = context.AddPopup(std::move(popup));
    Check(context.OpenPopup(popupPtr), "shortcut popup opens");
    Check(Raven::ResolveEditorShortcutTarget(context, routing) ==
        Raven::EditorShortcutTarget::Popup, "popup precedes text input");
    context.ClosePopup();

    context.ClearFocus();
    routing.GizmoActive = true;
    Check(Raven::ResolveEditorShortcutTarget(context, routing) ==
        Raven::EditorShortcutTarget::Gizmo, "gizmo precedes viewport panel global");
    routing.GizmoActive = false;
    Check(context.SetFocus(panelPtr), "shortcut panel focus");
    Check(Raven::ResolveEditorShortcutTarget(context, routing) ==
        Raven::EditorShortcutTarget::Panel, "focused panel owns shortcut");
    context.ClearFocus();

    Raven::UIElement detached;
    const Raven::UIInteractionState detachedState = context.GetInteractionState(&detached);
    Check(detachedState.Hovered == false && detachedState.Focused == false &&
        detachedState.Active == false && detachedState.Captured == false,
        "detached element has no interaction state");
}
// ComboBoxの選択変更、Keyboard操作、Popup経由のMouse選択を検証します。
void TestComboBox()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    auto combo = std::make_unique<Raven::UIComboBox>();
    combo->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    combo->SetOptions({ "Idle", "Walk", "Run" });
    int notifications = 0;
    combo->SetOnSelectionChanged([&notifications](std::size_t, const std::string&)
        {
            ++notifications;
        });
    Raven::UIComboBox* comboPtr = combo.get();
    context.GetRootElement().AddChild(std::move(combo));
    Check(comboPtr->GetSelectedIndex() == Raven::UIComboBox::NoSelection, "combo initial selection");
    Check(comboPtr->SetSelectedIndex(1u), "combo set selection");
    Check(comboPtr->GetSelectedText() == "Walk", "combo selected text");
    Check(comboPtr->SetSelectedIndex(1u), "combo same selection");
    Check(notifications == 1, "combo unchanged selection no notification");
    Check(comboPtr->SetSelectedIndex(10u) == false, "combo invalid index");
    Check(context.SetFocus(comboPtr), "combo focus");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Enter)), "combo keyboard open");
    Check(comboPtr->IsOpen(), "combo opened");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Down)), "combo next item");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Enter)), "combo keyboard select");
    Check(comboPtr->GetSelectedIndex() == 2u && comboPtr->IsOpen() == false,
        "combo keyboard selection");
    Check(notifications == 2, "combo keyboard notification");

    Check(comboPtr->Open(), "combo reopen");
    context.RouteMouseDown(Raven::math::Vec2(30.0f, 58.0f), Raven::UIMouseButton::Left);
    context.RouteMouseUp(Raven::math::Vec2(30.0f, 58.0f), Raven::UIMouseButton::Left);
    Check(comboPtr->GetSelectedIndex() == 0u && comboPtr->IsOpen() == false,
        "combo mouse selects first row");
    Check(notifications == 3, "combo mouse notification");
    Check(comboPtr->Open(), "combo open for Escape");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Escape)), "combo Escape");
    Check(comboPtr->IsOpen() == false, "combo Escape closed");
    comboPtr->SetOptions({ "Only" });
    Check(comboPtr->GetSelectedIndex() == Raven::UIComboBox::NoSelection,
        "combo options reset selection");
    Check(comboPtr->SetSelectedIndex(0u), "combo new options selection");
    Check(notifications == 4, "combo new selection notification");
    Check(context.GetRootElement().RemoveChild(comboPtr), "combo removal releases popup");
}
// TooltipのHover・入力透過・Popupとの排他・対象削除を検証します。
void TestTooltip()
{
    Raven::UIContext context;
    auto button = std::make_unique<Raven::UIButton>();
    button->SetPosition(Raven::math::Vec2(170.0f, 140.0f));
    button->SetSize(Raven::math::Vec2(30.0f, 20.0f));
    int clicks = 0;
    button->SetOnClick([&clicks]() { ++clicks; });
    Raven::UIElement* target = context.GetRootElement().AddChild(std::move(button));
    Check(context.SetTooltip(target, "Tooltip", nullptr, 0.0f), "tooltip registration");
    context.BeginFrame(Raven::math::Vec2(200.0f, 170.0f));
    context.RouteMouseMove(Raven::math::Vec2(180.0f, 150.0f));
    context.EndFrame();
    const Raven::UITooltip* tip = context.GetVisibleTooltip();
    if (tip == nullptr)
    {
        Check(false, "tooltip visible on hover");
        return;
    }
    Check(tip->GetText() == "Tooltip", "tooltip visible on hover");
    Check(tip->GetPosition().x + tip->GetSize().x <= 200.0f,
        "tooltip right viewport clamp");
    Check(tip->GetPosition().y + tip->GetSize().y <= 170.0f,
        "tooltip bottom viewport clamp");
    context.RouteMouseDown(Raven::math::Vec2(180.0f, 150.0f), Raven::UIMouseButton::Left);
    context.RouteMouseUp(Raven::math::Vec2(180.0f, 150.0f), Raven::UIMouseButton::Left);
    Check(clicks == 1, "tooltip does not block button click");
    Check(context.GetVisibleTooltip() == nullptr, "tooltip hidden on click");
    context.RouteMouseMove(Raven::math::Vec2(181.0f, 150.0f));
    Check(context.GetVisibleTooltip() != nullptr, "tooltip reappears after pointer move");
    auto popup = std::make_unique<Raven::UIElement>();
    popup->SetSize(Raven::math::Vec2(40.0f, 30.0f));
    Raven::UIElement* popupPtr = context.AddPopup(std::move(popup));
    Check(context.OpenPopup(popupPtr), "popup opens over tooltip");
    Check(context.GetVisibleTooltip() == nullptr, "popup suppresses tooltip");
    context.ClosePopup();
    context.RouteMouseMove(Raven::math::Vec2(0.0f, 0.0f));
    Check(context.GetVisibleTooltip() == nullptr, "tooltip hides on hover leave");
    Check(context.GetRootElement().RemoveChild(target), "tooltip target removed");
    Check(context.ClearTooltip(target) == false, "tooltip registration cleaned on removal");
}
// Phase 4: Popupを閉じる外側Clickが背後のButtonへ伝播しないことを検証します。
void TestPopupOutsideClickConsumption()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    auto behind = std::make_unique<Raven::UIButton>();
    behind->SetPosition(Raven::math::Vec2(150.0f, 10.0f));
    behind->SetSize(Raven::math::Vec2(80.0f, 40.0f));
    int clicks = 0;
    behind->SetOnClick([&clicks]() { ++clicks; });
    context.GetRootElement().AddChild(std::move(behind));

    auto popup = std::make_unique<Raven::UIElement>();
    popup->SetPosition(Raven::math::Vec2(10.0f, 10.0f));
    popup->SetSize(Raven::math::Vec2(100.0f, 60.0f));
    Raven::UIElement* popupPtr = context.AddPopup(std::move(popup));
    Check(context.OpenPopup(popupPtr), "outside click popup opens");
    Check(context.RouteMouseDown(Raven::math::Vec2(160.0f, 20.0f),
        Raven::UIMouseButton::Left), "outside click Down consumed");
    Check(context.GetOpenPopup() == nullptr, "outside click closes popup");
    context.RouteMouseUp(Raven::math::Vec2(160.0f, 20.0f), Raven::UIMouseButton::Left);
    Check(clicks == 0, "outside click does not activate underlying button");

    // Popupが閉じた後の通常Clickは妨げず、入力抑制が次の操作に残らないことも確認します。
    context.RouteMouseDown(Raven::math::Vec2(160.0f, 20.0f), Raven::UIMouseButton::Left);
    context.RouteMouseUp(Raven::math::Vec2(160.0f, 20.0f), Raven::UIMouseButton::Left);
    Check(clicks == 1, "normal click works after popup closes");
}

// Phase 4: ComboBoxの空状態、Keyboard端、選択肢更新時のPopup解放を検証します。
void TestComboBoxKeyboardBoundaries()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    auto combo = std::make_unique<Raven::UIComboBox>();
    Raven::UIComboBox* comboPtr = combo.get();
    context.GetRootElement().AddChild(std::move(combo));
    Check(context.SetFocus(comboPtr), "empty combo focus");
    Check(comboPtr->Open() == false, "empty combo cannot open");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Space)) == false,
        "empty combo does not consume Space");

    comboPtr->SetOptions({ "Idle", "Walk", "Run" });
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Space)), "combo Space opens");
    Check(comboPtr->IsOpen(), "combo Space opened popup");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::End)), "combo End");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Space)), "combo Space selects End");
    Check(comboPtr->GetSelectedIndex() == 2u, "combo End selects last");

    Check(context.RouteKeyEvent(Press(Raven::UIKey::Up)), "combo Up opens");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Down)), "combo Down wraps");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Enter)), "combo Enter selects wrapped");
    Check(comboPtr->GetSelectedIndex() == 0u, "combo Down wraps last to first");

    Check(comboPtr->Open(), "combo opens for Home");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::End)), "combo End again");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Home)), "combo Home");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Enter)), "combo Home selection");
    Check(comboPtr->GetSelectedIndex() == 0u, "combo Home selects first");

    Check(comboPtr->Open(), "combo opens before options update");
    comboPtr->SetOptions({ "Only" });
    Check(comboPtr->IsOpen() == false, "combo options update closes popup");
    Check(context.GetOpenPopup() == nullptr, "combo options update releases open popup");
    Check(comboPtr->GetSelectedIndex() == Raven::UIComboBox::NoSelection,
        "combo options update clears selection");
}

// Phase 4: Tooltipの待機中・再登録・Hover離脱を実時計Sleepなしで検証します。
void TestTooltipDelayAndReset()
{
    Raven::UIContext context;
    auto button = std::make_unique<Raven::UIButton>();
    button->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    button->SetSize(Raven::math::Vec2(80.0f, 30.0f));
    Raven::UIElement* target = context.GetRootElement().AddChild(std::move(button));
    Check(context.SetTooltip(target, "Delayed", nullptr, 3600.0f),
        "delayed tooltip registration");
    context.BeginFrame(Raven::math::Vec2(300.0f, 200.0f));
    context.RouteMouseMove(Raven::math::Vec2(30.0f, 30.0f));
    context.EndFrame();
    Check(context.GetVisibleTooltip() == nullptr, "tooltip hidden before delay");

    // Delay経過をSleepで待たず、同じHover対象を即時表示設定で再登録します。
    Check(context.SetTooltip(target, "Immediate", nullptr, 0.0f),
        "tooltip delay reset registration");
    context.BeginFrame(Raven::math::Vec2(300.0f, 200.0f));
    context.EndFrame();
    const Raven::UITooltip* tooltip = context.GetVisibleTooltip();
    Check(tooltip != nullptr && tooltip->GetText() == "Immediate",
        "tooltip re-registration shows updated text");
    context.RouteMouseMove(Raven::math::Vec2(200.0f, 150.0f));
    Check(context.GetVisibleTooltip() == nullptr, "tooltip hides after leaving target");
    Check(context.ClearTooltip(target), "tooltip registration cleared");
}

// TreeViewの所有権・展開・Scroll・Keyboard/Mouse経路をFont/GPUなしで検証します。
// 大きな階層でも末尾を描画でき、折り畳み時に選択とScrollが残留しないことを確認します。
void TestLargeTreeViewport()
{
    for (const std::uint64_t count : {1000u, 10000u})
    {
        Raven::UITreeView tree;
        tree.SetSize({240.0f, 96.0f});
        auto* root = tree.AddRoot(1u, "Root");
        Raven::UITreeNode* last = nullptr;
        for (std::uint64_t id = 2u; id <= count; ++id)
        {
            last = tree.AddNode(root, id, "Entity");
        }
        Check(last != nullptr && tree.Select(last), "large tree selects final row");
        tree.EnsureSelectedVisible();
        Check(tree.GetScrollOffset() > 0.0f, "large tree scrolls to final row");
        Raven::UIDrawList drawing;
        tree.BuildDrawList(drawing);
        Check(drawing.GetCommandCount() == 3u, "large tree draws final selection and scrollbar");
        Check(tree.SetExpanded(root, false) && tree.GetSelectedNode() == root,
            "large tree collapses to selected ancestor");
        drawing.Clear();
        tree.BuildDrawList(drawing);
        Check(tree.GetScrollOffset() == 0.0f && drawing.GetCommandCount() == 1u,
            "collapsed large tree draws only selected root");
        std::size_t reads = 0u;
        Raven::UITable table;
        table.SetSize({240.0f, 96.0f});
        Check(table.AddColumn("Entity", 120.0f), "large table column");
        Check(table.SetDataSource([count]() { return static_cast<std::size_t>(count); },
            [&reads](std::size_t, std::size_t) { ++reads; return std::string("Entity"); }),
            "large table provider");
        Check(table.SelectRow(static_cast<std::size_t>(count - 1u)), "large table selects final row");
        table.SetScrollOffset(table.GetMaxScrollOffset());
        drawing.Clear();
        table.BuildDrawList(drawing);
        const auto range = table.GetVisibleRowRange();
        Check(range.second == count && range.first > 0u &&
            reads == range.second - range.first && reads < 10u,
            "large table fetches only visible rows at scroll end");
    }
}

void TestTreeView()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    auto tree = std::make_unique<Raven::UITreeView>();
    tree->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    tree->SetSize(Raven::math::Vec2(200.0f, 48.0f));
    Raven::UITreeView* view = tree.get();
    Raven::UITreeNode* root = tree->AddRoot(1u, "Scene");
    Raven::UITreeNode* child = tree->AddNode(root, 2u, "Player");
    Raven::UITreeNode* leaf = tree->AddNode(child, 3u, "Mesh");
    Raven::UITreeNode* sibling = tree->AddRoot(4u, "Environment");
    Check(root != nullptr && child != nullptr && leaf != nullptr && sibling != nullptr, "tree nodes added");
    Check(tree->AddRoot(2u, "duplicate") == nullptr, "tree rejects duplicate id");
    Raven::UITreeNode external;
    Check(tree->AddNode(&external, 5u, "foreign") == nullptr, "tree rejects foreign parent");
    Check(tree->FindNode(3u) == leaf, "tree find nested node");
    int selections = 0;
    int expansions = 0;
    tree->SetOnSelectionChanged([&selections](std::uint64_t) { ++selections; });
    tree->SetOnExpansionChanged([&expansions](std::uint64_t, bool) { ++expansions; });
    context.GetRootElement().AddChild(std::move(tree));
    Check(view->Select(leaf), "tree select leaf");
    CheckNear("tree selected row visible", view->GetScrollOffset(), 24.0f);
    Check(view->Select(leaf), "tree select same leaf");
    Check(selections == 1, "tree unchanged selection no callback");
    Check(view->SetExpanded(root, false), "tree collapse root");
    Check(view->GetSelectedNode() == root, "tree collapse selects visible ancestor");
    CheckNear("tree collapsed range", view->GetMaxScrollOffset(), 0.0f);
    Check(expansions == 1, "tree collapse callback");
    Check(view->SetExpanded(root, true), "tree expand root");
    Check(view->SetExpanded(child, false), "tree collapse child");
    CheckNear("tree collapsed child range", view->GetMaxScrollOffset(), 24.0f);
    Check(view->SetExpanded(child, true), "tree expand child");
    CheckNear("tree expanded range", view->GetMaxScrollOffset(), 48.0f);
    view->SetScrollOffset(1000.0f);
    CheckNear("tree scroll max clamp", view->GetScrollOffset(), 48.0f);
    view->SetScrollOffset(-10.0f);
    CheckNear("tree scroll min clamp", view->GetScrollOffset(), 0.0f);
    Check(context.SetFocus(view), "tree focus");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Down)), "tree key down");
    Check(view->GetSelectedNode() == child, "tree keyboard next row");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Down)), "tree key down to leaf");
    Check(view->GetSelectedNode() == leaf, "tree keyboard leaf");
    CheckNear("tree keyboard ensure visible", view->GetScrollOffset(), 24.0f);
    Check(context.RouteMouseScroll(Raven::math::Vec2(30.0f, 30.0f),
        Raven::math::Vec2(0.0f, -1.0f)), "tree wheel scroll");
    CheckNear("tree wheel clamp", view->GetScrollOffset(), 48.0f);
    Check(context.RouteMouseDown(Raven::math::Vec2(60.0f, 32.0f),
        Raven::UIMouseButton::Left), "tree mouse selects scrolled row");
    Check(view->GetSelectedNode() == leaf, "tree scroll-aware hit test");
    context.RouteMouseUp(Raven::math::Vec2(60.0f, 32.0f), Raven::UIMouseButton::Left);
    Check(view->IsScrollBarVisible(), "tree scrollbar visible on overflow");
    view->SetScrollOffset(0.0f);
    Check(context.RouteMouseDown(Raven::math::Vec2(215.0f, 60.0f),
        Raven::UIMouseButton::Left), "tree scrollbar track click");
    CheckNear("tree track page scroll", view->GetScrollOffset(), 48.0f);
    context.RouteMouseUp(Raven::math::Vec2(215.0f, 60.0f), Raven::UIMouseButton::Left);
    view->SetScrollOffset(0.0f);
    Check(context.RouteMouseDown(Raven::math::Vec2(215.0f, 24.0f),
        Raven::UIMouseButton::Left), "tree scrollbar thumb down");
    Check(context.HasMouseCapture(view), "tree scrollbar capture");
    context.RouteMouseMove(Raven::math::Vec2(215.0f, 60.0f));
    CheckNear("tree scrollbar drag", view->GetScrollOffset(), 48.0f);
    context.RouteMouseUp(Raven::math::Vec2(215.0f, 60.0f), Raven::UIMouseButton::Left);
    Check(context.HasMouseCapture(view) == false, "tree scrollbar releases capture");
    view->SetExpanded(root, false);
    Check(view->IsScrollBarVisible() == false, "tree scrollbar hidden without overflow");
    view->Clear();
    Check(view->GetSelectedNode() == nullptr, "tree clear selection");
    Check(view->FindNode(1u) == nullptr, "tree clear nodes");
    CheckNear("tree clear scroll", view->GetScrollOffset(), 0.0f);
}
// Tableの列数検証・単一選択・Keyboard・ScrollをGPUなしで確認します。
void TestTable()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    auto table = std::make_unique<Raven::UITable>();
    table->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    table->SetSize(Raven::math::Vec2(200.0f, 76.0f));
    Raven::UITable* view = table.get();
    Check(table->AddColumn("Name", 100.0f), "table first column");
    Check(table->AddColumn("Type", 100.0f), "table second column");
    Check(table->AddColumn("Invalid", -1.0f) == false, "table invalid width");
    Check(table->AddRow({ "Only one" }) == false, "table rejects invalid cell count");
    Check(table->AddRow({ "A", "Mesh" }), "table first row");
    Check(table->AddRow({ "B", "Light" }), "table second row");
    Check(table->AddRow({ "C", "Camera" }), "table third row");
    Check(table->GetRows().size() == 3u, "table row count");
    int notifications = 0;
    table->SetOnSelectionChanged([&notifications](std::size_t) { ++notifications; });
    context.GetRootElement().AddChild(std::move(table));
    CheckNear("table scroll range", view->GetMaxScrollOffset(), 24.0f);
    Check(view->GetVisibleRowRange().first == 0u &&
        view->GetVisibleRowRange().second == 2u, "table initial visible row range");
    view->SetScrollOffset(24.0f);
    Check(view->GetVisibleRowRange().first == 1u &&
        view->GetVisibleRowRange().second == 3u, "table scrolled visible row range");
    view->SetScrollOffset(0.0f);
    Check(view->SelectRow(2u), "table select last");
    CheckNear("table ensure selected visible", view->GetScrollOffset(), 24.0f);
    Check(view->SelectRow(2u), "table repeat selection");
    Check(notifications == 1, "table repeat selection no callback");
    Check(view->SelectRow(3u) == false, "table invalid selection");
    Check(context.SetFocus(view), "table focus");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Home)), "table home");
    Check(view->GetSelectedIndex() == 0u, "table first selected");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::End)), "table end");
    Check(view->GetSelectedIndex() == 2u, "table last selected");
    view->SetScrollOffset(0.0f);
    Check(context.RouteMouseScroll(Raven::math::Vec2(30.0f, 60.0f),
        Raven::math::Vec2(0.0f, -1.0f)), "table wheel");
    CheckNear("table wheel clamp", view->GetScrollOffset(), 24.0f);
    Check(context.RouteMouseDown(Raven::math::Vec2(30.0f, 55.0f),
        Raven::UIMouseButton::Left), "table click scrolled row");
    Check(view->GetSelectedIndex() == 1u, "table scroll-aware hit test");
    context.RouteMouseUp(Raven::math::Vec2(30.0f, 55.0f), Raven::UIMouseButton::Left);
    Check(view->SetColumnWidth(0u, 150.0f), "table set column width");
    CheckNear("table resized width", view->GetColumns()[0u].Width, 150.0f);
    Check(view->SetColumnWidth(0u, 10.0f) == false, "table reject too narrow");
    Check(view->SetColumnWidth(2u, 100.0f) == false, "table reject missing column");
    Check(context.RouteMouseDown(Raven::math::Vec2(170.0f, 30.0f),
        Raven::UIMouseButton::Left), "table resize header down");
    Check(context.HasMouseCapture(view), "table resize capture");
    context.RouteMouseMove(Raven::math::Vec2(190.0f, 30.0f));
    CheckNear("table drag resized width", view->GetColumns()[0u].Width, 170.0f);
    context.RouteMouseUp(Raven::math::Vec2(190.0f, 30.0f), Raven::UIMouseButton::Left);
    Check(context.HasMouseCapture(view) == false, "table resize capture released");
    Check(view->IsScrollBarVisible(), "table scrollbar overflow visible");
    // 列幅変更で横Scrollbarも表示されるため、Body高は10px縮み、縦Scroll範囲は34pxになります。
    view->SetScrollOffset(0.0f);
    Check(context.RouteMouseDown(Raven::math::Vec2(215.0f, 88.0f),
        Raven::UIMouseButton::Left), "table scrollbar track down");
    CheckNear("table scrollbar page", view->GetScrollOffset(), 34.0f);
    context.RouteMouseUp(Raven::math::Vec2(215.0f, 88.0f), Raven::UIMouseButton::Left);
    view->SetScrollOffset(0.0f);
    Check(context.RouteMouseDown(Raven::math::Vec2(215.0f, 52.0f),
        Raven::UIMouseButton::Left), "table scrollbar thumb down");
    Check(context.HasMouseCapture(view), "table scrollbar capture");
    context.RouteMouseMove(Raven::math::Vec2(215.0f, 80.0f));
    CheckNear("table scrollbar drag", view->GetScrollOffset(), 34.0f);
    context.RouteMouseUp(Raven::math::Vec2(215.0f, 80.0f), Raven::UIMouseButton::Left);
    Check(context.HasMouseCapture(view) == false, "table scrollbar release");
    view->Clear();
    Check(view->GetColumns().empty() && view->GetRows().empty(), "table clear data");
    Check(view->GetSelectedIndex() == Raven::UITable::NoSelection, "table clear selection");
    Check(view->AddColumn("Wide", 260.0f), "table horizontal wide column");
    Check(view->AddColumn("Other", 100.0f), "table horizontal second column");
    Check(view->AddRow({ "Wide cell", "Value" }), "table horizontal first row");
    Check(view->AddRow({ "Another", "Value" }), "table horizontal second row");
    Check(view->IsHorizontalScrollBarVisible(), "table horizontal scrollbar visible");
    // 横ScrollbarでBodyが縮んで縦Scrollbarも現れ、横の実表示幅は190pxになります。
    CheckNear("table horizontal max", view->GetMaxHorizontalOffset(), 170.0f);
    view->SetHorizontalOffset(1000.0f);
    CheckNear("table horizontal clamp", view->GetHorizontalOffset(), 170.0f);
    view->SetHorizontalOffset(0.0f);
    Check(context.RouteMouseScroll(Raven::math::Vec2(30.0f, 60.0f),
        Raven::math::Vec2(-1.0f, 0.0f)), "table horizontal wheel");
    CheckNear("table horizontal wheel offset", view->GetHorizontalOffset(), 48.0f);
    view->SetHorizontalOffset(0.0f);
    Check(context.RouteMouseDown(Raven::math::Vec2(180.0f, 91.0f),
        Raven::UIMouseButton::Left), "table horizontal track click");
    CheckNear("table horizontal track page", view->GetHorizontalOffset(), 170.0f);
    context.RouteMouseUp(Raven::math::Vec2(180.0f, 91.0f), Raven::UIMouseButton::Left);
    view->SetHorizontalOffset(0.0f);
    Check(context.RouteMouseDown(Raven::math::Vec2(40.0f, 91.0f),
        Raven::UIMouseButton::Left), "table horizontal thumb down");
    Check(context.HasMouseCapture(view), "table horizontal capture");
    context.RouteMouseMove(Raven::math::Vec2(130.0f, 91.0f));
    Check(view->GetHorizontalOffset() > 0.0f, "table horizontal thumb drag");
    context.RouteMouseUp(Raven::math::Vec2(130.0f, 91.0f), Raven::UIMouseButton::Left);
    Check(context.HasMouseCapture(view) == false, "table horizontal release");
    view->Clear();
    CheckNear("table horizontal clear", view->GetHorizontalOffset(), 0.0f);
    Check(view->GetVisibleRowRange().first == 0u &&
        view->GetVisibleRowRange().second == 0u, "table empty visible range");
    // 10,000行でも可視範囲はViewport内の数行だけになります。
    Check(view->AddColumn("Index", 100.0f), "table bulk column");
    for (std::size_t i = 0u; i < 10000u; ++i)
    {
        Check(view->AddRow({ std::to_string(i) }), "table bulk row");
    }
    view->SetScrollOffset(view->GetMaxScrollOffset());
    const auto visible = view->GetVisibleRowRange();
    Check(visible.second == 10000u, "table bulk last row visible");
    Check(visible.second - visible.first <= 3u, "table bulk bounded visible rows");
    // 外部モデルは全行の文字列をTableに保持せず、表示セルだけを問い合わせます。
    std::size_t externalCount = 1000000u;
    std::size_t cellQueries = 0u;
    Check(view->SetDataSource([&externalCount]() { return externalCount; },
        [&cellQueries](std::size_t row, std::size_t column)
        {
            ++cellQueries;
            return std::to_string(row) + ":" + std::to_string(column);
        }), "table set external model");
    Check(view->GetColumns().size() == 1u, "table external keeps columns");
    Check(view->GetRows().empty(), "table external does not copy rows");
    Check(view->GetRowCount() == 1000000u, "table external count");
    Check(view->AddRow({ "invalid" }) == false, "table external rejects internal rows");
    view->SetScrollOffset(view->GetMaxScrollOffset());
    const auto externalVisible = view->GetVisibleRowRange();
    Check(externalVisible.second == externalCount, "table external last visible");
    Check(externalVisible.second - externalVisible.first <= 3u, "table external bounded visible");
    Check(cellQueries == 0u, "table external no eager cell requests");
    // 100万行の論理データでも、Frame構築は可視セルとTable装飾だけに制限します。
    // Debug/CI環境の揺らぎを許容しつつ、全行走査へ退行した場合は50ms上限で検出します。
    const auto frameStart = std::chrono::steady_clock::now();
    context.EndFrame();
    const auto frameMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - frameStart).count();
    Check(frameMilliseconds <= 50, "table external frame CPU budget");
    Check(cellQueries <= 3u, "table external bounded cell requests");
    Check(context.GetDrawList().GetCommandCount() <= 8u,
        "table external bounded draw commands");
    Check(view->SelectRow(externalCount - 1u), "table external select last");
    externalCount = 2u;
    view->NotifyDataSourceChanged();
    Check(view->GetSelectedIndex() == Raven::UITable::NoSelection,
        "table external invalid selection cleared");
    CheckNear("table external scroll clamped", view->GetScrollOffset(), 0.0f);
    view->ClearDataSource();
    Check(view->HasDataSource() == false, "table external detached");
    Check(view->GetColumns().size() == 1u, "table external detach keeps columns");
    Check(view->AddRow({ "local" }), "table local rows restored");
}
void TestMenuBarKeyboardAndLifetime()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(640.0f, 480.0f));
    auto bar = std::make_unique<Raven::UIMenuBar>();
    bar->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    bar->SetSize(Raven::math::Vec2(200.0f, 34.0f));
    const std::size_t file = bar->AddMenu("File");
    const std::size_t edit = bar->AddMenu("Edit");
    int newCount = 0;
    int saveCount = 0;
    int undoCount = 0;
    Check(bar->AddItem(file, "New", [&newCount]() { ++newCount; }), "menu add new");
    Check(bar->AddItem(file, "Save", [&saveCount]() { ++saveCount; }), "menu add save");
    Check(bar->AddItem(edit, "Undo", [&undoCount]() { ++undoCount; }), "menu add undo");
    Raven::UIMenuBar* ptr = bar.get();
    context.GetRootElement().AddChild(std::move(bar));

    Check(ptr->ToggleMenu(file), "menu opens");
    Raven::UIElement* firstPopup = context.GetOpenPopup();
    Check(firstPopup != nullptr, "menu popup registered");
    Check(context.GetFocusedElement() == firstPopup->GetChildren()[0].get(),
        "menu first item focused");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Down)), "menu down");
    Check(context.GetFocusedElement() == firstPopup->GetChildren()[1].get(),
        "menu down focuses second");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Enter)), "menu enter");
    Check(saveCount == 1 && context.GetOpenPopup() == nullptr,
        "menu enter invokes callback and closes");

    Check(ptr->ToggleMenu(file), "menu reopen");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Right)), "menu right");
    Raven::UIElement* editPopup = context.GetOpenPopup();
    Check(editPopup != nullptr && editPopup != firstPopup, "menu switched to edit");
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Enter)), "menu edit enter");
    Check(undoCount == 1, "menu edit callback");

    Check(ptr->ToggleMenu(file), "menu open before detach");
    Check(context.GetOpenPopup() != nullptr, "menu popup active before detach");
    Check(context.GetRootElement().RemoveChild(ptr), "menu detach");
    Check(context.GetOpenPopup() == nullptr, "menu popup removed on detach");
    context.EndFrame();
}

void TestCollapsibleSectionVisibility()
{
    Raven::UIContext context;
    auto section = std::make_unique<Raven::UICollapsibleSection>();
    Raven::UICollapsibleSection* ptr = section.get();
    context.GetRootElement().AddChild(std::move(section));
    Check(ptr->IsExpanded(), "section initially expanded");
    Check(ptr->GetContent()->IsVisible(), "section content visible");
    ptr->SetExpanded(false);
    Check(ptr->IsExpanded() == false, "section collapsed");
    Check(ptr->GetContent()->IsVisible() == false, "section content hidden");
    ptr->SetExpanded(true);
    Check(ptr->GetContent()->IsVisible(), "section content restored");
}

} // namespace

namespace
{
// Drag & DropのCapture・閾値・Drop先・CancelをGPUなしで検証します。
class DragProbe final : public Raven::UIElement
{
public:
    int Begins = 0;
    int Drops = 0;
    int Cancels = 0;
    int Ends = 0;
    int Ups = 0;
    bool Accept = false;
    bool RemoveSourceOnDrop = false;
    bool RemoveSelfOnOver = false;
    std::string LastData;

protected:
    void OnMouseEvent(Raven::UIMouseEvent& event) override
    {
        if (event.Type == Raven::UIMouseEventType::Up)
        {
            ++Ups;
        }
    }

    bool OnDragDropEvent(Raven::UIDragDropEvent& event) override
    {
        if (event.Type == Raven::UIDragDropEventType::Over && RemoveSelfOnOver == true)
        {
            GetParent()->RemoveChild(this);
            return false;
        }
        if (event.Type == Raven::UIDragDropEventType::Begin) { ++Begins; }
        if (event.Type == Raven::UIDragDropEventType::Cancel) { ++Cancels; }
        if (event.Type == Raven::UIDragDropEventType::End) { ++Ends; }
        if (event.Type == Raven::UIDragDropEventType::Drop)
        {
            ++Drops;
            LastData = event.Payload->Data;
            if (RemoveSourceOnDrop == true && event.Source != nullptr)
            {
                event.Source->GetParent()->RemoveChild(event.Source);
            }
        }
        return Accept && event.Type == Raven::UIDragDropEventType::Over;
    }
};

void TestTreeViewDragDrop()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    auto tree = std::make_unique<Raven::UITreeView>();
    tree->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    tree->SetSize(Raven::math::Vec2(200.0f, 120.0f));
    tree->SetNodeDragDropEnabled(true);
    Raven::UITreeView* view = tree.get();
    Raven::UITreeNode* root = tree->AddRoot(1u, "Root");
    Raven::UITreeNode* child = tree->AddNode(root, 2u, "Child");
    Raven::UITreeNode* destination = tree->AddRoot(3u, "Destination");
    std::uint64_t moved = 0u;
    std::uint64_t parent = 0u;
    tree->SetOnNodeDropped([&](std::uint64_t source, std::uint64_t target)
    {
        moved = source;
        parent = target;
    });
    context.GetRootElement().AddChild(std::move(tree));
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 56.0f), Raven::UIMouseButton::Left);
    Check(context.HasPendingDrag(), "tree node reserves drag on down");
    Check(context.GetDragPreviewText() == "Child", "tree drag preview uses node name");
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 80.0f));
    Check(context.IsDragging() && context.GetDropTarget() == view, "tree accepts sibling root");
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 80.0f), Raven::UIMouseButton::Left);
    Check(child->Parent == destination && moved == 2u && parent == 3u, "tree reparents node on drop");
    Check(context.HasMouseCapture() == false, "tree drop releases capture");
    Check(context.GetDragPreviewText().empty(), "tree drop clears preview");
    // 親を子へDropしても循環を作らないことを検証します。
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 56.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 80.0f));
    Check(context.GetDropTarget() == nullptr, "tree rejects descendant target");
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 80.0f), Raven::UIMouseButton::Left);
    Check(destination->Parent == nullptr, "tree cycle guard keeps root");

    // ChildをDestinationの前へ移すとRoot直下へ戻ります。
    Raven::UITreeView::DropPlacement placement = Raven::UITreeView::DropPlacement::Child;
    view->SetOnNodePlaced([&](std::uint64_t, std::uint64_t, Raven::UITreeView::DropPlacement value)
    {
        placement = value;
    });
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 80.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 45.0f));
    Check(context.GetDropTarget() == view, "tree accepts before insertion");
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 45.0f), Raven::UIMouseButton::Left);
    Check(child->Parent == nullptr && placement == Raven::UITreeView::DropPlacement::Before,
        "tree inserts before root");
    Check(view->FindNode(2u) == child, "tree preserves moved node identity");
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 56.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 90.0f));
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 90.0f), Raven::UIMouseButton::Left);
    Check(placement == Raven::UITreeView::DropPlacement::After &&
        child->Parent == nullptr, "tree inserts after root");
}

void TestTreeViewCrossDrop()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(600.0f, 300.0f));
    auto left = std::make_unique<Raven::UITreeView>();
    auto right = std::make_unique<Raven::UITreeView>();
    Raven::UITreeView* sourceView = left.get();
    Raven::UITreeView* targetView = right.get();
    left->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    left->SetSize(Raven::math::Vec2(200.0f, 100.0f));
    right->SetPosition(Raven::math::Vec2(260.0f, 20.0f));
    right->SetSize(Raven::math::Vec2(200.0f, 100.0f));
    left->SetNodeDragDropEnabled(true);
    right->SetNodeDragDropEnabled(true);
    Raven::UITreeNode* moved = left->AddRoot(10u, "Moved");
    Raven::UITreeNode* nested = left->AddNode(moved, 11u, "Nested");
    Raven::UITreeNode* target = right->AddRoot(20u, "Target");
    right->AddRoot(11u, "Collision");
    context.GetRootElement().AddChild(std::move(left));
    context.GetRootElement().AddChild(std::move(right));

    context.RouteMouseDown(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(300.0f, 32.0f));
    Check(context.GetDropTarget() == nullptr, "external tree drop disabled by default");
    context.RouteMouseUp(Raven::math::Vec2(300.0f, 32.0f), Raven::UIMouseButton::Left);
    targetView->SetExternalNodeDropEnabled(true);
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(300.0f, 32.0f));
    Check(context.GetDropTarget() == nullptr, "external subtree id collision rejected");
    context.RouteMouseUp(Raven::math::Vec2(300.0f, 32.0f), Raven::UIMouseButton::Left);

    targetView->Clear();
    target = targetView->AddRoot(20u, "Target");
    Check(sourceView->Select(nested), "external source selects nested node");
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(300.0f, 32.0f));
    Check(context.GetDropTarget() == targetView, "external tree accepts node");
    context.RouteMouseUp(Raven::math::Vec2(300.0f, 32.0f), Raven::UIMouseButton::Left);
    Check(sourceView->FindNode(10u) == nullptr && targetView->FindNode(10u) == moved,
        "external tree transfers node ownership");
    Check(moved->Parent == target && targetView->FindNode(11u) == nested,
        "external tree preserves subtree");
    Check(sourceView->GetSelectedNode() == nullptr, "external tree clears moved selection");
}

void TestTreeViewEmptyAreaDrop()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(600.0f, 300.0f));
    auto left = std::make_unique<Raven::UITreeView>();
    auto right = std::make_unique<Raven::UITreeView>();
    Raven::UITreeView* sourceView = left.get();
    Raven::UITreeView* targetView = right.get();
    left->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    left->SetSize(Raven::math::Vec2(200.0f, 120.0f));
    right->SetPosition(Raven::math::Vec2(260.0f, 20.0f));
    right->SetSize(Raven::math::Vec2(200.0f, 120.0f));
    left->SetNodeDragDropEnabled(true);
    right->SetNodeDragDropEnabled(true);
    right->SetExternalNodeDropEnabled(true);
    Raven::UITreeNode* moved = left->AddRoot(100u, "Moved");
    Raven::UITreeNode* child = left->AddNode(moved, 101u, "Child");
    std::uint64_t targetId = 999u;
    Raven::UITreeView::DropPlacement placement = Raven::UITreeView::DropPlacement::Child;
    right->SetOnNodePlaced([&](std::uint64_t, std::uint64_t target,
        Raven::UITreeView::DropPlacement value)
    {
        targetId = target;
        placement = value;
    });
    context.GetRootElement().AddChild(std::move(left));
    context.GetRootElement().AddChild(std::move(right));

    context.RouteMouseDown(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(300.0f, 60.0f));
    Check(context.GetDropTarget() == targetView, "empty tree accepts external root");
    context.EndFrame();
    // 空TreeのRootEnd線はViewport上端の外へ半分消えないよう内側に描画します。
    bool hasVisibleRootEndLine = false;
    for (const auto& command : context.GetDrawList().GetCommands())
    {
        if (command.Type == Raven::UIDrawCommandType::SolidRect &&
            std::abs(command.Color.y - 0.90f) < 0.001f &&
            std::abs(command.Rect.Min.x - 260.0f) < 0.001f &&
            command.Rect.Min.y >= 20.0f && command.Rect.Max.y <= 140.0f)
        {
            hasVisibleRootEndLine = true;
        }
    }
    Check(hasVisibleRootEndLine, "empty tree root end line stays inside viewport");
    context.RouteMouseUp(Raven::math::Vec2(300.0f, 60.0f), Raven::UIMouseButton::Left);
    Check(sourceView->FindNode(100u) == nullptr && targetView->FindNode(100u) == moved,
        "empty tree receives subtree");
    Check(targetView->FindNode(101u) == child && moved->Parent == nullptr,
        "empty tree preserves descendants");
    Check(targetId == 0u && placement == Raven::UITreeView::DropPlacement::RootEnd,
        "empty tree reports root end placement");

    // 既存Rootより下の空白も、子への移動ではなくRoot末尾への移動になります。
    Raven::UITreeNode* another = sourceView->AddRoot(102u, "Another");
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(300.0f, 90.0f));
    Check(context.GetDropTarget() == targetView, "tree blank area accepts root append");
    context.RouteMouseUp(Raven::math::Vec2(300.0f, 90.0f), Raven::UIMouseButton::Left);
    Check(targetView->FindNode(102u) == another && another->Parent == nullptr,
        "blank area appends another root");
}

void TestTreeViewDragAutoScroll()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    auto tree = std::make_unique<Raven::UITreeView>();
    Raven::UITreeView* view = tree.get();
    tree->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    tree->SetSize(Raven::math::Vec2(200.0f, 96.0f));
    tree->SetNodeDragDropEnabled(true);
    tree->SetDragAutoScrollStep(24.0f);
    tree->AddRoot(1u, "First");
    for (std::uint64_t id = 2u; id <= 12u; ++id)
    {
        tree->AddRoot(id, "Row");
    }
    context.GetRootElement().AddChild(std::move(tree));
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 106.0f));
    Check(view->GetScrollOffset() == 24.0f, "drag bottom edge scrolls down");
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 106.0f));
    Check(view->GetScrollOffset() == 48.0f, "drag edge scrolls on subsequent move");
    context.TickDrag(0.1f);
    Check(view->GetScrollOffset() == 72.0f, "stationary drag scrolls by elapsed time");
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 24.0f));
    Check(view->GetScrollOffset() == 48.0f, "drag top edge scrolls up");
    view->SetDragAutoScrollEnabled(false);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 106.0f));
    Check(view->GetScrollOffset() == 48.0f, "disabled drag auto scroll keeps offset");
    context.TickDrag(0.1f);
    Check(view->GetScrollOffset() == 48.0f, "disabled stationary drag keeps offset");
    context.CancelDrag();
}

void TestTreeViewNoOpDrop()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    auto tree = std::make_unique<Raven::UITreeView>();
    Raven::UITreeView* view = tree.get();
    tree->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    tree->SetSize(Raven::math::Vec2(200.0f, 120.0f));
    tree->SetNodeDragDropEnabled(true);
    Raven::UITreeNode* first = tree->AddRoot(1u, "First");
    Raven::UITreeNode* second = tree->AddRoot(2u, "Second");
    Raven::UITreeNode* last = tree->AddRoot(3u, "Last");
    int drops = 0;
    tree->SetOnNodePlaced([&](std::uint64_t, std::uint64_t, Raven::UITreeView::DropPlacement)
    {
        ++drops;
    });
    context.GetRootElement().AddChild(std::move(tree));

    // FirstをSecondの直前へDropしても既存順序は変わりません。
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 45.0f));
    Check(context.GetDropTarget() == nullptr, "before adjacent node is no-op");
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 45.0f), Raven::UIMouseButton::Left);
    // SecondをFirstの直後へDropしても既存順序は変わりません。
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 56.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 38.0f));
    Check(context.GetDropTarget() == nullptr, "after adjacent node is no-op");
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 38.0f), Raven::UIMouseButton::Left);
    // 最後のRootを空白へDropしても無変更です。
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 80.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 110.0f));
    Check(context.GetDropTarget() == nullptr, "last root to root end is no-op");
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 110.0f), Raven::UIMouseButton::Left);
    Check(drops == 0 && view->FindNode(1u) == first &&
        view->FindNode(2u) == second && view->FindNode(3u) == last,
        "no-op drops preserve identity without callbacks");
}

void TestTreeViewLastChildNoOpDrop()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    auto tree = std::make_unique<Raven::UITreeView>();
    Raven::UITreeView* view = tree.get();
    tree->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    tree->SetSize(Raven::math::Vec2(200.0f, 150.0f));
    tree->SetNodeDragDropEnabled(true);
    Raven::UITreeNode* parent = tree->AddRoot(1u, "Parent");
    Raven::UITreeNode* first = tree->AddNode(parent, 2u, "First");
    Raven::UITreeNode* last = tree->AddNode(parent, 3u, "Last");
    int drops = 0;
    tree->SetOnNodePlaced([&](std::uint64_t, std::uint64_t, Raven::UITreeView::DropPlacement)
    {
        ++drops;
    });
    context.GetRootElement().AddChild(std::move(tree));

    // 末尾Childを親の中央へDropしても、子リスト末尾のままです。
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 80.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 32.0f));
    Check(context.GetDropTarget() == nullptr, "last child to parent child position is no-op");
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    Check(drops == 0 && view->FindNode(2u) == first && view->FindNode(3u) == last &&
        parent->Children.size() == 2u && parent->Children.back().get() == last,
        "last child no-op preserves child order and skips callbacks");

    // 先頭Childを親へDropする場合は実際に末尾へ移動するため受け入れます。
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 56.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 32.0f));
    Check(context.GetDropTarget() == view, "first child to parent is actual reorder");
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    Check(drops == 1 && parent->Children.back().get() == first,
        "first child moves to end and invokes callback");
}

void TestTreeViewDragAutoExpand()
{
    Raven::UIContext context;
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    auto tree = std::make_unique<Raven::UITreeView>();
    Raven::UITreeView* view = tree.get();
    tree->SetPosition(Raven::math::Vec2(20.0f, 20.0f));
    tree->SetSize(Raven::math::Vec2(200.0f, 150.0f));
    tree->SetNodeDragDropEnabled(true);
    tree->SetDragAutoExpandDelay(0.5f);
    Raven::UITreeNode* source = tree->AddRoot(1u, "Source");
    Raven::UITreeNode* target = tree->AddRoot(2u, "Collapsed");
    Raven::UITreeNode* child = tree->AddNode(target, 3u, "Child");
    tree->SetExpanded(target, false);
    int expansions = 0;
    tree->SetOnExpansionChanged([&](std::uint64_t id, bool expanded)
    {
        if (id == 2u && expanded == true)
        {
            ++expansions;
        }
    });
    context.GetRootElement().AddChild(std::move(tree));

    context.RouteMouseDown(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 56.0f));
    Check(context.GetDropTarget() == view && target->Expanded == false,
        "collapsed node accepts drag without immediate expansion");
    context.TickDrag(0.3f);
    Check(target->Expanded == false, "hover shorter than delay keeps node collapsed");
    context.TickDrag(0.2f);
    Check(target->Expanded == true && expansions == 1 && view->FindNode(3u) == child,
        "stationary drag expands collapsed node once");
    context.TickDrag(0.5f);
    Check(expansions == 1, "expanded node does not repeat expansion callback");
    context.CancelDrag();

    view->SetExpanded(target, false);
    view->SetDragAutoExpandEnabled(false);
    context.RouteMouseDown(Raven::math::Vec2(70.0f, 32.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 56.0f));
    context.TickDrag(1.0f);
    Check(target->Expanded == false, "disabled drag auto expand keeps node collapsed");
    context.CancelDrag();
    Check(view->FindNode(1u) == source, "cancelled drag retains source node");
}

void TestDragDropRouting()
{
    Raven::UIContext context;
    auto source = std::make_unique<DragProbe>();
    auto target = std::make_unique<DragProbe>();
    DragProbe* sourcePtr = source.get();
    DragProbe* targetPtr = target.get();
    source->SetPosition(Raven::math::Vec2(0.0f, 0.0f));
    source->SetSize(Raven::math::Vec2(40.0f, 40.0f));
    target->SetPosition(Raven::math::Vec2(60.0f, 0.0f));
    target->SetSize(Raven::math::Vec2(40.0f, 40.0f));
    target->Accept = true;
    context.GetRootElement().AddChild(std::move(source));
    context.GetRootElement().AddChild(std::move(target));
    context.RouteMouseDown(Raven::math::Vec2(10.0f, 10.0f), Raven::UIMouseButton::Left);
    Check(context.BeginDrag(sourcePtr, {"test/item", "payload"}, Raven::math::Vec2(10.0f, 10.0f)), "drag begins pending");
    context.RouteMouseMove(Raven::math::Vec2(12.0f, 10.0f));
    Check(sourcePtr->Begins == 0 && context.IsDragging() == false, "drag threshold");
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 10.0f));
    Check(sourcePtr->Begins == 1 && context.GetDropTarget() == targetPtr, "captured drag finds target");
    context.BeginFrame(Raven::math::Vec2(400.0f, 300.0f));
    context.EndFrame();
    const auto& previewCommands = context.GetDrawList().GetCommands();
    Check(previewCommands.size() >= 2u, "drag preview adds overlay commands");
    Check(previewCommands.back().Type == Raven::UIDrawCommandType::SolidRect,
        "drag preview accent is a rectangle");
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 10.0f), Raven::UIMouseButton::Left);
    Check(targetPtr->Drops == 1 && targetPtr->LastData == "payload", "payload drop");
    Check(sourcePtr->Ends == 1 && sourcePtr->Ups == 0, "drop suppresses click");
    Check(context.HasMouseCapture() == false && context.HasPendingDrag() == false, "drop clears capture");

    Check(context.BeginDrag(sourcePtr, {"test/item", "cancel"}, Raven::math::Vec2(10.0f, 10.0f)), "second drag");
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 10.0f));
    Check(context.RouteKeyEvent(Press(Raven::UIKey::Escape)), "escape consumes drag");
    Check(sourcePtr->Cancels == 1 && context.HasPendingDrag() == false, "escape cancels");
    Check(context.HasMouseCapture() == false, "escape releases capture");
    Check(context.GetDragPreviewText().empty(), "cancel clears preview");
    // Drop callbackがSourceを削除してもEndで解放済みPointerへアクセスしません。
    targetPtr->RemoveSourceOnDrop = true;
    Check(context.BeginDrag(sourcePtr, {"test/item", "remove"}, Raven::math::Vec2(10.0f, 10.0f)), "remove-source drag");
    context.RouteMouseMove(Raven::math::Vec2(70.0f, 10.0f));
    context.RouteMouseUp(Raven::math::Vec2(70.0f, 10.0f), Raven::UIMouseButton::Left);
    Check(targetPtr->Drops == 2 && context.HasPendingDrag() == false, "drop removes source safely");

    // Over callbackが候補自身を削除しても、削除済み候補のParentを辿りません。
    auto disposable = std::make_unique<DragProbe>();
    DragProbe* disposablePtr = disposable.get();
    disposable->SetPosition(Raven::math::Vec2(0.0f, 50.0f));
    disposable->SetSize(Raven::math::Vec2(40.0f, 40.0f));
    disposable->RemoveSelfOnOver = true;
    context.GetRootElement().AddChild(std::move(disposable));
    Check(context.BeginDrag(targetPtr, {"test/item", "remove-target"}, Raven::math::Vec2(70.0f, 10.0f)), "remove-target drag");
    context.RouteMouseMove(Raven::math::Vec2(10.0f, 60.0f));
    Check(context.GetDropTarget() != disposablePtr, "removed candidate is not drop target");
    context.CancelDrag();
    Check(context.HasMouseCapture() == false, "remove-target cancel releases capture");
}


void TestTabSystem()
{
    Raven::UITabModel model;
    Check(model.AddTab(0u, "invalid") == false, "tab reserved id");
    Check(model.AddTab(1u, "Scene"), "tab add first");
    Check(model.AddTab(1u, "duplicate") == false, "tab duplicate");
    Check(model.AddTab(2u, "Game", false), "tab add fixed");
    Check(model.AddTab(3u, "Inspector"), "tab add third");
    Check(model.GetSelectedTabId() == 1u, "tab first auto selected");
    Check(model.CloseTab(2u) == false, "tab fixed cannot close");
    Check(model.MoveTab(1u, 2u), "tab move last");
    Check(model.GetTabs()[0u].Id == 2u && model.GetTabs()[1u].Id == 3u &&
        model.GetTabs()[2u].Id == 1u, "tab stable reorder");
    Check(model.GetSelectedTabId() == 1u, "tab selection survives move");
    Check(model.CloseTab(1u), "tab close selected");
    Check(model.GetSelectedTabId() == 3u, "tab select left neighbor");
    Check(model.RemoveTab(2u), "tab force remove fixed");
    Check(model.CloseTab(3u), "tab close final");
    Check(model.GetSelectedTabId() == 0u, "tab empty selection");

    auto view = std::make_unique<Raven::UITabView>();
    Raven::UITabView* viewPtr = view.get();
    auto scene = std::make_unique<Raven::UIElement>();
    Raven::UIElement* scenePtr = scene.get();
    auto game = std::make_unique<Raven::UIElement>();
    Raven::UIElement* gamePtr = game.get();
    Check(view->AddTab(10u, "Scene", std::move(scene)), "tab view add scene");
    Check(view->AddTab(20u, "Game", std::move(game), false), "tab view add game");
    Check(scenePtr->IsVisible() && gamePtr->IsVisible() == false,
        "tab view first content visible");
    Check(view->SelectTab(20u), "tab view select game");
    Check(scenePtr->IsVisible() == false && gamePtr->IsVisible(),
        "tab view switches content");
    Check(view->CloseTab(20u) == false, "tab view fixed close rejected");
    Check(view->RemoveTab(20u), "tab view force remove");
    Check(view->GetTabContent(20u) == nullptr && scenePtr->IsVisible(),
        "tab view removes content and restores selection");

    Raven::UIContext context;
    context.GetRootElement().AddChild(std::move(view));
    context.BeginFrame(Raven::math::Vec2(300.0f, 300.0f));
    context.EndFrame();
    Raven::UITabBar* bar = viewPtr->GetTabBar();
    bar->SetTabWidth(100.0f);
    Check(viewPtr->AddTab(30u, "Material", std::make_unique<Raven::UIElement>()),
        "tab view add material");
    Check(viewPtr->AddTab(40u, "Animation", std::make_unique<Raven::UIElement>()),
        "tab view add animation");
    Check(viewPtr->AddTab(50u, "Timeline", std::make_unique<Raven::UIElement>()),
        "tab view add timeline");
    context.BeginFrame(Raven::math::Vec2(300.0f, 300.0f));
    context.EndFrame();
    CheckNear("tab max scroll", bar->GetMaxScrollOffset(), 100.0f);
    viewPtr->SelectTab(50u);
    CheckNear("tab selected auto scroll", bar->GetScrollOffset(), 100.0f);
    bar->SetScrollOffset(1000.0f);
    CheckNear("tab scroll clamp", bar->GetScrollOffset(), 100.0f);
    bar->SetScrollOffset(0.0f);
    context.RouteMouseDown(Raven::math::Vec2(50.0f, 10.0f), Raven::UIMouseButton::Left);
    context.RouteMouseMove(Raven::math::Vec2(250.0f, 10.0f));
    context.RouteMouseUp(Raven::math::Vec2(250.0f, 10.0f), Raven::UIMouseButton::Left);
    Check(viewPtr->GetModel().GetTabs()[2u].Id == 10u, "tab drag reorder");
    Check(viewPtr->GetModel().GetSelectedTabId() == 50u, "tab drag retains selection");
}


class TextLayoutFixtureTexture final : public Raven::Texture
{
public:
    void Bind(unsigned int slot = 0u) const override { static_cast<void>(slot); }
    void Unbind() const override {}
    void SetData(const void* data, std::size_t dataSize) override
    {
        static_cast<void>(data);
        static_cast<void>(dataSize);
    }
    unsigned int GetID() const override { return 1u; }
    int GetWidth() const override { return 64; }
    int GetHeight() const override { return 64; }
    const Raven::TextureSpecification& GetSpecification() const override { return m_Specification; }

private:
    Raven::TextureSpecification m_Specification = []()
    {
        Raven::TextureSpecification specification{};
        specification.Width = 64u;
        specification.Height = 64u;
        return specification;
    }();
};

class ImageFixtureTexture final : public Raven::Texture
{
public:
    ImageFixtureTexture(std::uint32_t width, std::uint32_t height)
    {
        m_Specification.Width = width;
        m_Specification.Height = height;
        m_Specification.Usage = Raven::TextureUsage::RenderTarget;
        m_Specification.GenerateMips = false;
    }

    void Bind(unsigned int slot = 0u) const override { static_cast<void>(slot); }
    void Unbind() const override {}
    void SetData(const void* data, std::size_t dataSize) override
    {
        static_cast<void>(data);
        static_cast<void>(dataSize);
    }
    unsigned int GetID() const override { return 1u; }
    int GetWidth() const override { return static_cast<int>(m_Specification.Width); }
    int GetHeight() const override { return static_cast<int>(m_Specification.Height); }
    const Raven::TextureSpecification& GetSpecification() const override
    {
        return m_Specification;
    }

private:
    Raven::TextureSpecification m_Specification{};
};

void TestUIImageRenderTargetContract()
{
    const auto texture = Raven::CreateRef<ImageFixtureTexture>(200u, 100u);
    Raven::UIImage image;
    image.SetSize(Raven::math::Vec2(300.0f, 300.0f));
    image.SetScaleMode(Raven::UIImageScaleMode::AspectFit);
    image.SetRenderTargetTexture(texture, Raven::UITextureOrigin::BottomLeft);

    const Raven::UIRect imageRect = image.GetImageRect();
    CheckNear("image aspect fit left", imageRect.Min.x, 0.0f);
    CheckNear("image aspect fit top", imageRect.Min.y, 75.0f);
    CheckNear("image aspect fit right", imageRect.Max.x, 300.0f);
    CheckNear("image aspect fit bottom", imageRect.Max.y, 225.0f);

    std::uint32_t pixelX = 0u;
    std::uint32_t pixelY = 0u;
    Check(image.TryMapLocalPositionToTexturePixel(
        Raven::math::Vec2(0.0f, 75.0f), pixelX, pixelY),
        "image maps top-left content pixel");
    // 戻り値は画像の左上を原点とするPixelです。Textureの行順の違いは描画側で吸収します。
    Check(pixelX == 0u && pixelY == 0u,
        "bottom-left render target keeps top-left image pixel");
    Check(image.TryMapLocalPositionToTexturePixel(
        Raven::math::Vec2(299.0f, 224.0f), pixelX, pixelY),
        "image maps bottom-right content pixel");
    Check(pixelX == 199u && pixelY == 99u,
        "bottom-left render target maps bottom image pixel");
    Check(image.TryMapLocalPositionToTexturePixel(
        Raven::math::Vec2(150.0f, 20.0f), pixelX, pixelY) == false,
        "image rejects letterbox picking");

    image.SetPosition(Raven::math::Vec2(20.0f, 30.0f));
    Check(image.TryMapScreenPositionToTexturePixel(
        Raven::math::Vec2(20.0f, 105.0f), pixelX, pixelY),
        "image maps window logical position");
    Check(pixelX == 0u && pixelY == 0u,
        "window logical mapping avoids duplicate dpi scale");
    image.SetPosition(Raven::math::Vec2(0.0f, 0.0f));

    Raven::UIDrawList drawList;
    image.BuildDrawList(drawList);
    Check(drawList.GetCommandCount() == 1u,
        "render target image emits one command");
    const Raven::UIDrawCommand& command = drawList.GetCommands().front();
    Check(command.TextureView.GetTexture() == texture,
        "render target image retains texture lifetime");
    CheckNear("render target image draw top", command.Rect.Min.y, 75.0f);
    CheckNear("render target image draw bottom", command.Rect.Max.y, 225.0f);
    Check(command.Clip.Enabled == true,
        "render target image clips to widget bounds");

    Raven::UITessellatedDrawList tessellated;
    Check(Raven::UITessellator::Tessellate(drawList, tessellated),
        "render target image tessellates");
    Check(tessellated.Vertices.size() == 4u,
        "render target image emits quad vertices");
    CheckNear("bottom-left texture top uv", tessellated.Vertices[0u].Texcoord.y, 1.0f);
    CheckNear("bottom-left texture bottom uv", tessellated.Vertices[2u].Texcoord.y, 0.0f);
}

void TestUIGeometryBuilder()
{
    Raven::UIDrawList list;
    list.AddRect({0.0f, 0.0f}, {20.0f, 20.0f}, {1.0f, 0.0f, 0.0f, 0.5f});
    list.AddRect({5.0f, 5.0f}, {25.0f, 25.0f}, {0.0f, 1.0f, 0.0f, 0.5f});
    list.AddRect({0.0f, 0.0f}, {50.0f, 50.0f}, {0.0f, 0.0f, 1.0f, 1.0f});
    list.ApplyClip(2u, Raven::UIClipRect::FromRect({{10.2f, 20.3f}, {30.1f, 40.1f}}));
    const auto a = Raven::CreateRef<ImageFixtureTexture>(16u, 16u);
    const auto b = Raven::CreateRef<ImageFixtureTexture>(16u, 16u);
    list.AddImage({0.0f, 0.0f}, {10.0f, 10.0f}, Raven::UITextureView::FromTexture(a));
    list.AddImage({10.0f, 0.0f}, {20.0f, 10.0f}, Raven::UITextureView::FromTexture(a, Raven::UITextureOrigin::BottomLeft));
    list.AddImage({20.0f, 0.0f}, {30.0f, 10.0f}, Raven::UITextureView::FromTexture(b));
    list.AddImage({30.0f, 0.0f}, {40.0f, 10.0f}, Raven::UITextureView::FromTexture(a));
    Raven::UIRenderGeometry merged, original, otherWindow;
    Check(Raven::UIGeometryBuilder::Build(list, {100.0f, 80.0f}, 125u, 160u, merged), "geometry build");
    Check(Raven::UIGeometryBuilder::Build(list, {100.0f, 80.0f}, 125u, 160u, original, false), "geometry reference build");
    Check(original.Batches.size() == 7u && merged.Batches.size() == 5u, "merge only adjacent compatible ranges");
    Check(merged.Indices == original.Indices && merged.Vertices.size() == original.Vertices.size(), "batching preserves index order and vertices");
    for (std::size_t i = 0; i < original.Vertices.size(); ++i)
    {
        Check(merged.Vertices[i].Position == original.Vertices[i].Position &&
            merged.Vertices[i].Color == original.Vertices[i].Color &&
            merged.Vertices[i].Texcoord == original.Vertices[i].Texcoord, "batching preserves transformed vertex data");
    }
    Check(merged.Batches[0].FirstIndex == 0u && merged.Batches[0].IndexCount == 12u &&
        merged.Batches[1].FirstIndex == 12u && merged.Batches[2].FirstIndex == 18u &&
        merged.Batches[2].IndexCount == 12u && merged.Batches[3].FirstIndex == 30u &&
        merged.Batches[4].FirstIndex == 36u, "batch index offsets preserve painter order");
    Check(merged.Batches[1].Clip == Raven::UIPixelClip{12u, 40u, 26u, 41u}, "fractional clip rounds outward in pixel space");
    Check(merged.Vertices[12u].Texcoord.y == 0.0f && merged.Vertices[16u].Texcoord.y == 1.0f, "texture origins remain per vertex after merge");
    Check(Raven::UIGeometryBuilder::Build(list, {100.0f, 80.0f}, 150u, 100u, otherWindow), "independent window geometry");
    Check(otherWindow.Batches[1].Clip == Raven::UIPixelClip{15u, 25u, 31u, 26u} &&
        merged.Batches[1].Clip == Raven::UIPixelClip{12u, 40u, 26u, 41u}, "window pixel scale does not leak");
    Raven::UIDrawList clipped;
    clipped.AddRect({0.0f, 0.0f}, {5.0f, 5.0f}, {1.0f, 1.0f, 1.0f, 1.0f});
    clipped.ApplyClip(0u, Raven::UIClipRect::FromRect({{1.2f, 1.2f}, {1.2f, 4.0f}}));
    Check(Raven::UIGeometryBuilder::Build(clipped, {100.0f, 80.0f}, 125u, 160u, otherWindow) &&
        otherWindow.Batches.empty(), "zero logical clip stays empty at fractional scale");
    clipped.Clear();
    clipped.AddRect({0.0f, 0.0f}, {5.0f, 5.0f}, {1.0f, 1.0f, 1.0f, 1.0f});
    clipped.ApplyClip(0u, Raven::UIClipRect::FromRect({{-4.0f, -5.0f}, {120.0f, 90.0f}}));
    Check(Raven::UIGeometryBuilder::Build(clipped, {100.0f, 80.0f}, 125u, 160u, otherWindow) &&
        otherWindow.Batches[0].Clip == Raven::UIPixelClip{0u, 0u, 125u, 160u}, "clip clamps to physical framebuffer");
    Check(Raven::UIGeometryBuilder::Build(list, {0.0f, 80.0f}, 125u, 160u, otherWindow) == false &&
        otherWindow.Batches.empty() && otherWindow.Indices.empty(), "invalid viewport publishes no geometry");
    Check(Raven::UIGeometryBuilder::Build(list, {100.0f, 80.0f}, 0u, 160u, otherWindow) == false, "zero framebuffer rejected");
    clipped.Clear();
    Check(Raven::UIGeometryBuilder::Build(clipped, {100.0f, 80.0f}, 125u, 160u, otherWindow) &&
        otherWindow.Batches.empty(), "empty draw list is a successful empty frame");
}

// 1行を1コマンドとして、描画順と比較対象の項目名を記録します。
std::string SerializeDrawSnapshot(const Raven::UIDrawList& list, const Raven::Texture* fixture)
{
    using namespace Raven;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(4);
    const auto number = [&out](float value)
    {
        if (std::isfinite(value) == false)
        {
            throw std::runtime_error("Non-finite snapshot coordinate");
        }
        out << (std::abs(value) < 0.00005f ? 0.0f : value);
    };
    const auto point = [&](const math::Vec2& value)
    {
        number(value.x); out << ','; number(value.y);
    };
    out << "raven-ui-snapshot-v1\n";
    for (const auto& command : list.GetCommands())
    {
        const auto& transform = command.Transform;
        const auto& color = command.Color;
        out << "type=" << static_cast<int>(command.Type);
        out << " rect="; point(command.Rect.Min); out << ':'; point(command.Rect.Max);
        out << " color="; number(color.x); out << ','; number(color.y);
        out << ','; number(color.z); out << ','; number(color.w);
        out << " transform="; number(transform.M00); out << ','; number(transform.M01);
        out << ','; number(transform.M10); out << ','; number(transform.M11);
        out << ':'; point(transform.Translation);
        out << " clip=";
        if (command.Clip.Enabled == true)
        {
            point(command.Clip.Rect.Min); out << ':'; point(command.Clip.Rect.Max);
        }
        else
        {
            out << "off";
        }
        out << " uv="; point(command.UVMin); out << ':'; point(command.UVMax);
        out << " texture=";
        if (command.TextureView.GetSourceType() == UITextureSourceType::None)
        {
            out << "none";
        }
        else if (fixture != nullptr && command.TextureView.GetTexture().get() == fixture)
        {
            out << "fixture-atlas:" << static_cast<int>(command.TextureView.GetOrigin());
        }
        else
        {
            throw std::runtime_error("Unregistered snapshot texture");
        }
        out << " points=" << command.Points.size();
        for (const auto& vertex : command.Points)
        {
            out << ':'; point(vertex);
        }
        out << '\n';
    }
    return out.str();
}

std::string FirstDrawSnapshotDifference(const std::string& expected, const std::string& actual)
{
    std::istringstream reference(expected), observed(actual);
    std::string left, right;
    for (std::size_t line = 0;; ++line)
    {
        const bool hasLeft = static_cast<bool>(std::getline(reference, left));
        const bool hasRight = static_cast<bool>(std::getline(observed, right));
        if (hasLeft == false && hasRight == false)
        {
            return {};
        }
        if (hasLeft != hasRight || left != right)
        {
            std::istringstream leftFields(hasLeft ? left : ""), rightFields(hasRight ? right : "");
            std::string a, b;
            while ((leftFields >> a) && (rightFields >> b) && a == b)
            {
                a.clear();
                b.clear();
            }
            const std::string location = line == 0u ? "schema" : "command " + std::to_string(line - 1u);
            return location + ": expected [" + (hasLeft ? a : "<end>") +
                "], actual [" + (hasRight ? b : "<end>") + "]";
        }
    }
}

void TestUIDrawSnapshot(bool update = false)
{
    using namespace Raven;
    UIContext context;
    auto panel = std::make_unique<UIPanel>();
    panel->SetPosition({8.0f, 6.0f});
    panel->SetSize({64.0f, 30.0f});
    panel->SetClipChildren(true);
    auto button = std::make_unique<UIButton>();
    auto* target = button.get();
    button->SetPosition({4.0f, 4.0f});
    button->SetSize({80.0f, 20.0f});
    panel->AddChild(std::move(button));
    context.AddRootChild(std::move(panel));
    auto popup = std::make_unique<UIPanel>();
    popup->SetPosition({20.0f, 16.0f});
    popup->SetSize({32.0f, 14.0f});
    auto* popupHandle = context.AddPopup(std::move(popup));

    const auto texture = CreateRef<ImageFixtureTexture>(16u, 16u);
    const auto capture = [&](const char* name, const UIDrawList& list)
    {
        auto path = std::filesystem::path("Root/Tests/Snapshots") / (std::string(name) + ".txt");
        if (std::filesystem::is_directory(path.parent_path()) == false)
        {
            path = std::filesystem::path("../Tests/Snapshots") / path.filename();
        }
        const auto actual = SerializeDrawSnapshot(list, texture.get());
        if (update == true)
        {
            std::ofstream output(path, std::ios::binary);
            output << actual;
            Check(static_cast<bool>(output), "write UI snapshot");
            return;
        }
        std::ifstream input(path);
        Check(static_cast<bool>(input), "open expected UI snapshot");
        const std::string expected{std::istreambuf_iterator<char>(input), {}};
        const auto difference = FirstDrawSnapshotDifference(expected, actual);
        if (difference.empty() == false)
        {
            std::cerr << path << ": " << difference << '\n';
            Check(false, "UI draw snapshot");
        }
    };

    context.BeginFrame({128.0f, 96.0f});
    context.EndFrame();
    capture("layout-clip", context.GetDrawList());
    Check(context.SetFocus(target), "snapshot focus");
    context.RouteMouseDown({18.0f, 16.0f}, UIMouseButton::Left);
    context.BeginFrame({128.0f, 96.0f});
    context.EndFrame();
    capture("pressed", context.GetDrawList());
    context.RouteMouseUp({18.0f, 16.0f}, UIMouseButton::Left);
    context.RouteMouseMove({110.0f, 80.0f});
    context.BeginFrame({128.0f, 96.0f});
    context.EndFrame();
    capture("focused", context.GetDrawList());
    context.SetTheme(UITheme::CreateDefaultLight());
    Check(context.OpenPopup(popupHandle), "snapshot popup");
    context.BeginFrame({128.0f, 96.0f});
    context.EndFrame();
    capture("popup-light-theme", context.GetDrawList());

    UIDrawList image;
    image.AddImage({1.0f, 2.0f}, {10.0f, 12.0f},
        UITextureView::FromTexture(texture, UITextureOrigin::BottomLeft),
        {1.0f, 1.0f, 1.0f, 1.0f}, {0.25f, 0.0f}, {0.5f, 0.75f});
    capture("atlas-quad", image);
    Check(FirstDrawSnapshotDifference("v1\ncolor=0\n", "v1\ncolor=1\n") ==
        "command 0: expected [color=0], actual [color=1]", "snapshot reports first differing field");
}

void TestUIFrameMetrics()
{
    const auto textureA = Raven::CreateRef<ImageFixtureTexture>(16u, 16u);
    const auto textureB = Raven::CreateRef<ImageFixtureTexture>(32u, 32u);
    Raven::UIDrawList drawList;
    drawList.AddRect({ 0.0f, 0.0f }, { 8.0f, 8.0f }, { 1.0f, 1.0f, 1.0f, 1.0f });
    drawList.AddImage({ 8.0f, 0.0f }, { 16.0f, 8.0f },
        Raven::UITextureView::FromTexture(textureA));
    drawList.AddImage({ 16.0f, 0.0f }, { 24.0f, 8.0f },
        Raven::UITextureView::FromTexture(textureA));
    drawList.AddImage({ 24.0f, 0.0f }, { 32.0f, 8.0f },
        Raven::UITextureView::FromTexture(textureB));
    drawList.AddCircle({ 32.0f, 0.0f }, { 40.0f, 8.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f });
    drawList.AddPolygon({ { 40.0f, 0.0f }, { 48.0f, 0.0f },
        { 48.0f, 8.0f }, { 40.0f, 8.0f } }, { 1.0f, 1.0f, 1.0f, 1.0f });

    Raven::UITessellatedDrawList tessellated;
    Check(Raven::UITessellator::Tessellate(drawList, tessellated),
        "metrics fixture tessellates");
    const Raven::UITessellationMetrics metrics =
        Raven::UITessellator::Measure(drawList);
    Check(metrics.DrawCommandCount == drawList.GetCommandCount(),
        "metrics command count");
    Check(metrics.VertexCount == tessellated.Vertices.size(),
        "metrics vertex count matches tessellation");
    Check(metrics.IndexCount == tessellated.Indices.size(),
        "metrics index count matches tessellation");
    Check(metrics.TextureSwitchCount == 3u,
        "metrics texture switches collapse adjacent resources");
    Check(drawList.GetRetainedAllocationBytes() >=
        drawList.GetCommandCount() * sizeof(Raven::UIDrawCommand),
        "metrics retained allocation covers commands");
    Check(drawList.GetFrameAllocationCount() >= 2u &&
        drawList.GetFrameAllocatedBytes() > 0u,
        "metrics tracks command and polygon frame allocations");

    Raven::UIContext context;
    context.BeginFrame({ 64.0f, 64.0f });
    {
        auto allocations = context.MeasureAllocations();
        std::vector<int> transientUIValues;
        transientUIValues.reserve(1024u);
    }
    context.GetDrawList().AddRect({ 0.0f, 0.0f }, { 8.0f, 8.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f });
    context.EndFrame();
    const Raven::UIFrameMetrics& frame = context.GetLastFrameMetrics();
    Check(frame.Available == true && frame.DrawCommandCount == 1u &&
        frame.VertexCount == 4u && frame.IndexCount == 6u,
        "context publishes completed frame metrics");
    Check(frame.FrameAllocationCount == 1u && frame.FrameAllocatedBytes > 0u,
        "context publishes draw-list frame allocations");
    Check(frame.ElementCount == 2u && frame.PeakElementCount == 2u,
        "context publishes retained element count");
    Check(frame.BuildMilliseconds >= 0.0,
        "context publishes non-negative build duration");
    Check(frame.CppAllocations.Available == Raven::IsAllocationMeasurementEnabled(),
        "context publishes explicit allocation profiling availability");
    Check(Raven::IsAllocationMeasurementEnabled() == false ||
        (frame.CppAllocations.Count > 0u && frame.CppAllocations.Bytes >= 1024u * sizeof(int)),
        "context publishes temporary allocations outside DrawList");
    const auto previousFrameIndex = frame.FrameIndex;
    context.BeginFrame({ 64.0f, 64.0f });
    Check(context.GetLastFrameMetrics().FrameIndex == previousFrameIndex,
        "context keeps completed frame index during build");
    context.EndFrame();
    Check(context.GetLastFrameMetrics().FrameIndex == previousFrameIndex + 1u,
        "context increments completed frame index");
}

Raven::Ref<Raven::UIFontAtlas> CreateTextLayoutFixture()
{
    // 実GPU Textureを生成せず、Atlasの寸法・Advanceだけを固定してLayoutを検証します。
    // このTextureはRendererへ渡さず、CPU上の測定とDrawList生成にだけ使用します。
    const auto texture = Raven::CreateRef<TextLayoutFixtureTexture>();
    const auto asset = Raven::CreateRef<Raven::TextureAsset>("ui-text-layout-fixture", texture);
    auto atlas = Raven::CreateRef<Raven::UIFontAtlas>();
    Check(atlas->Initialize(asset, 64u, 64u), "layout fixture atlas initialized");
    atlas->SetVerticalMetrics(8.0f, -2.0f, 0.0f);

    Raven::UIGlyphMetrics glyph{};
    glyph.AtlasRect.Min = Raven::math::Vec2(0.0f, 0.0f);
    glyph.AtlasRect.Max = Raven::math::Vec2(8.0f, 10.0f);
    glyph.Advance = 10.0f;
    for (std::uint32_t codepoint : { static_cast<std::uint32_t>('A'),
        static_cast<std::uint32_t>('B'), static_cast<std::uint32_t>('C'),
        static_cast<std::uint32_t>('D'), static_cast<std::uint32_t>('?'),
        static_cast<std::uint32_t>(0xFFFDu), static_cast<std::uint32_t>(0x3042u) })
    {
        Check(atlas->AddGlyph(codepoint, glyph), "layout fixture glyph added");
    }
    glyph.AtlasRect.Max = Raven::math::Vec2(0.0f, 0.0f);
    glyph.Advance = 5.0f;
    Check(atlas->AddGlyph(static_cast<std::uint32_t>(' '), glyph),
        "layout fixture space added");
    return atlas;
}



void TestDockSharedFont()
{
    Raven::UIDockSpace dock;
    dock.SetSize(Raven::math::Vec2(400.0f, 300.0f));
    const auto firstId = dock.GetLayout().GetRoot()->GetId();
    Check(dock.CreateTabView(firstId) != nullptr, "font test creates existing tab view");
    Check(dock.AddTab(firstId, 1u, "A", std::make_unique<Raven::UIElement>(), false),
        "font test adds first caption");
    const auto firstFont = CreateTextLayoutFixture();
    dock.SetFont(firstFont);
    const auto* second = dock.Split(firstId, Raven::UIDockSplitAxis::Horizontal, 0.5f);
    Check(second != nullptr, "font test splits pane");
    Check(dock.CreateTabView(second->GetId()) != nullptr, "font test creates future tab view");
    Check(dock.AddTab(second->GetId(), 2u, "B", std::make_unique<Raven::UIElement>(), false),
        "font test adds second caption");
    const auto checkCaptions = [&dock](const Raven::Ref<Raven::UIFontAtlas>& font)
    {
        Raven::UIDrawList drawList;
        dock.BuildDrawList(drawList);
        std::size_t glyphCount = 0u;
        for (const auto& command : drawList.GetCommands())
        {
            if (command.Type == Raven::UIDrawCommandType::Image)
            {
                Check(font != nullptr && command.Texture == font->GetTexture(),
                    "dock caption shares supplied atlas");
                ++glyphCount;
            }
        }
        Check(glyphCount == (font != nullptr ? 2u : 0u),
            "existing and split pane captions render with shared font");
    };
    checkCaptions(firstFont);
    // 初期注入だけでなくFont交換/解除も既存Paneへ伝わることを確認します。
    const auto replacement = CreateTextLayoutFixture();
    dock.SetFont(replacement);
    checkCaptions(replacement);
    dock.SetFont(nullptr);
    checkCaptions(nullptr);
}

void TestUILabelGlyphClipTransform()
{
    const auto font = CreateTextLayoutFixture();
    Raven::UIElement root;
    root.SetLayoutMode(Raven::UILayoutMode::Vertical);
    root.SetPreferredSize(Raven::math::Vec2(60.0f, 30.0f));
    root.SetPadding(5.0f);
    root.SetClipChildren(true);
    root.SetTransformPivot(Raven::math::Vec2(0.0f, 0.0f));

    auto label = std::make_unique<Raven::UILabel>();
    label->SetFont(font);
    label->SetText("A");
    label->SetLineHeight(12.0f);
    label->SetBaselineOffset(0.0f);
    label->SetHorizontalAlignment(Raven::UIAlignment::Stretch);
    label->SetClipChildren(true);
    label->SetClipSelf(true);
    label->SetTransformPivot(Raven::math::Vec2(0.0f, 0.0f));
    Raven::UILabel* labelPtr = label.get();
    root.AddChild(std::move(label));

    Raven::UIDrawList drawList;
    root.BuildDrawList(drawList);
    Check(drawList.GetCommandCount() == 1u, "clip fixture glyph command");
    const Raven::UIDrawCommand& initial = drawList.GetCommands()[0u];
    Check(initial.Type == Raven::UIDrawCommandType::Image, "glyph uses image command");
    Check(initial.Texture == font->GetTexture(), "glyph retains atlas texture asset");
    CheckNear("glyph uv max x", initial.UVMax.x, 0.125f);
    CheckNear("glyph uv max y", initial.UVMax.y, 0.15625f);
    CheckNear("label self clip min x", initial.Clip.Rect.Min.x, 5.0f);
    CheckNear("label self clip min y", initial.Clip.Rect.Min.y, 5.0f);
    CheckNear("label self clip max x", initial.Clip.Rect.Max.x, 55.0f);
    CheckNear("label self clip max y", initial.Clip.Rect.Max.y, 17.0f);

    // GlyphのRectはLayout座標のまま保持し、World Transformとscreen-space Clipは別に伝播します。
    // 親の非一様Scaleと子のScaleを合成し、子Clipが親Clipの外へ出る部分を交差で除外します。
    root.SetScale(Raven::math::Vec2(2.0f, 2.0f));
    labelPtr->SetScale(Raven::math::Vec2(1.5f, 1.5f));
    drawList.Clear();
    root.BuildDrawList(drawList);
    Check(drawList.GetCommandCount() == 1u, "transformed glyph command count");
    const Raven::UIDrawCommand& transformed = drawList.GetCommands()[0u];
    CheckNear("glyph local rect x unchanged", transformed.Rect.Min.x, 5.0f);
    CheckNear("glyph local rect y unchanged", transformed.Rect.Min.y, 5.0f);
    CheckNear("glyph combined transform x", transformed.Transform.M00, 3.0f);
    CheckNear("glyph combined transform y", transformed.Transform.M11, 3.0f);
    CheckNear("glyph transformed x", transformed.Transform.TransformPoint(transformed.Rect.Min).x, 10.0f);
    CheckNear("glyph transformed y", transformed.Transform.TransformPoint(transformed.Rect.Min).y, 10.0f);
    Check(transformed.Clip.Enabled, "transformed glyph clip enabled");
    CheckNear("transformed glyph clip min x", transformed.Clip.Rect.Min.x, 10.0f);
    CheckNear("transformed glyph clip min y", transformed.Clip.Rect.Min.y, 10.0f);
    CheckNear("transformed glyph clip max x intersected", transformed.Clip.Rect.Max.x, 120.0f);
    CheckNear("transformed glyph clip max y", transformed.Clip.Rect.Max.y, 46.0f);

    // ClipSelfだけを無効化すると、子ElementのClipではなく親のClipがGlyphへ適用されます。
    labelPtr->SetClipSelf(false);
    drawList.Clear();
    root.BuildDrawList(drawList);
    CheckNear("ancestor only clip min x", drawList.GetCommands()[0u].Clip.Rect.Min.x, 0.0f);
    CheckNear("ancestor only clip min y", drawList.GetCommands()[0u].Clip.Rect.Min.y, 0.0f);
    CheckNear("ancestor only clip max x", drawList.GetCommands()[0u].Clip.Rect.Max.x, 120.0f);
    CheckNear("ancestor only clip max y", drawList.GetCommands()[0u].Clip.Rect.Max.y, 60.0f);
}

void TestUILabelTextReflow()
{
    const auto font = CreateTextLayoutFixture();
    Raven::UIElement root;
    root.SetLayoutMode(Raven::UILayoutMode::Vertical);
    root.SetPreferredSize(Raven::math::Vec2(60.0f, 0.0f));
    root.SetPadding(5.0f);
    root.SetSpacing(3.0f);

    auto label = std::make_unique<Raven::UILabel>();
    label->SetFont(font);
    label->SetText("ABCD");
    label->SetLineHeight(12.0f);
    label->SetBaselineOffset(0.0f);
    label->SetWrapMode(Raven::UITextWrapMode::Character);
    label->SetHorizontalAlignment(Raven::UIAlignment::Stretch);
    Raven::UILabel* labelPtr = label.get();
    root.AddChild(std::move(label));

    auto sibling = std::make_unique<Raven::UIElement>();
    sibling->SetPreferredSize(Raven::math::Vec2(10.0f, 7.0f));
    Raven::UIElement* siblingPtr = sibling.get();
    root.AddChild(std::move(sibling));

    Raven::UIDrawList drawList;
    root.BuildDrawList(drawList);
    CheckNear("label wide height", labelPtr->GetDesiredSize().y, 12.0f);
    CheckNear("label wide arranged width", labelPtr->GetSize().x, 50.0f);
    CheckNear("label wide sibling y", siblingPtr->GetPosition().y, 20.0f);
    CheckNear("label wide root height", root.GetDesiredSize().y, 32.0f);
    Check(drawList.GetCommandCount() == 4u, "label wide glyph command count");

    // 同じUILabelを再利用し、親幅の変更が文字数ではなく行数と兄弟位置へ伝播することを確認します。
    root.SetPreferredSize(Raven::math::Vec2(35.0f, 0.0f));
    drawList.Clear();
    root.BuildDrawList(drawList);
    CheckNear("label narrow height", labelPtr->GetDesiredSize().y, 24.0f);
    CheckNear("label narrow arranged width", labelPtr->GetSize().x, 25.0f);
    CheckNear("label narrow sibling y", siblingPtr->GetPosition().y, 32.0f);
    CheckNear("label narrow root height", root.GetDesiredSize().y, 44.0f);
    Check(drawList.GetCommandCount() == 4u, "label narrow glyph command count");
    CheckNear("label narrow wrapped glyph x", drawList.GetCommands()[2u].Rect.Min.x, 5.0f);
    CheckNear("label narrow wrapped glyph y", drawList.GetCommands()[2u].Rect.Min.y, 17.0f);

    root.SetPreferredSize(Raven::math::Vec2(25.0f, 0.0f));
    drawList.Clear();
    root.BuildDrawList(drawList);
    CheckNear("label smallest height", labelPtr->GetDesiredSize().y, 48.0f);
    CheckNear("label smallest sibling y", siblingPtr->GetPosition().y, 56.0f);
    CheckNear("label smallest root height", root.GetDesiredSize().y, 68.0f);

    labelPtr->SetText("AB");
    drawList.Clear();
    root.BuildDrawList(drawList);
    CheckNear("label text change height", labelPtr->GetDesiredSize().y, 24.0f);
    CheckNear("label text change sibling y", siblingPtr->GetPosition().y, 32.0f);
    Check(drawList.GetCommandCount() == 2u, "label text change glyph count");

    root.SetPreferredSize(Raven::math::Vec2(60.0f, 0.0f));
    root.SetClipChildren(true);
    labelPtr->SetText("ABCD");
    labelPtr->SetTextAlignment(Raven::UITextHorizontalAlignment::Right);
    drawList.Clear();
    root.BuildDrawList(drawList);
    CheckNear("right aligned label glyph x", drawList.GetCommands()[0u].Rect.Min.x, 15.0f);
    Check(drawList.GetCommands()[0u].Clip.Enabled, "label glyph inherits parent clip");
    CheckNear("label glyph clip min x", drawList.GetCommands()[0u].Clip.Rect.Min.x, 0.0f);
    CheckNear("label glyph clip max x", drawList.GetCommands()[0u].Clip.Rect.Max.x, 60.0f);
    CheckNear("label glyph clip max y", drawList.GetCommands()[0u].Clip.Rect.Max.y, 32.0f);

    labelPtr->SetVisible(false);
    drawList.Clear();
    root.BuildDrawList(drawList);
    Check(drawList.GetCommandCount() == 0u, "hidden label emits no glyph commands");
    CheckNear("hidden label sibling y", siblingPtr->GetPosition().y, 5.0f);
}

void TestTextLayoutMeasurement()
{
    const auto font = CreateTextLayoutFixture();
    const Raven::UITextLayoutResult empty = Raven::UITextLayout::Build(*font, "", 12.0f);
    Check(empty.Metrics.LineCount == 0u, "empty text has no lines");
    Check(empty.Glyphs.empty(), "empty text has no glyphs");

    const Raven::UITextLayoutResult lines = Raven::UITextLayout::Build(*font, "AB\r\nC\n", 12.0f);
    Check(lines.Metrics.LineCount == 3u, "CRLF and trailing newline line count");
    CheckNear("multiline width", lines.Metrics.Width, 20.0f);
    CheckNear("multiline height", lines.Metrics.Height, 36.0f);
    CheckNear("multiline ascent", lines.Metrics.Ascent, 8.0f);
    CheckNear("multiline descent", lines.Metrics.Descent, -2.0f);
    CheckNear("trailing empty line baseline", lines.Lines[2u].BaselineY, 24.0f);
    CheckNear("trailing empty line pen x", lines.FinalPen.x, 0.0f);
    CheckNear("trailing empty line pen y", lines.FinalPen.y, 24.0f);

    const Raven::UITextMetrics measured = Raven::UITextMeasurement::Measure(*font, "AB\r\nC\n", 12.0f);
    CheckNear("measurement width matches layout", measured.Width, lines.Metrics.Width);
    CheckNear("measurement height matches layout", measured.Height, lines.Metrics.Height);
    Check(measured.LineCount == lines.Metrics.LineCount, "measurement line count matches layout");

    Raven::UITextLayoutOptions options{};
    options.LineHeight = 12.0f;
    options.MaxWidth = 20.0f;
    options.Wrap = Raven::UITextWrapMode::Character;
    const Raven::UITextLayoutResult character = Raven::UITextLayout::Build(*font, "ABC", options);
    Check(character.Metrics.LineCount == 2u, "character wrap at width boundary");
    CheckNear("character wrap first line", character.Lines[0u].Width, 20.0f);
    CheckNear("character wrap second baseline", character.Glyphs[2u].Pen.y, 12.0f);
    options.MaxWidth = 9.0f;
    const Raven::UITextLayoutResult oversized = Raven::UITextLayout::Build(*font, "AB", options);
    Check(oversized.Metrics.LineCount == 2u, "oversized glyph does not create empty line");
    CheckNear("oversized glyph width", oversized.Metrics.Width, 10.0f);

    options.MaxWidth = 30.0f;
    options.Wrap = Raven::UITextWrapMode::Word;
    const Raven::UITextLayoutResult word = Raven::UITextLayout::Build(*font, "A BC", options);
    Check(word.Metrics.LineCount == 2u, "word wraps before whole word");
    CheckNear("word trailing space trimmed", word.Lines[0u].Width, 10.0f);
    CheckNear("word second line width", word.Lines[1u].Width, 20.0f);
    CheckNear("word second line first glyph", word.Glyphs[1u].Pen.x, 0.0f);
    const Raven::UITextLayoutResult longWord = Raven::UITextLayout::Build(*font, "ABCD", options);
    Check(longWord.Metrics.LineCount == 2u, "long word falls back to character wrap");

    options.MaxWidth = 40.0f;
    options.Wrap = Raven::UITextWrapMode::None;
    options.Alignment = Raven::UITextHorizontalAlignment::Center;
    const Raven::UITextLayoutResult centered = Raven::UITextLayout::Build(*font, "AB\nC", options);
    CheckNear("center first line x", centered.Glyphs[0u].Pen.x, 10.0f);
    CheckNear("center second line x", centered.Glyphs[2u].Pen.x, 15.0f);
    CheckNear("center final pen x", centered.FinalPen.x, 25.0f);
    options.Alignment = Raven::UITextHorizontalAlignment::Right;
    const Raven::UITextLayoutResult right = Raven::UITextLayout::Build(*font, "AB\nC", options);
    CheckNear("right first line x", right.Glyphs[0u].Pen.x, 20.0f);
    CheckNear("right second line x", right.Glyphs[2u].Pen.x, 30.0f);

    options.MaxWidth = 0.0f;
    options.Alignment = Raven::UITextHorizontalAlignment::Left;
    options.GlyphScale = Raven::math::Vec2(2.0f, 1.5f);
    const Raven::UITextLayoutResult scaled = Raven::UITextLayout::Build(*font, "AB", options);
    CheckNear("scaled advance", scaled.Metrics.Width, 40.0f);
    CheckNear("scaled ascent", scaled.Metrics.Ascent, 12.0f);
    CheckNear("scaled descent", scaled.Metrics.Descent, -3.0f);

    options.GlyphScale = Raven::math::Vec2(1.0f, 1.0f);
    const Raven::UITextLayoutResult fallback = Raven::UITextLayout::Build(*font, "A\xE3\x81\x82" "Z", options);
    Check(fallback.Glyphs.size() == 3u, "utf8 and fallback glyph count");
    Check(fallback.Glyphs[1u].Codepoint == 0x3042u, "utf8 Japanese codepoint decoded");
    Check(fallback.Glyphs[2u].Codepoint == 0xFFFDu, "missing glyph uses replacement");
}


void TestUIDirtyInvalidation()
{
    class MeasureProbe final : public Raven::UIElement
    {
    public:
        mutable int Calls = 0;
    protected:
        Raven::math::Vec2 OnMeasureContent() const override
        {
            ++Calls;
            return {10.0f, 10.0f};
        }
    };
    Raven::UIContext context;
    auto outer = Raven::CreateScope<Raven::UIElement>();
    auto inner = Raven::CreateScope<Raven::UIElement>();
    auto panel = Raven::CreateScope<Raven::UIPanel>();
    auto sibling = Raven::CreateScope<Raven::UIPanel>();
    auto label = Raven::CreateScope<Raven::UILabel>();
    auto* outerPtr = outer.get();
    auto* innerPtr = inner.get();
    auto* panelPtr = panel.get();
    auto* siblingPtr = sibling.get();
    auto* labelPtr = label.get();
    outer->SetPosition({10.0f, 0.0f});
    outer->SetSize({200.0f, 100.0f});
    inner->SetPosition({10.0f, 0.0f});
    inner->SetSize({100.0f, 80.0f});
    panel->SetPosition({5.0f, 0.0f});
    panel->SetSize({50.0f, 20.0f});
    panel->SetBackgroundColor({1.0f, 0.0f, 0.0f, 1.0f});
    sibling->SetSize({40.0f, 20.0f});
    label->SetFont(CreateTextLayoutFixture());
    label->SetText("A");
    inner->AddChild(std::move(panel));
    outer->AddChild(std::move(inner));
    context.AddRootChild(std::move(outer));
    context.AddRootChild(std::move(sibling));
    context.AddRootChild(std::move(label));
    auto probe = Raven::CreateScope<MeasureProbe>();
    auto* probePtr = probe.get();
    probe->SetSize({10.0f, 10.0f});
    context.AddRootChild(std::move(probe));
    auto frame = [&context]()
    {
        context.BeginFrame({640.0f, 480.0f});
        context.EndFrame();
    };
    frame();
    auto* root = outerPtr->GetParent();
    Check(root->IsPaintDirty() == false && panelPtr->IsGeometryDirty() == false &&
        labelPtr->IsStyleDirty() == false, "dirty consumed by full command rebuild");

    panelPtr->SetSize({50.0f, 20.0f});
    panelPtr->SetPosition({5.0f, 0.0f});
    panelPtr->SetPadding(0.0f);
    panelPtr->SetMargin(0.0f);
    panelPtr->SetSpacing(0.0f);
    panelPtr->SetOpacity(2.0f); // 正規化後は既存の1.0と同値。
    panelPtr->SetBackgroundColor({1.0f, 0.0f, 0.0f, 1.0f});
    labelPtr->SetText("A");
    Check(root->IsMeasureDirty() == false && root->IsArrangeDirty() == false &&
        root->IsPaintDirty() == false, "same normalized setters preserve clean tree");

    const int initialMeasures = probePtr->Calls;
    for (int iteration = 0; iteration < 60; ++iteration)
    {
        probePtr->SetSize({10.0f, 10.0f});
        labelPtr->SetText("A");
        frame();
    }
    Check(probePtr->Calls == initialMeasures, "same setters avoid actual repeated measurements");
    probePtr->SetSize({11.0f, 10.0f});
    frame();
    Check(probePtr->Calls > initialMeasures, "changed size still measures");

    panelPtr->SetBackgroundColor({0.5f, 0.0f, 0.0f, 1.0f});
    Check(panelPtr->IsPaintDirty() && root->IsPaintDirty() &&
        root->IsGeometryDirty() == false && root->IsMeasureDirty() == false &&
        siblingPtr->IsPaintDirty() == false, "paint bubbles without invalidating sibling or layout");
    frame();
    CheckNear("paint changed command", context.GetDrawList().GetCommands()[0].Color.x, 0.5f);

    innerPtr->SetOpacity(0.5f);
    Check(panelPtr->IsPaintDirty() && panelPtr->IsGeometryDirty() == false &&
        siblingPtr->IsPaintDirty() == false && root->IsMeasureDirty() == false,
        "inherited opacity invalidates descendants only");
    frame();
    CheckNear("inherited opacity command", context.GetDrawList().GetCommands()[0].Color.w, 0.5f);
    innerPtr->SetScale({2.0f, 1.0f});
    Check(panelPtr->IsGeometryDirty() && root->IsMeasureDirty() == false &&
        root->IsArrangeDirty() == false, "visual transform preserves layout");
    frame();
    CheckNear("transform command", context.GetDrawList().GetCommands()[0].Transform.M00, 2.0f);
    innerPtr->SetScale({1.0f, 1.0f});
    innerPtr->SetClipChildren(true);
    Check(panelPtr->IsGeometryDirty() && root->IsArrangeDirty() == false, "clip changes geometry only");
    frame();
    Check(context.GetDrawList().GetCommands()[0].Clip.Enabled, "clip inherited by command");
    innerPtr->SetClipSelf(true);
    Check(innerPtr->IsGeometryDirty() && panelPtr->IsGeometryDirty() == false,
        "self clip does not invalidate descendant geometry");
    frame();
    panelPtr->SetPosition({9.0f, 0.0f});
    Check(root->IsArrangeDirty() && root->IsMeasureDirty() == false,
        "deep arrange reaches root");
    frame();
    CheckNear("deep arrange command position", context.GetDrawList().GetCommands()[0].Rect.Min.x, 29.0f);

    const auto light = Raven::UITheme::CreateDefaultLight();
    context.SetTheme(light);
    Check(root->IsStyleDirty() && panelPtr->IsStyleDirty() && labelPtr->IsStyleDirty() &&
        root->IsMeasureDirty() == false, "theme invalidates subtree style without layout");
    frame();
    CheckNear("theme label command", context.GetDrawList().GetCommands().back().Color.x, light.Label.TextColor.x);
    context.SetTheme(light);
    Check(root->IsPaintDirty() == false, "same theme remains clean");
    labelPtr->SetText("AB");
    Check(labelPtr->IsMeasureDirty() && labelPtr->IsGeometryDirty() && root->IsMeasureDirty(),
        "text invalidates measurement and geometry");
    frame();
    Check(context.GetDrawList().GetCommands().size() == 4u, "text changes actual glyph commands");
    labelPtr->SetText("AB");
    Check(root->IsMeasureDirty() == false, "same text does not measure again");

    panelPtr->SetPreferredSizeDIP({30.0f, 18.0f});
    frame();
    panelPtr->SetPreferredSizeDIP({30.0f, 18.0f});
    Check(root->IsMeasureDirty() == false, "same DIP specification remains clean");
    panelPtr->SetPreferredSize({30.0f, 18.0f});
    Check(root->IsMeasureDirty(), "equal Pixel value still changes DIP policy");
    frame();
    context.SetDPIScale(2.0f, 2.0f);
    Check(root->IsStyleDirty() && panelPtr->IsGeometryDirty(), "dpi invalidates visual subtree");
    frame();
    CheckNear("pixel policy survives dpi change", panelPtr->GetSize().x, 30.0f);
    context.SetDPIScale(2.0f, 2.0f);
    Check(root->IsPaintDirty() == false && root->IsMeasureDirty() == false, "same dpi remains clean");

    innerPtr->SetVisible(false);
    frame();
    innerPtr->SetVisible(true);
    Check(root->IsMeasureDirty(), "show hidden subtree forces layout");
    frame();
    Check(context.GetDrawList().GetCommands().size() == 4u, "shown subtree restores commands");
}

void CheckCachedCommandsEqual(const std::vector<Raven::UIDrawCommand>& expected,
    const std::vector<Raven::UIDrawCommand>& actual)
{
    Check(expected.size() == actual.size(), "cache command population");
    for (std::size_t index = 0u; index < expected.size(); ++index)
    {
        const auto& left = expected[index];
        const auto& right = actual[index];
        Check(left.Type == right.Type && left.Rect.Min == right.Rect.Min && left.Rect.Max == right.Rect.Max &&
            left.Color == right.Color && left.UVMin == right.UVMin && left.UVMax == right.UVMax &&
            left.Points == right.Points, "cache shape color uv and polygon payload");
        Check(left.Transform.M00 == right.Transform.M00 && left.Transform.M01 == right.Transform.M01 &&
            left.Transform.M10 == right.Transform.M10 && left.Transform.M11 == right.Transform.M11 &&
            left.Transform.Translation == right.Transform.Translation, "cache world transform");
        Check(left.Clip.Enabled == right.Clip.Enabled && left.Clip.Rect.Min == right.Clip.Rect.Min &&
            left.Clip.Rect.Max == right.Clip.Rect.Max, "cache clip");
        Check(left.Texture == right.Texture && left.TextureView.GetAsset() == right.TextureView.GetAsset() &&
            left.TextureView.GetTexture() == right.TextureView.GetTexture() &&
            left.TextureView.GetRHITexture() == right.TextureView.GetRHITexture() &&
            left.TextureView.GetOrigin() == right.TextureView.GetOrigin() &&
            left.TextureView.GetSourceType() == right.TextureView.GetSourceType(), "cache resource reference");
    }
}

void TestUIDrawListCache()
{
    Raven::UIContext context;
    auto parent = Raven::CreateScope<Raven::UIElement>();
    auto cached = Raven::CreateScope<Raven::UIElement>();
    auto panel = Raven::CreateScope<Raven::UIPanel>();
    auto circle = Raven::CreateScope<Raven::UICircle>();
    auto polygon = Raven::CreateScope<Raven::UIPolygon>();
    auto label = Raven::CreateScope<Raven::UILabel>();
    auto* parentPtr = parent.get();
    auto* cachedPtr = cached.get();
    auto* panelPtr = panel.get();
    auto* polygonPtr = polygon.get();
    parent->SetSize({240.0f, 160.0f});
    cached->SetSize({160.0f, 100.0f});
    cached->SetPosition({5.0f, 4.0f});
    cached->SetDrawListCacheEnabled(true);
    panel->SetSize({80.0f, 40.0f});
    circle->SetPosition({20.0f, 15.0f});
    circle->SetSize({20.0f, 20.0f});
    polygon->SetPoints({{0.0f, 0.0f}, {12.0f, 0.0f}, {0.0f, 10.0f}});
    cached->AddChild(std::move(panel));
    cached->AddChild(std::move(circle));
    cached->AddChild(std::move(polygon));
    parent->AddChild(std::move(cached));
    context.AddRootChild(std::move(parent));
    label->SetFont(CreateTextLayoutFixture());
    label->SetText("AB"); // FontはCache外に置き、混在してもPainter順を維持します。
    context.AddRootChild(std::move(label));
    auto frame = [&context]()
    {
        context.BeginFrame({640.0f, 480.0f});
        context.AddFrameOverlayRect({0.0f, 0.0f}, {10.0f, 10.0f}, {0.1f, 0.2f, 0.3f, 1.0f});
        context.EndFrame();
    };
    auto verify = [&]()
    {
        frame();
        frame();
        frame();
        Check(context.GetLastFrameMetrics().DrawListCache.HitCount == 1u, "cache stable subtree hits");
        Check(context.GetLastFrameMetrics().DrawListCache.ReplayedCommandCount == 3u,
            "cache excludes sibling text and overlay");
        const auto snapshot = context.GetDrawList().GetCommands();
        const auto expectedMetrics = Raven::UITessellator::Measure(context.GetDrawList());
        cachedPtr->SetDrawListCacheEnabled(false);
        frame();
        CheckCachedCommandsEqual(snapshot, context.GetDrawList().GetCommands());
        const auto actualMetrics = Raven::UITessellator::Measure(context.GetDrawList());
        Check(expectedMetrics.VertexCount == actualMetrics.VertexCount && expectedMetrics.IndexCount == actualMetrics.IndexCount,
            "cache geometry population matches uncached");
        Check(cachedPtr->GetDrawListCacheRetainedBytes() == 0u, "disable releases snapshot storage");
        cachedPtr->SetDrawListCacheEnabled(true);
    };
    verify();
    panelPtr->SetBackgroundColor({0.7f, 0.3f, 0.1f, 1.0f});
    verify();
    parentPtr->SetOpacity(0.5f);
    parentPtr->SetTintColor({0.8f, 1.0f, 0.9f, 1.0f});
    verify();
    parentPtr->SetScale({1.5f, 0.8f});
    parentPtr->SetRotation(0.2f);
    verify();
    parentPtr->SetPosition({17.0f, 9.0f});
    parentPtr->SetClipChildren(true);
    cachedPtr->SetClipSelf(true);
    verify();
    cachedPtr->SetSize({140.0f, 90.0f});
    panelPtr->SetPosition({2.0f, 3.0f});
    verify();
    polygonPtr->SetPoints({{1.0f, 2.0f}, {18.0f, 2.0f}, {1.0f, 15.0f}});
    cachedPtr->BringChildToFront(panelPtr);
    verify();
    context.SetTheme(Raven::UITheme::CreateDefaultLight());
    verify();
    cachedPtr->SetPreferredSizeDIP({100.0f, 70.0f});
    context.SetDPIScale(1.5f, 2.0f);
    verify();
    cachedPtr->SetVisible(false);
    frame();
    Check(context.GetLastFrameMetrics().DrawListCache.HitCount == 0u, "hidden subtree does not replay");
    cachedPtr->SetVisible(true);
    verify();

    // 動的なSubtreeを毎Frame再コピーしないことをCounterでも確認します。
    for (int iteration = 0; iteration < 8; ++iteration)
    {
        panelPtr->SetOpacity(iteration % 2 == 0 ? 0.4f : 0.8f);
        frame();
        Check(context.GetLastFrameMetrics().DrawListCache.HitCount == 0u &&
            context.GetLastFrameMetrics().DrawListCache.CaptureCount == 0u,
            "dynamic subtree avoids snapshot copies");
    }
    frame();
    frame();
    Check(context.GetLastFrameMetrics().DrawListCache.HitCount == 1u, "stable subtree resumes cache");

    // Layout親の外側の変更による移動も、Arrange時の失効で更新します。
    parentPtr->SetLayoutMode(Raven::UILayoutMode::Vertical);
    auto spacer = Raven::CreateScope<Raven::UIElement>();
    auto* spacerPtr = spacer.get();
    spacer->SetSize({30.0f, 20.0f});
    parentPtr->AddChild(std::move(spacer));
    parentPtr->BringChildToFront(cachedPtr);
    verify();
    spacerPtr->SetSize({30.0f, 40.0f});
    verify();

    // Contextの所有権を移しても、旧WindowのClip/DPIを再利用しません。
    Raven::UIContext destination;
    destination.SetDPIScale(2.0f, 1.0f);
    Check(context.TransferRootChildTo(destination, parentPtr), "cached subtree context transfer");
    destination.BeginFrame({500.0f, 300.0f});
    destination.EndFrame();
    Check(destination.GetLastFrameMetrics().DrawListCache.HitCount == 0u, "transfer invalidates old snapshot");
    Check(destination.TransferRootChildTo(context, parentPtr), "cached subtree return transfer");
    verify();

    class Untracked final : public Raven::UIElement
    {
    public:
        float Red = 0.2f;
    protected:
        void OnBuildDrawList(Raven::UIDrawList& list, const Raven::math::Vec2& position) const override
        {
            list.AddRect(position, position + Raven::math::Vec2(5.0f, 5.0f), {Red, 0.0f, 0.0f, 1.0f});
        }
    };
    auto unknown = Raven::CreateScope<Untracked>();
    auto* unknownPtr = unknown.get();
    cachedPtr->AddChild(std::move(unknown));
    for (int iteration = 0; iteration < 3; ++iteration)
    {
        frame();
    }
    Check(context.GetLastFrameMetrics().DrawListCache.HitCount == 0u &&
        context.GetLastFrameMetrics().DrawListCache.RejectedCount == 1u,
        "unknown subclass invalidates cached eligibility");
    unknownPtr->Red = 0.9f; // Dirty通知なしでも通常生成なので表示更新を失いません。
    frame();
    const auto current = context.GetDrawList().GetCommands();
    cachedPtr->SetDrawListCacheEnabled(false);
    frame();
    CheckCachedCommandsEqual(current, context.GetDrawList().GetCommands());
    cachedPtr->SetDrawListCacheEnabled(true);
    cachedPtr->RemoveChild(unknownPtr);
    verify(); // 未対応の子の除去後に型監査をやり直します。

    // ネストしたCacheの保持メモリは、祖先Hitで走査を省略しても集計から消えません。
    panelPtr->SetDrawListCacheEnabled(true);
    frame();
    frame();
    frame();
    Check(context.GetLastFrameMetrics().DrawListCacheRetainedBytes ==
        cachedPtr->GetDrawListCacheRetainedBytes() + panelPtr->GetDrawListCacheRetainedBytes(),
        "nested snapshot storage reported on ancestor hit");
    panelPtr->SetDrawListCacheEnabled(false);
    cachedPtr->SetDrawListCacheEnabled(false);
    frame();
    Check(context.GetLastFrameMetrics().DrawListCacheRetainedBytes == 0u, "all cache storage released");
}

void TestUIDrawListCacheResources()
{
    // 一般のRangeコピーはRefを保持しますが、M2のCacheは可変Resource Commandを採用しません。
    auto font = CreateTextLayoutFixture();
    auto asset = font->GetTexture();
    std::weak_ptr<Raven::TextureAsset> lifetime = asset;
    Raven::UIDrawList source;
    Raven::UIDrawList copy;
    source.AddImage({0.0f, 0.0f}, {8.0f, 8.0f}, asset);
    copy.AppendRange(source);
    copy.AppendRange(copy); // 自己追加は安全に無視します。
    source.Clear();
    font.reset();
    asset.reset();
    Check(lifetime.expired() == false && copy.GetCommandCount() == 1u, "range copy retains texture ref");
    copy.Clear();
    Check(lifetime.expired(), "range clear releases texture ref");

    class ResourceEmitter final : public Raven::UIElement
    {
    public:
        Raven::Ref<Raven::TextureAsset> Asset;
    protected:
        bool SupportsDrawListCache() const override { return true; }
        void OnBuildDrawList(Raven::UIDrawList& list, const Raven::math::Vec2& position) const override
        {
            list.AddImage(position, position + Raven::math::Vec2(8.0f, 8.0f), Asset);
        }
    };
    Raven::UIContext context;
    auto emitter = Raven::CreateScope<ResourceEmitter>();
    auto* emitterPtr = emitter.get();
    font = CreateTextLayoutFixture();
    emitter->Asset = font->GetTexture();
    lifetime = emitter->Asset;
    font.reset();
    emitter->SetDrawListCacheEnabled(true);
    context.AddRootChild(std::move(emitter));
    for (int frame = 0; frame < 4; ++frame)
    {
        context.BeginFrame({64.0f, 64.0f});
        context.EndFrame();
    }
    Check(context.GetLastFrameMetrics().DrawListCache.HitCount == 0u &&
        context.GetLastFrameMetrics().DrawListCache.RejectedCount == 1u &&
        emitterPtr->GetDrawListCacheCommandCount() == 0u, "image commands never enter snapshot");
    context.DetachRootChild(emitterPtr).reset();
    context.BeginFrame({64.0f, 64.0f});
    context.EndFrame();
    Check(lifetime.expired(), "cache does not prolong mutable texture lifetime");
}

void TestUICacheOverlays()
{
    Raven::UIContext context;
    auto subtree = Raven::CreateScope<Raven::UIElement>();
    auto* cached = subtree.get();
    subtree->SetSize({80.0f, 60.0f});
    subtree->SetDrawListCacheEnabled(true);
    auto panel = Raven::CreateScope<Raven::UIPanel>();
    auto* target = panel.get();
    panel->SetSize({80.0f, 60.0f});
    subtree->AddChild(std::move(panel));
    context.AddRootChild(std::move(subtree));
    Check(context.SetTooltip(target, "cached target", nullptr, 0.0f), "cached tooltip registration");
    Raven::math::Vec4 overlayColor(0.2f, 0.3f, 0.4f, 1.0f);
    auto frame = [&](bool movePointer = false)
    {
        context.BeginFrame({240.0f, 180.0f});
        if (movePointer == true)
        {
            context.RouteMouseMove({10.0f, 10.0f});
        }
        context.AddFrameOverlayRect({0.0f, 0.0f}, {6.0f, 6.0f}, overlayColor);
        context.EndFrame();
    };
    frame(true);
    frame();
    frame();
    frame();
    Check(context.GetVisibleTooltip() != nullptr && context.GetLastFrameMetrics().DrawListCache.HitCount == 1u,
        "tooltip coexists with cached scene");
    auto snapshot = context.GetDrawList().GetCommands();
    cached->SetDrawListCacheEnabled(false);
    frame();
    CheckCachedCommandsEqual(snapshot, context.GetDrawList().GetCommands());
    cached->SetDrawListCacheEnabled(true);
    frame();
    frame();
    frame();
    overlayColor = {0.8f, 0.5f, 0.1f, 1.0f};
    frame();
    Check(context.GetDrawList().GetCommands().back().Color == overlayColor &&
        context.GetLastFrameMetrics().DrawListCache.HitCount == 1u, "frame overlay stays dynamic and last");

    auto popup = Raven::CreateScope<Raven::UIPanel>();
    popup->SetSize({20.0f, 20.0f});
    popup->SetPosition({15.0f, 15.0f});
    popup->SetBackgroundColor({0.0f, 0.9f, 0.0f, 1.0f});
    auto* popupPtr = context.AddPopup(std::move(popup));
    Check(context.OpenPopup(popupPtr), "popup opens over cached scene");
    frame();
    frame();
    frame();
    Check(context.GetLastFrameMetrics().DrawListCache.HitCount == 1u, "popup does not enter normal subtree cache");
    snapshot = context.GetDrawList().GetCommands();
    cached->SetDrawListCacheEnabled(false);
    frame();
    CheckCachedCommandsEqual(snapshot, context.GetDrawList().GetCommands());
    context.ClosePopup();
    cached->SetDrawListCacheEnabled(true);
    frame();
    frame();
    frame();
    Check(context.GetOpenPopup() == nullptr && context.GetLastFrameMetrics().DrawListCache.HitCount == 1u,
        "closing popup preserves cache path");
}

void CollectInspectorNumbers(Raven::UIElement& element, std::vector<Raven::UIInputNumber*>& output)
{
    if (auto* number = dynamic_cast<Raven::UIInputNumber*>(&element); number != nullptr)
    {
        output.push_back(number);
    }
    for (const auto& child : element.GetChildren())
    {
        CollectInspectorNumbers(*child, output);
    }
}
void PasteInspectorNumber(Raven::UIContext& context, Raven::UIInputNumber& number, const std::string& text)
{
    context.SetClipboard([text]() { return text; }, {});
    context.SetFocus(&number.GetInputText());
    Check(context.GetFocusedElement() == &number.GetInputText(), "inspector number receives focus");
    context.RouteKeyEvent(Press(Raven::UIKey::A, true));
    context.RouteKeyEvent(Press(Raven::UIKey::V, true));
}

void TestInputNumberComparisonSync()
{
    Raven::UIContext context;
    auto number = Raven::CreateScope<Raven::UIInputNumber>();
    auto* input = number.get();
    number->SetRange(-10.0, 10.0);
    number->SetValue(1.0);
    context.AddRootChild(std::move(number));
    PasteInspectorNumber(context, *input, "1.0");
    const auto selection = input->GetInputText().GetEditBuffer().GetSelection();
    Check(input->SetValueIfChanged(1.0) == false && input->SetRangeIfChanged(-10.0, 10.0) == false,
        "same numeric synchronization reports no reset");
    Check(input->GetEditText() == "1.0" && input->GetInputText().GetEditBuffer().GetSelection() == selection,
        "same numeric sync preserves text and caret");
    context.RouteKeyEvent(Press(Raven::UIKey::Z, true));
    Check(input->GetEditText() == "1", "same numeric sync preserves local text undo");
    context.ClearFocus();
    Check(input->SetValueIfChanged(3.0), "changed numeric sync updates value");
    CheckNear("changed numeric committed baseline", static_cast<float>(input->GetCommittedValue()), 3.0f);
    Check(input->SetRangeIfChanged(-2.0, 2.0), "changed numeric range sync clamps value");
    CheckNear("range clamped numeric value", static_cast<float>(input->GetValue()), 2.0f);
}

void TestInspectorControllerViewPull()
{
    Raven::Scene scene;
    auto first = scene.CreateEntity("Controller first");
    first.AddComponent<Raven::CameraComponent>().Camera.SetPerspective(0.9f, 0.1f, 100.0f);
    first.AddComponent<Raven::RigidBodyComponent>().SetMass(2.0f);
    first.AddComponent<Raven::ColliderComponent>();
    auto second = scene.CreateEntity("Controller second");
    Raven::Scene* active = &scene;
    Raven::InspectorSelection selection{first, 1u};
    Raven::SetEditorCommandHistoryScene(active);
    Raven::UIContext context;
    Raven::UIContext auxiliary;
    Raven::InspectorController controller;
    Raven::InspectorRavenPanel panel;
    controller.Bind(panel, [&]() { return active; }, [&]() { return selection; });
    int pulls = 0;
    panel.SetSnapshotProvider([&]() { ++pulls; return controller.PullSnapshot(); });
    Check(panel.Attach(context, nullptr), "controller view attaches");
    for (int warm = 0; warm < 3; ++warm)
    {
        panel.Update();
        context.BeginFrame({1600.0f, 1000.0f});
        context.EndFrame();
    }
    std::vector<Raven::UIInputNumber*> numbers;
    CollectInspectorNumbers(*panel.GetRootElement(), numbers);
    Check(numbers.size() == 36u, "controller view exposes existing transform camera physics fields");
    auto* x = numbers[0u];
    const int beforePulls = pulls;
    Check(x->GetInputText().IsMeasureDirty() == false, "inspector starts with measured numeric text");
    for (int frame = 0; frame < 60; ++frame)
    {
        panel.Update();
    }
    Check(pulls - beforePulls == 60, "view pulls exactly once per update");
    Check(x->GetInputText().IsMeasureDirty() == false &&
        numbers[9u]->GetInputText().IsMeasureDirty() == false, "unchanged pull avoids text/range reset layout");

    PasteInspectorNumber(context, *x, "1");
    PasteInspectorNumber(context, *x, "12");
    CheckNear("controller previews current model", first.GetComponent<Raven::TransformComponent>().Position.x, 12.0f);
    Check(Raven::CanUndoEditorCommand() == false, "controller preview does not append history");
    first.GetComponent<Raven::TransformComponent>().Position.y = 7.0f;
    PasteInspectorNumber(context, *x, "1e-");
    panel.Update();
    Check(x->GetEditText() == "1e-", "pull preserves incomplete focused text");
    CheckNear("pull updates other model field", static_cast<float>(numbers[1u]->GetValue()), 7.0f);
    PasteInspectorNumber(context, *x, "18");
    context.RouteKeyEvent(Press(Raven::UIKey::Enter));
    context.RouteKeyEvent(Press(Raven::UIKey::Enter));
    context.ClearFocus();
    Check(Raven::UndoEditorCommand(), "controller edit has one undo command");
    CheckNear("controller undo starts at first preview", first.GetComponent<Raven::TransformComponent>().Position.x, 0.0f);
    Check(Raven::CanUndoEditorCommand() == false, "multiple previews enter and blur remain one command");
    Check(Raven::RedoEditorCommand(), "controller redo works");
    CheckNear("controller redo uses live after model", first.GetComponent<Raven::TransformComponent>().Position.y, 7.0f);
    first.GetComponent<Raven::TransformComponent>().Position.x = 33.0f;
    panel.Update();
    CheckNear("unfocused pull reflects external update", static_cast<float>(x->GetValue()), 33.0f);

    Raven::ClearEditorCommandHistory();
    panel.Update();
    auto* root = panel.GetRootElement();
    auxiliary.AddRootChild(context.DetachRootChild(root));
    PasteInspectorNumber(auxiliary, *x, "41");
    panel.Update();
    Check(x->GetEditText() == "41", "moved view pulls from current context focus");
    auxiliary.RouteKeyEvent(Press(Raven::UIKey::Enter));
    auxiliary.ClearFocus();
    Check(Raven::UndoEditorCommand(), "moved controller view undo");
    CheckNear("moved undo baseline", first.GetComponent<Raven::TransformComponent>().Position.x, 33.0f);
    Check(Raven::CanUndoEditorCommand() == false, "moved edit has one history entry");
    Check(Raven::RedoEditorCommand(), "moved controller view redo");

    PasteInspectorNumber(auxiliary, *x, "1e-");
    selection = {second, 1u};
    auto requested = *Raven::CaptureInspectorSnapshot(first).Transform;
    requested.Position.x = 90.0f;
    Check(controller.PreviewTransform(first.GetHandle(), requested) == false,
        "selection change rejects stale request before pull");
    panel.Update();
    CheckNear("selection switch resets input baseline", static_cast<float>(x->GetValue()), 0.0f);
    Check(x->GetEditText() == "0", "selection switch discards old incomplete input");
    auxiliary.RouteKeyEvent(Press(Raven::UIKey::Enter));
    auxiliary.ClearFocus();
    CheckNear("selection switch does not edit new entity", second.GetComponent<Raven::TransformComponent>().Position.x, 0.0f);
    Check(Raven::UndoEditorCommand() && Raven::CanUndoEditorCommand() == false,
        "selection switch did not append old session command");

    selection = {first, 1u};
    panel.Update();
    const auto singleRevision = controller.PullSnapshot().SelectionRevision;
    selection.Count = 2u;
    Check(controller.PreviewTransform(first.GetHandle(), requested) == false, "multiple selection rejects writes before pull");
    const auto multiple = controller.PullSnapshot();
    Check(multiple.HasSelection && multiple.SelectionCount == 2u && multiple.SelectionValid == false &&
        multiple.Transform.has_value() == false && multiple.SelectionRevision != singleRevision,
        "multiple selection is explicit and not editable");
    panel.Update();
    selection.Count = 1u;
    panel.Update();

    Raven::ClearEditorCommandHistory();
    panel.Update();
    PasteInspectorNumber(auxiliary, *numbers[9u], "0.8");
    CheckNear("camera edit previews through controller", first.GetComponent<Raven::CameraComponent>().Camera.GetPerspectiveVerticalFov(), 0.8f);
    first.RemoveComponent<Raven::CameraComponent>();
    panel.Update();
    Check(Raven::CanUndoEditorCommand() == false, "component removal focus loss does not commit old edit");
    first.AddComponent<Raven::CameraComponent>().Camera.SetPerspective(0.7f, 0.1f, 100.0f);
    panel.Update();
    CheckNear("replacement component gets new baseline", static_cast<float>(numbers[9u]->GetCommittedValue()), 0.7f);

    // 主要数値Controlの実Callback接続も、ViewのStep→Preview→Commit→Undoで通します。
    Raven::ClearEditorCommandHistory();
    panel.Update();
    const float fovBeforeStep = first.GetComponent<Raven::CameraComponent>().Camera.GetPerspectiveVerticalFov();
    numbers[9u]->Increment();
    numbers[9u]->Commit();
    Check(first.GetComponent<Raven::CameraComponent>().Camera.GetPerspectiveVerticalFov() > fovBeforeStep,
        "bound camera step previews model");
    Check(Raven::UndoEditorCommand() && Raven::CanUndoEditorCommand() == false, "bound camera step commits once");
    CheckNear("bound camera step undo", first.GetComponent<Raven::CameraComponent>().Camera.GetPerspectiveVerticalFov(), fovBeforeStep);
    panel.Update();
    const float massBeforeStep = first.GetComponent<Raven::RigidBodyComponent>().Mass;
    numbers[12u]->Increment();
    numbers[12u]->Commit();
    Check(first.GetComponent<Raven::RigidBodyComponent>().Mass > massBeforeStep, "bound body step previews model");
    Check(Raven::UndoEditorCommand() && Raven::CanUndoEditorCommand() == false, "bound body step commits once");
    CheckNear("bound body step undo", first.GetComponent<Raven::RigidBodyComponent>().Mass, massBeforeStep);
    panel.Update();
    const float offsetBeforeStep = first.GetComponent<Raven::ColliderComponent>().Offset.x;
    numbers[21u]->Increment();
    numbers[21u]->Commit();
    Check(first.GetComponent<Raven::ColliderComponent>().Offset.x > offsetBeforeStep, "bound collider step previews model");
    Check(Raven::UndoEditorCommand() && Raven::CanUndoEditorCommand() == false, "bound collider step commits once");
    CheckNear("bound collider step undo", first.GetComponent<Raven::ColliderComponent>().Offset.x, offsetBeforeStep);

    selection = {second, 1u};
    panel.Update();
    const auto destroyed = second.GetHandle();
    scene.DestroyEntity(second);
    Check(controller.PreviewTransform(destroyed, requested) == false, "destroy rejects request before pull");
    const auto dead = controller.PullSnapshot();
    Check(dead.HasSelection && dead.SelectionValid == false, "destroyed selection remains diagnostic value");
    panel.Update();
    auto replacement = scene.CreateEntity("Replacement");
    selection = {replacement, 1u};
    panel.Update();
    Check(controller.PreviewTransform(destroyed, requested) == false, "reused entity index does not accept old generation");
    panel.Detach();
    controller.Unbind(panel);
    Check(controller.PullSnapshot().HasSelection == false && controller.PreviewTransform(replacement.GetHandle(), requested) == false,
        "unbind disconnects readers and actions");
    Raven::SetEditorCommandHistoryScene(nullptr);
}

void TestInspectorControllerCommands()
{
    Raven::Scene scene;
    auto entity = scene.CreateEntity("Controller commands");
    entity.AddComponent<Raven::CameraComponent>().Camera.SetPerspective(0.9f, 0.1f, 100.0f);
    entity.AddComponent<Raven::RigidBodyComponent>().SetMass(2.0f);
    entity.AddComponent<Raven::ColliderComponent>();
    Raven::InspectorSelection selection{entity, 1u};
    Raven::SetEditorCommandHistoryScene(&scene);
    Raven::InspectorController controller;
    Raven::InspectorRavenPanel view;
    controller.Bind(view, [&]() { return &scene; }, [&]() { return selection; });
    auto snapshot = controller.PullSnapshot();
    auto beforeCamera = *snapshot.Camera;
    auto camera = beforeCamera;
    camera.NearClip = 5.0f;
    camera.FarClip = 0.1f;
    Check(controller.PreviewCamera(entity.GetHandle(), camera) == false, "invalid camera preview is rejected");
    camera = beforeCamera;
    camera.VerticalFov = 0.7f;
    Check(controller.PreviewCamera(entity.GetHandle(), camera), "camera controller preview");
    Check(Raven::CanUndoEditorCommand() == false, "camera preview has no history");
    Check(controller.CommitCamera(entity.GetHandle(), beforeCamera), "camera controller commit");
    Check(Raven::UndoEditorCommand(), "camera controller undo");
    CheckNear("camera controller undo value", entity.GetComponent<Raven::CameraComponent>().Camera.GetPerspectiveVerticalFov(), 0.9f);
    Check(Raven::RedoEditorCommand(), "camera controller redo");

    auto other = scene.CreateEntity("Other camera");
    other.AddComponent<Raven::CameraComponent>().Primary = true;
    entity.GetComponent<Raven::CameraComponent>().Primary = false;
    Check(controller.SetPrimaryCamera(entity.GetHandle()), "primary camera through controller");
    Check(Raven::UndoEditorCommand(), "primary camera undo");
    Check(entity.GetComponent<Raven::CameraComponent>().Primary == false && other.GetComponent<Raven::CameraComponent>().Primary,
        "primary camera undo preserves other camera");
    auto beforeBody = *controller.PullSnapshot().RigidBody;
    auto body = beforeBody;
    body.Mass = 7.0f;
    Check(controller.PreviewRigidBody(entity.GetHandle(), Raven::InspectorRigidBodyField::Mass, body), "body controller preview");
    Check(controller.CommitRigidBody(entity.GetHandle(), Raven::InspectorRigidBodyField::Mass, beforeBody), "body controller commit");
    Check(Raven::UndoEditorCommand(), "body controller undo");
    CheckNear("body controller undo mass", entity.GetComponent<Raven::RigidBodyComponent>().Mass, 2.0f);
    Check(Raven::RedoEditorCommand(), "body controller redo");
    body = *controller.PullSnapshot().RigidBody;
    body.Type = Raven::BodyType::Static;
    Check(controller.ChangeRigidBody(entity.GetHandle(), Raven::InspectorRigidBodyField::Type, body), "body type command through controller");
    Check(controller.PreviewRigidBody(entity.GetHandle(), Raven::InspectorRigidBodyField::Mass, body) == false,
        "static body mass safety retained");
    Check(Raven::UndoEditorCommand(), "body type undo");
    Check(entity.GetComponent<Raven::RigidBodyComponent>().Type == Raven::BodyType::Dynamic, "body type undo restores type");
    CheckNear("body type undo preserves mass", entity.GetComponent<Raven::RigidBodyComponent>().Mass, 7.0f);
    body = *controller.PullSnapshot().RigidBody;
    const bool oldGravity = body.UseGravity;
    body.UseGravity = oldGravity == false;
    Check(controller.ChangeRigidBody(entity.GetHandle(), Raven::InspectorRigidBodyField::UseGravity, body), "body bool change command");
    Check(Raven::UndoEditorCommand(), "body bool undo");
    Check(entity.GetComponent<Raven::RigidBodyComponent>().UseGravity == oldGravity, "body bool restored");

    auto beforeCollider = *controller.PullSnapshot().Collider;
    auto collider = beforeCollider;
    collider.Offset = {0.3f, 0.2f, 0.1f};
    Check(controller.PreviewCollider(entity.GetHandle(), Raven::InspectorColliderField::Offset, collider), "collider controller preview");
    Check(controller.CommitCollider(entity.GetHandle(), Raven::InspectorColliderField::Offset, beforeCollider), "collider controller commit");
    Check(Raven::UndoEditorCommand(), "collider controller undo");
    CheckNear("collider controller undo value", entity.GetComponent<Raven::ColliderComponent>().Offset.x, beforeCollider.Offset.x);
    collider = *controller.PullSnapshot().Collider;
    collider.IsTrigger = collider.IsTrigger == false;
    Check(controller.ChangeCollider(entity.GetHandle(), Raven::InspectorColliderField::IsTrigger, collider), "collider trigger change command");
    Check(Raven::UndoEditorCommand(), "collider trigger undo");
    Check(entity.GetComponent<Raven::ColliderComponent>().IsTrigger == beforeCollider.IsTrigger, "trigger restored");
    controller.Unbind(view);
    Raven::SetEditorCommandHistoryScene(nullptr);
}

void TestInspectorControllerSceneReuse()
{
    alignas(Raven::Scene) std::byte storage[sizeof(Raven::Scene)];
    Raven::Scene* active = std::construct_at(reinterpret_cast<Raven::Scene*>(storage));
    auto oldEntity = active->CreateEntity("Old scene");
    Raven::InspectorSelection selection{oldEntity, 1u};
    Raven::SetEditorCommandHistoryScene(active);
    Raven::UIContext context;
    Raven::InspectorController controller;
    Raven::InspectorRavenPanel view;
    controller.Bind(view, [&]() { return active; }, [&]() { return selection; });
    Check(view.Attach(context, nullptr), "reuse view attaches");
    view.Update();
    const auto oldSnapshot = controller.PullSnapshot();
    std::vector<Raven::UIInputNumber*> inputs;
    CollectInspectorNumbers(*view.GetRootElement(), inputs);
    PasteInspectorNumber(context, *inputs[0u], "5");
    CheckNear("old scene preview", oldEntity.GetComponent<Raven::TransformComponent>().Position.x, 5.0f);
    controller.ResetPresentation(); // Applicationの旧Scene破棄前通知と同じ境界。
    Raven::SetEditorCommandHistoryScene(nullptr);
    active->OnDestroy();
    std::destroy_at(active);
    active = std::construct_at(reinterpret_cast<Raven::Scene*>(storage));
    auto fresh = active->CreateEntity("New scene");
    Check(fresh.GetHandle() == oldEntity.GetHandle(), "same address scene also reuses handle");
    fresh.GetComponent<Raven::TransformComponent>().Position.x = 88.0f;
    selection = {fresh, 1u};
    Raven::SetEditorCommandHistoryScene(active);
    Check(controller.CommitTransform(oldEntity.GetHandle(), *oldSnapshot.Transform) == false,
        "old edit refused before first new scene pull");
    view.Update();
    Check(controller.PullSnapshot().SelectionRevision != oldSnapshot.SelectionRevision,
        "same address same handle receives a new view revision");
    Check(inputs[0u]->GetEditText() == "88", "new scene discards old focused buffer");
    context.RouteKeyEvent(Press(Raven::UIKey::Enter));
    context.ClearFocus();
    Check(Raven::CanUndoEditorCommand() == false, "old session cannot commit to replacement scene");
    CheckNear("replacement scene remains unchanged", fresh.GetComponent<Raven::TransformComponent>().Position.x, 88.0f);
    view.Detach();
    controller.Unbind(view);
    Raven::SetEditorCommandHistoryScene(nullptr);
    active->OnDestroy();
    std::destroy_at(active);
    active = nullptr;
}

void TestInspectorControllerRebind()
{
    Raven::Scene firstScene;
    Raven::Scene secondScene;
    auto first = firstScene.CreateEntity("First binding");
    auto second = secondScene.CreateEntity("Second binding");
    second.GetComponent<Raven::TransformComponent>().Position.x = 88.0f;
    Check(first.GetHandle() == second.GetHandle(), "rebind fixture reuses handle across scenes");
    Raven::UIContext context;
    Raven::InspectorController firstController;
    Raven::InspectorController secondController;
    Raven::InspectorRavenPanel view;
    Raven::SetEditorCommandHistoryScene(&firstScene);
    firstController.Bind(view, [&]() { return &firstScene; }, [&]() { return Raven::InspectorSelection{first, 1u}; });
    Check(view.Attach(context, nullptr), "rebind view attaches");
    view.Update();
    std::vector<Raven::UIInputNumber*> inputs;
    CollectInspectorNumbers(*view.GetRootElement(), inputs);
    PasteInspectorNumber(context, *inputs[0u], "5");
    firstController.Unbind(view);
    Check(Raven::CanUndoEditorCommand() == false, "unbind does not commit pending preview");
    Raven::SetEditorCommandHistoryScene(&secondScene);
    secondController.Bind(view, [&]() { return &secondScene; }, [&]() { return Raven::InspectorSelection{second, 1u}; });
    view.Update();
    Check(inputs[0u]->GetEditText() == "88", "new controller resets old view even if local revision and handle match");
    context.SetFocus(&inputs[0u]->GetInputText());
    context.RouteKeyEvent(Press(Raven::UIKey::Enter));
    context.ClearFocus();
    Check(Raven::CanUndoEditorCommand() == false, "new controller does not inherit old pending command");
    CheckNear("new binding model unchanged", second.GetComponent<Raven::TransformComponent>().Position.x, 88.0f);
    view.Detach();
    secondController.Unbind(view);
    Raven::SetEditorCommandHistoryScene(nullptr);
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 2 && std::string(argv[1]) == "--measure-ui-scene-hierarchy")
    {
        MeasureLargeSceneHierarchy();
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--update-ui-snapshots")
    {
        TestUIDrawSnapshot(true);
        return 0;
    }
    TestUIDrawSnapshot();
    if (argc == 2 && std::string(argv[1]) == "--measure-ui-geometry")
    {
        TestUIGeometryBuilder();
        MeasureUIGeometryBatches();
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--measure-ui-widgets")
    {
        TestUIAllocationMeasurement();
        TestUIWidgetLifecycleMeasurements();
        return 0;
    }
    Raven::tests::RunEditorSceneLifetimeSelfTests();
#ifndef NDEBUG
    // 既存Snapshot自己テストはassert内のAttachを含むため、assert有効構成で実行します。
    Raven::tests::RunInspectorSnapshotSelfTests();
#endif
    TestInspectorControllerRebind();
    TestInputNumberComparisonSync();
    TestInspectorControllerViewPull();
    TestInspectorControllerCommands();
    TestInspectorControllerSceneReuse();
    TestUICacheOverlays();
    TestUIDrawListCache();
    TestUIDrawListCacheResources();
    TestUIDirtyInvalidation();
    TestTextLayoutMeasurement();
    TestUILabelTextReflow();
    TestUILabelGlyphClipTransform();
    TestUIImageRenderTargetContract();
    TestUIFrameMetrics();
    TestUIGeometryBuilder();
    TestWindowFramebufferMetrics();
    TestRuntimeToolkitNavigation();
    TestTabSystem();
    TestDragDropRouting();
    TestTreeViewDragDrop();
    TestTreeViewCrossDrop();
    TestTreeViewEmptyAreaDrop();
    TestTreeViewDragAutoScroll();
    TestTreeViewNoOpDrop();
    TestTreeViewLastChildNoOpDrop();
    TestTreeViewDragAutoExpand();
    TestTextEditBuffer();
    TestInputNumber();
    TestInputEventRouting();
    TestContextClipboard();
    TestInspectorCommitHistoryRouting();
    TestWindowUIKeyRouting();
    TestInputProviderLifetime();
    TestDetachedInspectorViewport();
    TestPopupRouting();
    TestEditorShortcutRouting();
    TestComboBox();
    TestTooltip();
    TestPopupOutsideClickConsumption();
    TestComboBoxKeyboardBoundaries();
    TestTooltipDelayAndReset();
    TestTreeView();
    TestLargeTreeViewport();
    TestTable();
    // 共通Scrollbar幾何: HeaderなしTreeとHeaderありTableでTrack原点だけが異なります。
    Raven::UIScrollBarMetrics metrics{ 48.0f, 72.0f, 0.0f };
    Check(metrics.IsVisible(), "scrollbar metrics visible");
    CheckNear("scrollbar metrics max", metrics.MaxOffset(), 24.0f);
    CheckNear("scrollbar metrics thumb", metrics.ThumbLength(), 32.0f);
    CheckNear("scrollbar metrics start", metrics.ThumbStart(), 0.0f);
    CheckNear("scrollbar metrics drag end", metrics.OffsetFromThumbStart(16.0f), 24.0f);
    metrics.Offset = 12.0f;
    CheckNear("scrollbar metrics middle", metrics.ThumbStart(), 8.0f);
    metrics.Content = 24.0f;
    Check(metrics.IsVisible() == false, "scrollbar metrics hidden");
    CheckNear("scrollbar metrics no scroll", metrics.OffsetFromThumbStart(16.0f), 0.0f);

    // Widget個別ClipはWorld Transform後に親Clipと交差することを検証します。
    Raven::UIDrawList clipDrawList;
    clipDrawList.AddRect(Raven::math::Vec2(0.0f, 0.0f),
        Raven::math::Vec2(20.0f, 20.0f),
        Raven::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f));
    Raven::UIRect localClip;
    localClip.Min = Raven::math::Vec2(2.0f, 3.0f);
    localClip.Max = Raven::math::Vec2(12.0f, 13.0f);
    clipDrawList.ApplyClip(0u, Raven::UIClipRect::FromRect(localClip));
    Raven::UITransform2D clipTransform = Raven::UITransform2D::Identity();
    clipTransform.Translation = Raven::math::Vec2(10.0f, 20.0f);
    clipDrawList.ApplyTransform(0u, clipTransform);
    Raven::UIRect ancestorClip;
    ancestorClip.Min = Raven::math::Vec2(15.0f, 20.0f);
    ancestorClip.Max = Raven::math::Vec2(40.0f, 40.0f);
    clipDrawList.ApplyClip(0u, Raven::UIClipRect::FromRect(ancestorClip));
    CheckNear("transformed cell clip min x", clipDrawList.GetCommands()[0u].Clip.Rect.Min.x, 15.0f);
    CheckNear("transformed cell clip min y", clipDrawList.GetCommands()[0u].Clip.Rect.Min.y, 23.0f);
    CheckNear("transformed cell clip max x", clipDrawList.GetCommands()[0u].Clip.Rect.Max.x, 22.0f);
    CheckNear("transformed cell clip max y", clipDrawList.GetCommands()[0u].Clip.Rect.Max.y, 33.0f);

    Raven::UIDrawList drawList;
    Raven::UIElement root;
    root.SetLayoutMode(Raven::UILayoutMode::Vertical);
    root.SetPreferredSize(Raven::math::Vec2(60.0f, 0.0f));
    root.SetPadding(5.0f);
    root.SetSpacing(3.0f);

    auto container = std::make_unique<Raven::UIElement>();
    container->SetLayoutMode(Raven::UILayoutMode::Vertical);
    container->SetHorizontalAlignment(Raven::UIAlignment::Stretch);
    container->SetPadding(2.0f);

    auto wrapping = std::make_unique<WrappingElement>();
    wrapping->SetHorizontalAlignment(Raven::UIAlignment::Stretch);
    WrappingElement* wrappingPtr = wrapping.get();
    container->AddChild(std::move(wrapping));

    auto sibling = std::make_unique<Raven::UIElement>();
    sibling->SetPreferredSize(Raven::math::Vec2(10.0f, 7.0f));
    Raven::UIElement* siblingPtr = sibling.get();
    container->AddChild(std::move(sibling));

    Raven::UIElement* containerPtr = root.AddChild(std::move(container));
    root.BuildDrawList(drawList);

    // Root content幅50、Container content幅46なので仮想テキストは3行になります。
    CheckNear("wrappingPtr->GetDesiredSize().y", wrappingPtr->GetDesiredSize().y, 30.0f);
    CheckNear("containerPtr->GetDesiredSize().y", containerPtr->GetDesiredSize().y, 41.0f);
    CheckNear("root.GetDesiredSize().y", root.GetDesiredSize().y, 51.0f);
    CheckNear("siblingPtr->GetPosition().y", siblingPtr->GetPosition().y, 32.0f);

    // さらに幅を縮めた場合も、古い高さを流用せず5行へ増加することを確認します。
    root.SetPreferredSize(Raven::math::Vec2(35.0f, 0.0f));
    root.BuildDrawList(drawList);
    CheckNear("narrow wrapping height", wrappingPtr->GetDesiredSize().y, 50.0f);
    CheckNear("narrow container height", containerPtr->GetDesiredSize().y, 61.0f);
    CheckNear("narrow root height", root.GetDesiredSize().y, 71.0f);
    CheckNear("narrow sibling position", siblingPtr->GetPosition().y, 52.0f);

    // Rootの幅変更による再Measureで、子と親の高さ・Sibling位置が揃って更新されます。
    root.SetPreferredSize(Raven::math::Vec2(120.0f, 0.0f));
    root.BuildDrawList(drawList);
    CheckNear("wrappingPtr->GetDesiredSize().y", wrappingPtr->GetDesiredSize().y, 10.0f);
    CheckNear("containerPtr->GetDesiredSize().y", containerPtr->GetDesiredSize().y, 21.0f);
    CheckNear("root.GetDesiredSize().y", root.GetDesiredSize().y, 31.0f);
    CheckNear("siblingPtr->GetPosition().y", siblingPtr->GetPosition().y, 12.0f);

    // Measure対象外の子もArrangeには参加します。親の高さだけが減ることを検証します。
    siblingPtr->SetAffectsParentMeasure(false);
    root.BuildDrawList(drawList);
    CheckNear("excluded container height", containerPtr->GetDesiredSize().y, 14.0f);
    CheckNear("excluded root height", root.GetDesiredSize().y, 24.0f);
    CheckNear("excluded sibling position", siblingPtr->GetPosition().y, 12.0f);

    siblingPtr->SetAffectsParentMeasure(true);
    root.BuildDrawList(drawList);
    CheckNear("restored container height", containerPtr->GetDesiredSize().y, 21.0f);
    CheckNear("restored root height", root.GetDesiredSize().y, 31.0f);

    // Marginは外側の必要高さにだけ加算し、折り返し自体の行数には影響しません。
    wrappingPtr->SetMargin(Raven::UIThickness(1.0f, 2.0f));
    root.BuildDrawList(drawList);
    CheckNear("margin wrapping height", wrappingPtr->GetDesiredSize().y, 10.0f);
    CheckNear("margin container height", containerPtr->GetDesiredSize().y, 25.0f);
    CheckNear("margin root height", root.GetDesiredSize().y, 35.0f);
    CheckNear("margin sibling position", siblingPtr->GetPosition().y, 16.0f);

    // 非表示の子はMeasure集約とArrangeの双方から除外されます。
    siblingPtr->SetVisible(false);
    root.BuildDrawList(drawList);
    CheckNear("hidden container height", containerPtr->GetDesiredSize().y, 18.0f);
    CheckNear("hidden root height", root.GetDesiredSize().y, 28.0f);
    TestMenuBarKeyboardAndLifetime();
    TestCollapsibleSectionVisibility();
    TestEditorDockLayoutPolicy();
    TestEditorDetachedLayoutSave();
    TestAnimationDebugActions();
    TestAnimationDebugSnapshot();
    TestAnimationDebugRavenPanel();
    TestDiagnosticsRavenPanel();
    TestDiagnosticDictionaryFontCoverage();
    TestSceneHierarchySnapshot();
    TestSceneHierarchyRenameCommand();
    TestSceneHierarchyReparentCommand();
    TestSceneHierarchyDeleteParentUndo();
    TestSceneHierarchyDeleteHistoryRemap();
    TestSceneHierarchyCreateRedoHistoryRemap();
    TestSceneHierarchyRavenPanel();
    TestCPUProfilerFrameAvailabilityReset();
    TestStatisticsUIRecording();
    TestUIAllocationMeasurement();
    TestUIWindowRecording();
    TestUIModernizationBaseline();
    TestUIDrawListCachePerformance();
    TestStatisticsActions();
    TestStatisticsSnapshot();
    TestStatisticsRavenPanel();
    TestStatisticsRecordingPanelLifecycle();
    TestUIImmediateContext();
    TestUITheme();
    TestButtonSharedStyle();
    TestDPIContextCoordinates();
    TestDPILayoutMetrics();
    TestDPISizeConstraints();
    TestDPIAbsolutePosition();
    TestDPILabelTypographyMetrics();
    TestDPIGlyphScale();
    TestDPIAtlasLabelBinding();
    TestDPIFontAutoRebind();
    TestDPIFontBatchRefresh();
    TestDPIFontBuildFailureDetails();
    TestDPIFontDataAndCapacityFailure();
    TestTextureDeviceUnavailableDiagnostic();
    TestDockLayout();
    TestDockSpace();
    TestDockContentLayout();
    TestStatisticsDockViewport();
    TestDockSharedFont();
    TestDockTabMultipleWindowRestore();
    TestDockTabMissingSourceFallback();
    TestDockTabWindowExtraction();
    TestDockTabOutsideDetachRequest();
    TestDockTabView();
    TestDockTabTransfer();
    TestDockCollapse();
    TestDockStructureSnapshot();
    TestDockFullSnapshot();
    TestDockSnapshotJson();
    TestDockSnapshotFileRecovery();
    TestDockRestoreFailurePreservesStructure();
#if defined(_WIN32)
    TestWindowsMouseMessageCoordinates();
#endif
    return 0;
}
