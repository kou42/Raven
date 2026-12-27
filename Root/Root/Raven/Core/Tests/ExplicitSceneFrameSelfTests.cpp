#include "Raven/Core/Tests/ExplicitSceneFrameSelfTests.h"

#include "Raven/Core/Application.h"
#include "Raven/Assets/TextureAsset.h"
#include "Raven/Assets/TextureAssetImporter.h"
#include "Raven/Assets/RHIShaderAsset.h"
#include "Raven/UI/Core/UIDrawList.h"
#include "Raven/UI/Core/UITextureView.h"
#include "Raven/UI/Rendering/ExplicitUIRenderer.h"
#include "Raven/Renderer/RHI/ISceneRuntime.h"
#include "Raven/Renderer/RHI/RHIClearContext.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"
#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"
#include "Raven/Renderer/RHI/RHISceneEffect.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"
#include "Raven/Renderer/RHI/RHISceneDrawItemBuilder.h"
#include "Raven/Renderer/RHI/RHISceneMeshRenderer.h"
#include "Raven/Renderer/RHI/RHIScenePipelineCache.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Camera/Camera.h"
#include "Raven/Renderer/Mesh/PrimitiveMeshFactory.h"
#include "Raven/Renderer/Shader/Shader.h"
#include "Raven/UI/Text/UIFontAtlas.h"
#include "Raven/Scene/Debug/EditorBackendComparisonScene.h"
#include "Raven/Scene/SceneCameraSystem.h"
#include "Raven/Diagnostics/DiagnosticMeasurement.h"
#include "Raven/Diagnostics/DiagnosticSink.h"
#include "Raven/Renderer/RendererFrameDiagnostics.h"
#include "Raven/Physics/SoftBody/SoftBodyCloth.h"
#include "Raven/Physics/SoftBody/SoftBodySelfCollision.h"
#include "Raven/Physics/SoftBody/SoftBodyParticleTriangleSelfCollision.h"

#include <cassert>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>
#include <sstream>

namespace Raven::tests
{
namespace
{
class SubsystemCaptureSink final : public Diagnostics::IDiagnosticSink
{
public:
    explicit SubsystemCaptureSink(std::vector<Diagnostics::DiagnosticEvent>& events) : m_Events(events) {}
    bool Write(const Diagnostics::DiagnosticEvent& event) override { m_Events.push_back(event); return true; }
    bool Flush() override { return true; }
private:
    std::vector<Diagnostics::DiagnosticEvent>& m_Events;
};

// OS Windowを作らず、OpenGL Frame開始の失敗と復帰を再現します。
// 最小化の待機はApplicationの責務であり、描画側の失敗判定を緩めない契約を確認します。
class MockOpenGLWindow final : public Window
{
public:
    bool ContextAvailable = true;
    bool ViewportAvailable = false;
    int ViewportCalls = 0;
    int PresentCalls = 0;
    void OnUpdate() override {}
    void PollEvents() override {}
    void Present() override { ++PresentCalls; }
    bool MakeContextCurrent() override { return ContextAvailable; }
    bool SetFramebufferViewport() override { ++ViewportCalls; return ViewportAvailable; }
    unsigned int GetWidth() const override { return 1280u; }
    unsigned int GetHeight() const override { return 720u; }
    RHIBackend GetBackend() const override { return RHIBackend::OpenGL; }
    WindowState GetState() const override { return WindowState::Normal; }
    void SetTitle(const std::string&) override {}
    void SetSize(unsigned int, unsigned int) override {}
    void SetPosition(int, int) override {}
    void Minimize() override {}
    void Maximize() override {}
    void Restore() override {}
    void SetFullscreen(bool) override {}
    void Show() override {}
    void Hide() override {}
    void Focus() override {}
    void* GetNativeWindow() const override { return nullptr; }
    void* GetPlatformWindowHandle() const override { return nullptr; }
    void SetEventCallback(const EventCallbackFn&) override {}
    void SetVSync(bool) override {}
    bool IsVSync() const override { return true; }
};
enum class Call
{
    Discard,
    Resize
};

// 実GPUを使わずAcquireの成否とDrawの呼び出し順を制御します。
class MockSceneFrameLifecycle final : public RHISceneFrameLifecycle
{
public:
    RHIFrameResult BeginResult = RHIFrameResult::Success;
    RHIFrameResult EndResult = RHIFrameResult::Success;
    RHIFrameResult PresentResult = RHIFrameResult::Success;
    std::vector<int> FinishCalls;
    int BeginCount = 0;
    int EndCount = 0;
    int PresentCount = 0;
    int AbortCount = 0;

    void AbortFrame() override { ++AbortCount; }

    RHIFrameResult BeginFrame() override
    {
        ++BeginCount;
        return BeginResult;
    }
    RHIFrameResult EndFrame() override
    {
        ++EndCount;
        FinishCalls.push_back(1);
        return EndResult;
    }
    RHIFrameResult Present() override
    {
        ++PresentCount;
        FinishCalls.push_back(2);
        return PresentResult;
    }
    bool Resize(uint32_t, uint32_t) override
    {
        return true;
    }
};

class MockGraphicsPipeline final : public RHIGraphicsPipeline
{
public:
    explicit MockGraphicsPipeline(RHIGraphicsPipelineSpecification specification)
        : m_Specification(std::move(specification))
    {
    }

    const RHIGraphicsPipelineSpecification& GetSpecification() const override
    {
        return m_Specification;
    }

private:
    RHIGraphicsPipelineSpecification m_Specification;
};

class MockDrawBuffer final : public RHIBuffer
{
public:
    explicit MockDrawBuffer(const RHIBufferSpecification& specification)
        : m_Specification(specification)
    {
    }

    bool SupportsInPlaceUpdate() const override { return CanUpdate; }
    bool TrySetData(const void*, std::size_t size, std::size_t offset) override
    {
        ++UpdateAttempts;
        return CanUpdate && FailUpdate == false && offset <= m_Specification.Size &&
            size <= m_Specification.Size - offset;
    }
    bool TryResize(std::size_t, const void*) override { return false; }
    const RHIBufferSpecification& GetSpecification() const override { return m_Specification; }

    int UpdateAttempts = 0;
    bool CanUpdate = true;
    bool FailUpdate = false;

private:
    RHIBufferSpecification m_Specification;
};

class MockDrawTexture final : public RHITexture
{
public:
    explicit MockDrawTexture(const RHITextureSpecification& specification = {})
        : m_Specification(specification)
    {
    }

    void SetData(const void*, std::size_t) override {}
    const RHITextureSpecification& GetSpecification() const override { return m_Specification; }

private:
    RHITextureSpecification m_Specification;
};

// native Deviceを生成せず、RendererがBackend別に構築したPipeline入力契約を記録します。
class MockPipelineDevice final : public RHIDevice
{
public:
    explicit MockPipelineDevice(RHIBackend backend)
        : m_Backend(backend)
    {
    }

    RHIBackend GetBackend() const override
    {
        return m_Backend;
    }

    Ref<RHIBuffer> CreateBuffer(const RHIBufferSpecification& specification, const void*) override
    {
        auto buffer = CreateRef<MockDrawBuffer>(specification);
        buffer->SetLifetime(GetIdentity());
        return buffer;
    }

    Ref<RHIGraphicsPipeline> CreateGraphicsPipeline(
        const RHIGraphicsPipelineSpecification& specification) override
    {
        Specifications.push_back(specification);
        return CreateRef<MockGraphicsPipeline>(specification);
    }

    bool GetGraphicsPipelineTarget(RHIGraphicsPipelineTarget& target) const override
    {
        target.ColorFormat = RHIColorFormat::BGRA8Unorm;
        target.DepthFormat = RHIDepthFormat::D32Float;
        target.SampleCount = 1u;
        return true;
    }

    Ref<RHITexture> CreateTexture(
        const RHITextureSpecification&, const void*, std::size_t) override
    {
        return nullptr;
    }

    bool PrepareSceneTextures(const std::vector<Ref<RHITexture>>&,
        const Ref<RHIGraphicsPipeline>&) override
    {
        return true;
    }

    std::vector<RHIGraphicsPipelineSpecification> Specifications;

private:
    RHIBackend m_Backend = RHIBackend::None;
};

RHIShaderBinary MakeShaderBinary(RHIShaderBinaryFormat format)
{
    RHIShaderBinary binary{};
    binary.Format = format;
    binary.Code = { 1u };
    return binary;
}
class MockColorShader final : public Shader
{
public:
    explicit MockColorShader(MaterialColorUniforms uniforms) : m_Uniforms(uniforms) {}
    MaterialColorUniforms GetMaterialColorUniforms() const override { return m_Uniforms; }
    void Bind() const override {}
    void Unbind() const override {}
    void SetInt(const std::string&, int) override {}
    void SetFloat(const std::string&, float) override {}
    void SetFloat3(const std::string&, float, float, float) override {}
    void SetFloat4(const std::string&, float, float, float, float) override {}

private:
    MaterialColorUniforms m_Uniforms;
};

void TestMaterialColorContract()
{
    const std::array<float, 4> white{1.0f, 1.0f, 1.0f, 1.0f};
    Material material(CreateRef<MockColorShader>(MaterialColorUniforms::TintAndAlpha));
    assert(material.GetBaseColor() == white);
    assert(material.GetSurfaceType() == MaterialSurfaceType::Opaque);

    material.SetUniform("u_Alpha", 0.25f);
    material.SetUniform("u_Tint", math::Vec3{1.5f, 0.5f, 0.0f});
    assert((material.GetBaseColor() == std::array<float, 4>{1.5f, 0.5f, 0.0f, 0.25f}));
    assert(material.GetSurfaceType() == MaterialSurfaceType::Transparent);
    material.SetUniform("u_Alpha", 1);
    material.SetAlpha(std::numeric_limits<float>::infinity());
    assert(material.GetAlpha() == 0.25f);
    material.SetRHITint({0.0f, 0.0f, 1.0f, 2.0f});
    assert((material.GetRHIProperties().Tint == std::array<float, 4>{0.0f, 0.0f, 1.0f, 1.0f}));
    material.SetSurfaceType(MaterialSurfaceType::Masked);
    material.SetAlpha(-0.5f);
    assert(material.GetAlpha() == 0.0f && material.GetSurfaceType() == MaterialSurfaceType::Masked);

    Material lit(CreateRef<MockColorShader>(MaterialColorUniforms::BaseColorFactor));
    lit.SetUniform("u_BaseColorFactor", math::Vec4{0.1f, 0.2f, 0.3f, 0.4f});
    assert((lit.GetRHIProperties().Tint == std::array<float, 4>{0.1f, 0.2f, 0.3f, 0.4f}));
    assert(lit.GetSurfaceType() == MaterialSurfaceType::Transparent);

    Material custom(CreateRef<MockColorShader>(MaterialColorUniforms::Custom));
    custom.SetUniform("u_Tint", math::Vec3{0.0f, 0.0f, 0.0f});
    custom.SetUniform("u_Alpha", 0.0f);
    custom.SetUniform("u_BaseColorFactor", math::Vec4{0.0f, 0.0f, 0.0f, 0.0f});
    assert(custom.GetBaseColor() == white && custom.GetSurfaceType() == MaterialSurfaceType::Opaque);
}

class MockTextureAssetDevice final : public RHIDevice
{
public:
    explicit MockTextureAssetDevice(const RHILifetimeToken& domain)
        : m_Domain(domain)
    {
    }

    RHIBackend GetBackend() const override { return RHIBackend::Vulkan; }
    RHIContextIdentity GetIdentity() const override { return {m_Domain, m_Context}; }
    Ref<RHIBuffer> CreateBuffer(const RHIBufferSpecification& specification, const void*) override
    {
        auto buffer = CreateRef<MockDrawBuffer>(specification);
        buffer->SetLifetime(GetIdentity(), true, true);
        return buffer;
    }
    bool SupportsTexture(const RHITextureSpecification& specification) const override
    {
        return SupportsBaseLevelRGBA8SampledTexture(specification);
    }
    Ref<RHITexture> CreateTexture(const RHITextureSpecification& specification,
        const void*, std::size_t) override
    {
        ++Creations;
        if (FailUpload == true)
        {
            return nullptr;
        }
        auto texture = CreateRef<MockDrawTexture>(specification);
        texture->SetLifetime(GetIdentity(), true);
        return texture;
    }

    bool PrepareSceneTextures(const std::vector<Ref<RHITexture>>&,
        const Ref<RHIGraphicsPipeline>&) override
    {
        return true;
    }

    void CloseContext() { m_Context.reset(); }
    void OpenContext() { m_Context = CreateRHILifetimeToken(); }
    bool FailUpload = false;
    int Creations = 0;

private:
    std::weak_ptr<const RHILifetimeMarker> m_Domain;
    RHILifetimeToken m_Context = CreateRHILifetimeToken();
};

void TestTextureAssetDeviceCache()
{
    auto mainDomain = CreateRHILifetimeToken();
    auto separateDomain = CreateRHILifetimeToken();
    MockTextureAssetDevice main(mainDomain);
    MockTextureAssetDevice auxiliary(mainDomain);
    MockTextureAssetDevice separate(separateDomain);
    TextureAssetPixelData pixels;
    pixels.Width = 1u;
    pixels.Height = 2u;
    pixels.Format = TextureFormat::RGBA8;
    pixels.Pixels.resize(8);
    pixels.AllowBaseLevelFallback = true;
    const auto asset = CreateRef<TextureAsset>("test RGBA8", nullptr, pixels);
    const auto view = UITextureView::FromAsset(asset, UITextureOrigin::BottomLeft);
    std::uint32_t x = 42u;
    std::uint32_t y = 42u;
    assert(view.TryMapLogicalUVToPixel({0.0f, 0.0f}, x, y) && x == 0u && y == 1u);

    main.FailUpload = true;
    assert(view.ResolveRHITexture(main) == nullptr);
    main.FailUpload = false;
    const auto first = view.ResolveRHITexture(main);
    assert(first != nullptr && main.Creations == 2);
    assert(first->GetSpecification().GenerateMips == false);
    assert(view.ResolveRHITexture(auxiliary) == first && auxiliary.Creations == 0);
    assert(view.ResolveRHITexture(separate) != first && separate.Creations == 1);
    main.CloseContext();
    main.OpenContext();
    assert(view.ResolveRHITexture(main) != first && main.Creations == 3);

    const std::weak_ptr<RHITexture> otherDeviceTexture = view.ResolveRHITexture(separate);
    separateDomain.reset();
    assert(otherDeviceTexture.expired());

    pixels.AllowBaseLevelFallback = false;
    const TextureAsset strict("strict mip", nullptr, pixels);
    assert(strict.CreateRHITexture(main) == nullptr && main.Creations == 3);
    pixels.Pixels.resize(7);
    assert(pixels.IsValid() == false);
    const TextureAsset malformed("malformed", nullptr, pixels);
    assert(malformed.CreateRHITexture(main) == nullptr && main.Creations == 3);
    assert(GetRHITextureDataSize(RHITextureFormat::RGBA8, UINT32_MAX, UINT32_MAX) == 0);

    pixels.Pixels.resize(8);
    pixels.GenerateMips = false;
    pixels.ColorSpace = RHITextureColorSpace::SRGB;
    const TextureAsset unsupportedColorSpace("unsupported sRGB", nullptr, pixels);
    assert(unsupportedColorSpace.CreateRHITexture(main) == nullptr && main.Creations == 3);
    pixels.ColorSpace = RHITextureColorSpace::Linear;
    pixels.Format = TextureFormat::RGB8;
    pixels.Pixels.resize(6);
    const TextureAsset unsupportedFormat("unsupported RGB8", nullptr, pixels);
    assert(unsupportedFormat.CreateRHITexture(main) == nullptr && main.Creations == 3);
}

void TestTextureAssetDecodedRGBA()
{
    // 1x2 bottom-up BMP: 下端が青、上端が赤。Rendererへ渡すCPU画像は左上行からRGBAです。
    const std::array<std::uint8_t, 62> bmp{
        0x42, 0x4d, 62, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
        40, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0,
        0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,
        255, 0, 0, 0, 0, 0, 255, 0
    };
    const auto previousBackend = GetRHIBackend();
    SetRHIBackend(RHIBackend::Vulkan);
    const auto asset = TextureAssetImporter::ImportMemory(
        bmp.data(), bmp.size(), "embedded base color", TextureAssetDecodeFormat::RGBA8);
    SetRHIBackend(previousBackend);

    assert(asset != nullptr && asset->GetTexture() == nullptr);
    const auto& pixels = asset->GetPixelData();
    const std::vector<std::byte> expected{
        std::byte{255}, std::byte{0}, std::byte{0}, std::byte{255},
        std::byte{0}, std::byte{0}, std::byte{255}, std::byte{255}
    };
    assert(pixels.Format == TextureFormat::RGBA8 && pixels.Pixels == expected);
}

class MockMeshDevice final : public RHIDevice
{
public:
    explicit MockMeshDevice(const RHILifetimeToken& domain)
        : Domain(domain)
    {
    }
    RHIBackend GetBackend() const override { return RHIBackend::DirectX12; }
    RHIContextIdentity GetIdentity() const override { return {Domain, Context}; }
    Ref<RHIBuffer> CreateBuffer(const RHIBufferSpecification& specification, const void*) override
    {
        if (specification.Usage == RHIBufferUsage::Vertex)
        {
            ++VertexCreations;
        }
        else
        {
            ++IndexCreations;
            if (FailIndex == true)
            {
                return nullptr;
            }
        }
        auto buffer = CreateRef<MockDrawBuffer>(specification);
        buffer->SetLifetime(GetIdentity(), ContextSpecific, ContextSpecific);
        buffer->CanUpdate = InPlaceUpdate;
        return buffer;
    }
    Ref<RHITexture> CreateTexture(const RHITextureSpecification&, const void*, std::size_t) override
    {
        return nullptr;
    }

    std::weak_ptr<const RHILifetimeMarker> Domain;
    RHILifetimeToken Context = CreateRHILifetimeToken();
    int VertexCreations = 0;
    int IndexCreations = 0;
    bool FailIndex = false;
    bool InPlaceUpdate = true;
    bool ContextSpecific = false;
};

void TestSceneCommandContract()
{
    assert(IsSceneViewportInBounds({0, 0, 64, 32}, 64, 32));
    assert(IsSceneViewportInBounds({-1, 0, 1, 1}, 64, 32) == false);
    assert(IsSceneViewportInBounds({0, 0, 64, 0}, 64, 32) == false);
    assert(IsSceneViewportInBounds({1, 0, 64, 32}, 64, 32) == false);
    const auto clipped = ClipSceneScissor({-4, 3, 12, 100}, 16, 12);
    assert(clipped.X == 0 && clipped.Y == 3 && clipped.Width == 8 && clipped.Height == 9);
    const auto empty = ClipSceneScissor({64, 0, 1, 1}, 64, 32);
    assert(empty.Width == 0 && empty.Height == 0);
    assert(IsSceneIndexRangeValid(6, 3, 3, PrimitiveTopology::Triangles));
    assert(IsSceneIndexRangeValid(6, 2, 4, PrimitiveTopology::Lines));
    assert(IsSceneIndexRangeValid(6, 0, 0, PrimitiveTopology::Triangles) == false);
    assert(IsSceneIndexRangeValid(6, 5, 3, PrimitiveTopology::Triangles) == false);
    assert(IsSceneIndexRangeValid(6, 0, 4, PrimitiveTopology::Triangles) == false);
    assert(IsSceneIndexRangeValid(6, UINT32_MAX, 3, PrimitiveTopology::Triangles) == false);

    struct MockCommands final : RHISceneCommandList
    {
        std::vector<int> Calls;
        bool FailDraw = false;
        bool SetViewport(int32_t, int32_t, uint32_t, uint32_t) override { return true; }
        bool SetScissor(int32_t, int32_t, uint32_t, uint32_t) override { return true; }
        bool ClearColor(const float[4]) override { return true; }
        bool BindPipeline(const Ref<RHIGraphicsPipeline>&) override { Calls.push_back(1); return true; }
        bool BindMaterial(const RHIMaterialProperties&) override { Calls.push_back(2); return true; }
        bool SetClipTransform(const std::array<float, 16>&) override { Calls.push_back(3); return true; }
        bool DrawIndexed(const Ref<RHIBuffer>&, const Ref<RHIBuffer>&,
            uint32_t, uint32_t) override { Calls.push_back(4); return FailDraw == false; }
    };

    MockCommands commands;
    MockSceneFrameLifecycle frame;
    const auto pipeline = CreateRef<MockGraphicsPipeline>(RHIGraphicsPipelineSpecification{});
    std::vector<RHISceneDrawItem> items(2);
    for (auto& item : items)
    {
        item.VertexBuffer = CreateRef<MockDrawBuffer>(RHIBufferSpecification{});
        item.IndexBuffer = CreateRef<MockDrawBuffer>(RHIBufferSpecification{});
        item.IndexCount = 3;
    }
    items[1].Material.SurfaceType = MaterialSurfaceType::Transparent;
    commands.FailDraw = true;
    assert(RHISceneMeshRenderer::DrawFrame(frame, commands, pipeline, pipeline, items) == RHIFrameResult::FatalError);
    assert((commands.Calls == std::vector<int>{1, 2, 3, 4}));
    assert(frame.AbortCount == 1 && frame.EndCount == 0 && frame.PresentCount == 0);

    commands.Calls.clear();
    commands.FailDraw = false;
    items[1].IndexCount = 0;
    assert(RHISceneMeshRenderer::DrawFrame(frame, commands, pipeline, pipeline, items) == RHIFrameResult::FatalError);
    assert(commands.Calls.empty() && frame.AbortCount == 2);
    items[1].IndexCount = 3;
    assert(RHISceneMeshRenderer::DrawFrame(frame, commands, pipeline, pipeline, items) == RHIFrameResult::Success);
    assert((commands.Calls == std::vector<int>{1, 2, 3, 4, 1, 2, 3, 4}));
    assert(frame.EndCount == 1 && frame.PresentCount == 1);

    MockOpenGLWindow window;
    window.ViewportAvailable = true;
    OpenGLSceneFrameLifecycle glFrame(window);
    int restored = 0;
    assert(glFrame.BeginFrame() == RHIFrameResult::Success);
    assert(glFrame.SetRecordingCleanup([&restored] { ++restored; return true; }));
    glFrame.AbortFrame();
    assert(restored == 1 && glFrame.Present() == RHIFrameResult::FatalError);
    assert(glFrame.BeginFrame() == RHIFrameResult::Success);
    assert(glFrame.SetRecordingCleanup([&restored] { ++restored; return true; }));
    assert(glFrame.EndFrame() == RHIFrameResult::Success && restored == 2);
    assert(glFrame.Present() == RHIFrameResult::Success && window.PresentCalls == 1);

    // 記録だけを終えても、同じFrameで次の記録とPresentを続けられます。復元の失敗ではFrameを破棄します。
    assert(glFrame.BeginFrame() == RHIFrameResult::Success);
    const auto firstRecording = glFrame.GetRecordingSerial();
    assert(glFrame.SetRecordingCleanup([&restored] { ++restored; return true; }));
    assert(glFrame.FinishRecording() && restored == 3 && glFrame.GetRecordingSerial() != firstRecording);
    assert(glFrame.EndFrame() == RHIFrameResult::Success && restored == 3);
    assert(glFrame.Present() == RHIFrameResult::Success && window.PresentCalls == 2);
    assert(glFrame.FinishRecording() == false);
    assert(glFrame.BeginFrame() == RHIFrameResult::Success);
    assert(glFrame.SetRecordingCleanup([] { return false; }));
    assert(glFrame.FinishRecording() == false && glFrame.Present() == RHIFrameResult::FatalError);
}

void TestGraphicsPipelineContractAndCache()
{
    const auto makeGLSL = [](const char* source)
    {
        RHIShaderBinary binary;
        binary.Format = RHIShaderBinaryFormat::GLSL;
        binary.Code.assign(source, source + std::char_traits<char>::length(source));
        return binary;
    };
    const auto vertex = makeGLSL("void main() { gl_Position = vec4(0.0); }");
    const RHIShaderAsset firstVertex("standard.vert", RHIBackend::OpenGL, vertex);
    const RHIShaderAsset reloadedVertex("standard.vert", RHIBackend::OpenGL, vertex);
    assert(firstVertex.IsValid() && reloadedVertex.IsValid());
    assert(firstVertex.GetBinary().AssetPath == reloadedVertex.GetBinary().AssetPath);
    assert(firstVertex.GetBinary().Revision != reloadedVertex.GetBinary().Revision);

    RHIGraphicsPipelineSpecification source;
    source.VertexShader = firstVertex.GetBinary();
    source.FragmentShader = makeGLSL("out vec4 color; void main() { color = vec4(1.0); }");
    source.BindingLayout = GetRHIGraphicsBindingLayout(RHIBackend::OpenGL);
    source.VertexBindings = {{0u, MeshVertex::UploadStride}};
    source.VertexAttributes = {{0u, 0u, ShaderDataType::Float3, MeshVertex::PositionOffset}};
    source.ColorFormat = RHIColorFormat::RGBA8Unorm;
    source.DepthFormat = RHIDepthFormat::D24UnormS8Uint;
    source.DepthTest = true;
    assert(source.IsValidForBackend(RHIBackend::OpenGL));
    assert(source.IsValidForBackend(RHIBackend::Vulkan) == false);
    assert(source.IsValidForBackend(RHIBackend::DirectX12) == false);

    const auto device = CreateRHILifetimeToken();
    auto context = CreateRHILifetimeToken();
    const RHIContextIdentity identity{device, context};
    RHIGraphicsPipelineCache cache;
    assert(cache.Find(identity, source) == nullptr);
    const auto pipeline = CreateRef<MockGraphicsPipeline>(source);
    cache.Remember(identity, pipeline);
    auto changed = source;
    changed.DebugName = "label only";
    assert(cache.Find(identity, changed) == pipeline);
    changed.VertexShader = reloadedVertex.GetBinary();
    assert(cache.Find(identity, changed) == nullptr);
    changed = source;
    changed.VertexAttributes[0].Offset = MeshVertex::ColorOffset;
    assert(cache.Find(identity, changed) == nullptr);
    changed.VertexAttributes[0].Offset = MeshVertex::UploadStride;
    assert(changed.IsValidForBackend(RHIBackend::OpenGL) == false);
    changed = source;
    changed.BindingLayout = RHIGraphicsBindingLayout::SceneTextureAndConstants;
    assert(cache.Find(identity, changed) == nullptr);
    assert(changed.IsValidForBackend(RHIBackend::OpenGL) == false);
    changed = source;
    changed.AlphaBlend = RHIAlphaBlendMode::SourceAlphaWeighted;
    assert(cache.Find(identity, changed) == nullptr);
    changed = source;
    changed.ColorFormat = RHIColorFormat::RGBA8Srgb;
    assert(cache.Find(identity, changed) == nullptr);
    changed.SampleCount = 4;
    assert(cache.Find(identity, changed) == nullptr);
    changed = source;
    changed.SampleCount = 0;
    assert(changed.IsValidForBackend(RHIBackend::OpenGL) == false);
    changed = source;
    changed.DepthFormat = RHIDepthFormat::None;
    assert(changed.IsValidForBackend(RHIBackend::OpenGL) == false);
    changed = source;
    changed.VertexShader.EntryPoint = "alternate";
    assert(changed.IsValidForBackend(RHIBackend::OpenGL) == false);
    changed = source;
    changed.FragmentShader.Code.clear();
    assert(changed.IsValidForBackend(RHIBackend::OpenGL) == false);
    // Material定数の契約はDX12/Vulkan専用です。標準契約とはPipelineを共有しません。
    changed = source;
    changed.BindingLayout = RHIGraphicsBindingLayout::SceneMaterialConstants;
    assert(cache.Find(identity, changed) == nullptr);
    assert(changed.IsValidForBackend(RHIBackend::OpenGL) == false);
    changed.VertexShader = MakeShaderBinary(RHIShaderBinaryFormat::SPIRV);
    changed.FragmentShader = changed.VertexShader;
    assert(changed.IsValidForBackend(RHIBackend::Vulkan));
    context = CreateRHILifetimeToken();
    assert(cache.Find({device, context}, source) == nullptr);
    cache.Remember({device, context}, pipeline);
    cache.Clear();
    assert(cache.Find({device, context}, source) == nullptr);
}

void TestMeshBufferRevisions()
{
    auto mainDomain = CreateRHILifetimeToken();
    const auto otherDomain = CreateRHILifetimeToken();
    MockMeshDevice primary(mainDomain);
    MockMeshDevice shared(mainDomain);
    MockMeshDevice other(otherDomain);

    const std::vector<MeshVertex> triangle(3);
    const std::vector<uint32_t> indices{0u, 1u, 2u};
    Mesh empty(CreateRef<MeshGeometry>(), LegacyMeshResourceCreation::Deferred);
    Mesh invalid(CreateRef<MeshGeometry>(triangle, std::vector<uint32_t>{0u, 1u, 3u}),
        LegacyMeshResourceCreation::Deferred);
    assert(empty.PrepareResources(primary) == false);
    assert(invalid.PrepareResources(primary) == false && primary.VertexCreations == 0);
    const auto staticGeometry = CreateRef<MeshGeometry>(triangle, indices);
    Mesh staticMesh(staticGeometry, LegacyMeshResourceCreation::Deferred);
    assert(staticGeometry->SetVertices(triangle) == false);
    assert(staticMesh.PrepareResources(primary) && staticMesh.PrepareResources(primary));
    assert(primary.VertexCreations == 1 && primary.IndexCreations == 1);

    const auto geometry = CreateRef<MeshGeometry>(
        triangle, indices, GeometryUsage::Dynamic, TopologyUsage::Fixed);
    Mesh mesh(geometry, LegacyMeshResourceCreation::Deferred);
    assert(geometry->SetTopology(triangle, indices) == false);
    assert(geometry->SetVertices(std::vector<MeshVertex>(4)) == false);
    assert(mesh.PrepareResources(primary));
    const auto primaryVertex = std::static_pointer_cast<MockDrawBuffer>(
        mesh.GetSynchronizedBuffers(&primary)->Vertex);
    const auto primaryIndex = mesh.GetSynchronizedBuffers(&primary)->Index;
    assert(mesh.PrepareResources(shared) && shared.VertexCreations == 0);
    assert(mesh.PrepareResources(other));
    const auto otherVertex = mesh.GetSynchronizedBuffers(&other)->Vertex;
    assert(otherVertex != primaryVertex && other.VertexCreations == 1);

    auto vertices = triangle;
    assert(geometry->SwapVertices(vertices));
    primaryVertex->FailUpdate = true;
    assert(mesh.PrepareResources(primary) == false);
    assert(mesh.GetSynchronizedBuffers(&primary) == nullptr);
    primaryVertex->FailUpdate = false;
    assert(mesh.PrepareResources(primary) && mesh.PrepareResources(primary));
    assert(primaryVertex->UpdateAttempts == 2 && primary.VertexCreations == 2);
    assert(mesh.GetSynchronizedBuffers(&primary)->Index == primaryIndex);
    assert(mesh.GetSynchronizedBuffers(&other) == nullptr);
    assert(mesh.PrepareResources(other) && mesh.GetSynchronizedBuffers(&other)->Vertex == otherVertex);

    // VulkanのようにContext固有の同期を行うBufferは同一Deviceの別Contextでも別セットです。
    const auto contextDomain = CreateRHILifetimeToken();
    MockMeshDevice contextA(contextDomain);
    MockMeshDevice contextB(contextDomain);
    contextA.ContextSpecific = true;
    contextB.ContextSpecific = true;
    assert(mesh.PrepareResources(contextA) && mesh.PrepareResources(contextB));
    const auto oldContextBuffer = mesh.GetSynchronizedBuffers(&contextA)->Vertex;
    contextA.Context = CreateRHILifetimeToken();
    assert(mesh.GetSynchronizedBuffers(&contextA) == nullptr && mesh.PrepareResources(contextA));
    assert(mesh.GetSynchronizedBuffers(&contextA)->Vertex != oldContextBuffer);

    mainDomain.reset();
    mainDomain = CreateRHILifetimeToken();
    primary.Domain = mainDomain;
    assert(mesh.GetSynchronizedBuffers(&primary) == nullptr && mesh.PrepareResources(primary));
    assert(mesh.GetSynchronizedBuffers(&primary)->Vertex != primaryVertex);

    // DX12では書き換えできないVBOだけを交換し、変更のないEBOは再利用します。
    MockMeshDevice immutable(otherDomain);
    immutable.InPlaceUpdate = false;
    const auto topology = CreateRef<MeshGeometry>(
        triangle, indices, GeometryUsage::Dynamic, TopologyUsage::Dynamic);
    Mesh dynamicMesh(topology, LegacyMeshResourceCreation::Deferred);
    assert(dynamicMesh.PrepareResources(immutable));
    const auto immutableVertex = dynamicMesh.GetRHIVertexBuffer();
    const auto immutableIndex = dynamicMesh.GetRHIIndexBuffer();
    assert(topology->SetVertices(triangle) && dynamicMesh.PrepareResources(immutable));
    assert(dynamicMesh.GetRHIVertexBuffer() != immutableVertex);
    assert(dynamicMesh.GetRHIIndexBuffer() == immutableIndex && immutable.IndexCreations == 1);

    const uint64_t previousRevision = topology->GetRevision();
    assert(topology->SetVertices(std::vector<MeshVertex>(2)) == false);
    assert(topology->SetTopology(triangle, {0u, 1u, 3u}) == false);
    assert(topology->GetRevision() == previousRevision);
    const auto lastVertex = dynamicMesh.GetRHIVertexBuffer();
    assert(topology->SetTopology(std::vector<MeshVertex>(4), {0u, 1u, 2u, 0u, 2u, 3u}));
    immutable.FailIndex = true;
    assert(dynamicMesh.PrepareResources(immutable) == false);
    assert(dynamicMesh.GetRHIVertexBuffer() == lastVertex && dynamicMesh.GetRHIIndexBuffer() == immutableIndex);
    assert(dynamicMesh.GetSynchronizedBuffers(&immutable) == nullptr);
    immutable.FailIndex = false;
    assert(dynamicMesh.PrepareResources(immutable));
    assert(dynamicMesh.GetSynchronizedBuffers(&immutable)->IndexCount == 6u);
    assert(dynamicMesh.GetRHIIndexBuffer() != immutableIndex);
    assert(topology->SetTopology(triangle, indices) && dynamicMesh.PrepareResources(immutable));
    assert(dynamicMesh.GetSynchronizedBuffers(&immutable)->IndexCount == 3u);
}

void TestSubmittedMaterialColors(MockPipelineDevice& device)
{
    struct IdentityCamera final : Camera
    {
        const math::Mat4& GetViewMatrix() const override { return Transform; }
        const math::Mat4& GetProjectionMatrix() const override { return Transform; }
        math::Mat4 Transform = math::Mat4::Identity();
    };

    const auto mesh = PrimitiveMeshFactory::CreateCube(LegacyMeshResourceCreation::Deferred);
    const auto material = CreateRef<Material>();
    const auto texture = CreateRef<MockDrawTexture>();
    assert(mesh != nullptr && mesh->BuildRHIResources(device) == true);
    const IdentityCamera camera;
    Renderer::BeginScene(camera);

    const std::array<float, 4> red{1.0f, 0.0f, 0.0f, 1.0f};
    const std::array<float, 4> green{0.0f, 1.0f, 0.0f, 1.0f};
    const std::array<float, 4> translucentBlue{0.0f, 0.0f, 1.0f, 0.5f};
    Renderer::Draw(mesh, material, camera.Transform, 1u, {red});
    material->SetBaseColor(green);
    const auto domain = CreateRHILifetimeToken();
    MockTextureAssetDevice textureDevice(domain);
    assert(mesh->PrepareResources(textureDevice));
    TextureAssetPixelData pixels;
    pixels.Width = 1u;
    pixels.Height = 1u;
    pixels.Format = TextureFormat::RGBA8;
    pixels.GenerateMips = false;
    pixels.Pixels.resize(4);
    const auto asset = CreateRef<TextureAsset>("draw base color", nullptr, std::move(pixels));
    material->SetBaseColorTextureAsset(asset);
    Renderer::Draw(mesh, material, camera.Transform, 2u);
    Renderer::Draw(mesh, material, camera.Transform, 3u, {translucentBlue});
    assert(material->GetBaseColor() == green);
    material->SetSurfaceType(MaterialSurfaceType::Masked);
    material->SetBaseColor({0.0f, 0.0f, 0.0f, 0.0f});

    std::vector<RHISceneDrawItem> items;
    // Asset指定済みDrawに解決失敗がある場合は白Textureへ置換しません。
    assert(Renderer::BuildRHISceneDrawItems(texture, camera.Transform, items) == false);
    assert(items.empty());
    assert(Renderer::BuildRHISceneDrawItems(texture, camera.Transform, items, &textureDevice) == true);
    assert(items.size() == 3);
    assert(items[0].EntityID == 1u && items[0].Material.Tint == red);
    assert(items[1].EntityID == 2u && items[1].Material.Tint == green);
    assert(items[2].EntityID == 3u && items[2].Material.Tint == translucentBlue);
    assert(items[0].Material.SurfaceType == MaterialSurfaceType::Opaque);
    assert(items[2].Material.SurfaceType == MaterialSurfaceType::Transparent);
    assert(items[0].VertexBuffer == mesh->GetSynchronizedBuffers(&textureDevice)->Vertex);
    assert(items[0].VertexBuffer != mesh->GetSynchronizedBuffers(&device)->Vertex);
    assert(items[0].Material.Texture == texture);
    assert(items[1].Material.Texture != texture);
    assert(items[1].Material.Texture == items[2].Material.Texture && textureDevice.Creations == 1);
    Renderer::BeginScene();
}

// Legacy Textureの有無だけを確認するため、GPU資源を持たないTextureです。
class MockLegacyTexture final : public Texture
{
public:
    void Bind(unsigned int) const override {}
    void Unbind() const override {}
    void SetData(const void*, std::size_t) override {}
    unsigned int GetID() const override { return 1u; }
    int GetWidth() const override { return 1; }
    int GetHeight() const override { return 1; }
    const TextureSpecification& GetSpecification() const override { return m_Specification; }

private:
    TextureSpecification m_Specification;
};

void TestMaterialParameterContract()
{
    // Cutoffは0と1超を許可し、非有限・負値・型違いでは直前の有効値を維持します。
    Material material(CreateRef<MockColorShader>(MaterialColorUniforms::BaseColorFactor));
    assert(material.GetAlphaCutoff() == 0.5f);
    material.SetAlphaCutoff(0.0f);
    assert(material.GetAlphaCutoff() == 0.0f);
    material.SetUniform("u_AlphaCutoff", 1.5f);
    assert(material.GetAlphaCutoff() == 1.5f);
    material.SetAlphaCutoff(-0.1f);
    material.SetAlphaCutoff(std::numeric_limits<float>::quiet_NaN());
    material.SetUniform("u_AlphaCutoff", 1);
    assert(material.GetAlphaCutoff() == 1.5f);

    DirectionalLightSettings light;
    light.Direction = {0.0f, 0.0f, -1.0f};
    light.Intensity = 2.0f;
    material.SetDirectionalLight(light);
    material.SetUniform("u_LightDirection", math::Vec3{0.0f, 0.0f, 0.0f});
    material.SetUniform("u_LightColor", 1.0f);
    material.SetUniform("u_AmbientIntensity", 0.25f);
    assert(material.GetDirectionalLight().Direction.z == -1.0f);
    assert(material.GetDirectionalLight().Intensity == 2.0f);
    assert(material.GetDirectionalLight().AmbientIntensity == 0.25f);
    assert(material.GetShadingModel() == MaterialShadingModel::DirectionalLit);

    // slotの重複・負値は既存Bindingを変更せず拒否します。
    const auto texture = CreateRef<MockLegacyTexture>();
    assert(material.SetTexture("u_BaseColorTexture", texture, -1) == false);
    assert(material.GetBaseColorTexture() == nullptr);
    assert(material.GetRHIProperties().HasBaseColorTexture == false);
    assert(material.SetTexture("u_BaseColorTexture", texture, 0));
    assert(material.SetTexture("u_DetailTexture", texture, 0) == false);
    assert(material.GetBaseColorTexture() == texture);
    assert(material.GetRHIProperties().HasBaseColorTexture);
    assert(material.GetShadingModel() == MaterialShadingModel::DirectionalLit);

    // 標準Shaderが受け取らないParameterを持つMaterialは、標準Materialとして扱いません。
    Material customParameter(CreateRef<MockColorShader>(MaterialColorUniforms::TintAndAlpha));
    customParameter.SetUniform("u_Model", math::Mat4::Identity());
    assert(customParameter.GetShadingModel() == MaterialShadingModel::Unlit);
    customParameter.SetUniform("u_Time", 1.0f);
    assert(customParameter.GetShadingModel() == MaterialShadingModel::Custom);

    // 定数Blockの並びと、Masked以外ではCutoffが無効になることを確認します。
    RHIMaterialProperties properties = material.GetRHIProperties();
    properties.Tint[3] = 0.75f;
    assert(properties.RequiresMaterialConstants());
    auto constants = BuildRHISceneMaterialConstants(properties);
    assert((constants.LightDirectionIntensity == std::array<float, 4>{0.0f, 0.0f, -1.0f, 2.0f}));
    assert(constants.LightColorAmbient[3] == 0.25f);
    assert((constants.Parameters == std::array<float, 4>{0.0f, 1.0f, 0.75f, 0.0f}));
    properties.SurfaceType = MaterialSurfaceType::Masked;
    properties.ShadingModel = MaterialShadingModel::Unlit;
    constants = BuildRHISceneMaterialConstants(properties);
    assert((constants.Parameters == std::array<float, 4>{1.5f, 0.0f, 0.75f, 0.0f}));
    assert(RHIMaterialProperties{}.RequiresMaterialConstants() == false);
}

void TestNormalTransform()
{
    // 非一様Scaleでは逆転置(1/2, 1, 1/4)に比例し、鏡映でも表面の外向きを維持します。
    math::Mat4 model = math::Mat4::Identity();
    model.m[0][0] = 2.0f;
    model.m[2][2] = 4.0f;
    auto normal = RHISceneDrawItemBuilder::BuildNormalTransform(model);
    assert(normal[0] == 0.5f && normal[5] == 1.0f && normal[10] == 0.25f);
    assert(normal[1] == 0.0f && normal[3] == 0.0f && normal[8] == 0.0f);
    model.m[0][0] = -2.0f;
    normal = RHISceneDrawItemBuilder::BuildNormalTransform(model);
    assert(normal[0] == -0.5f && normal[5] == 1.0f && normal[10] == 0.25f);

    // せん断 x' = x + y の逆転置は、row 1へ-1が現れます。転置の取り違えを検出します。
    model = math::Mat4::Identity();
    model.m[0][1] = 1.0f;
    normal = RHISceneDrawItemBuilder::BuildNormalTransform(model);
    assert(normal[1] == 0.0f && normal[4] == -1.0f && normal[0] == 1.0f && normal[5] == 1.0f);

    // 1軸が潰れたModelでも、その軸方向の法線を有限値で返します。
    model = math::Mat4::Identity();
    model.m[2][2] = 0.0f;
    normal = RHISceneDrawItemBuilder::BuildNormalTransform(model);
    assert(std::all_of(normal.begin(), normal.end(), [](float value) { return std::isfinite(value); }));
    assert(normal[10] == 1.0f);
}

void TestMaterialPipelinesAndDraw()
{
    for (const RHIBackend backend : {RHIBackend::DirectX12, RHIBackend::Vulkan, RHIBackend::OpenGL})
    {
        MockPipelineDevice device(backend);
        const auto format = backend == RHIBackend::DirectX12 ? RHIShaderBinaryFormat::DXIL :
            backend == RHIBackend::Vulkan ? RHIShaderBinaryFormat::SPIRV : RHIShaderBinaryFormat::GLSL;
        const RHIShaderBinary unlit = MakeShaderBinary(format);
        const RHIShaderBinary lit = MakeShaderBinary(format);
        PipelineSpecification source{};
        source.Cull = CullMode::None;
        RHIMaterialPipelines pipelines;
        assert(Renderer::CreateRHIMaterialPipelines(device, source, unlit, unlit, lit, lit, pipelines));
        assert(device.Specifications.size() == 3u);
        const auto& masked = pipelines.UnlitMasked->GetSpecification();
        const auto& litOpaque = pipelines.LitOpaque->GetSpecification();
        const auto& litTransparent = pipelines.LitTransparent->GetSpecification();
        // Maskedの深度・Blendは不透明と同じで、表裏はUnlitの設定を維持します。
        assert(masked.DepthWrite && masked.Blend == false && masked.Cull == CullMode::None);
        assert(litOpaque.DepthWrite && litOpaque.Blend == false && litOpaque.Cull == CullMode::Back);
        assert(litTransparent.DepthWrite == false && litTransparent.Blend);
        for (const auto& specification : device.Specifications)
        {
            assert(specification.VertexAttributes.size() == 4u);
            assert(specification.BindingLayout == GetRHIMaterialBindingLayout(backend));
        }

        RHIMaterialProperties material;
        assert(pipelines.Resolve(material) == nullptr);
        material.SurfaceType = MaterialSurfaceType::Masked;
        assert(pipelines.Resolve(material) == pipelines.UnlitMasked);
        material.ShadingModel = MaterialShadingModel::DirectionalLit;
        assert(pipelines.Resolve(material) == pipelines.LitOpaque);
        material.SurfaceType = MaterialSurfaceType::Transparent;
        assert(pipelines.Resolve(material) == pipelines.LitTransparent);
        material.ShadingModel = MaterialShadingModel::Custom;
        assert(pipelines.Resolve(material) == nullptr);
    }

    // DX12/VulkanのPickingは同じMaterial定数契約を使い、整数Attachmentの条件を変えません。
    MockPipelineDevice device(RHIBackend::Vulkan);
    const RHIShaderBinary spirv = MakeShaderBinary(RHIShaderBinaryFormat::SPIRV);
    Ref<RHIGraphicsPipeline> picking;
    assert(Renderer::CreateRHIEntityPickingPipeline(device, {}, spirv, spirv, picking, true));
    assert(picking->GetSpecification().BindingLayout == RHIGraphicsBindingLayout::SceneMaterialConstants);
    assert(picking->GetSpecification().VertexAttributes.size() == 4u);
    assert(picking->GetSpecification().ColorFormat == RHIColorFormat::R32Sint);

    struct MaterialCommands final : RHISceneCommandList
    {
        std::vector<char> Calls;
        std::vector<Ref<RHIGraphicsPipeline>> Pipelines;
        std::vector<std::array<float, 4>> Tints;
        bool SetViewport(int32_t, int32_t, uint32_t, uint32_t) override { return true; }
        bool SetScissor(int32_t, int32_t, uint32_t, uint32_t) override { return true; }
        bool ClearColor(const float[4]) override { return true; }
        bool BindPipeline(const Ref<RHIGraphicsPipeline>& pipeline) override
        {
            Calls.push_back('P');
            Pipelines.push_back(pipeline);
            return true;
        }
        bool BindMaterial(const RHIMaterialProperties& material) override
        {
            Calls.push_back('M');
            Tints.push_back(material.Tint);
            return true;
        }
        bool SetNormalTransform(const std::array<float,
            RHISceneMaterialConstants::NormalTransformFloatCount>&) override { Calls.push_back('N'); return true; }
        bool SetClipTransform(const std::array<float, 16>&) override { Calls.push_back('C'); return true; }
        bool SetEntityID(int32_t) override { Calls.push_back('E'); return true; }
        bool DrawIndexed(const Ref<RHIBuffer>&, const Ref<RHIBuffer>&,
            uint32_t, uint32_t) override { Calls.push_back('D'); return true; }
        std::string Take()
        {
            std::string result(Calls.begin(), Calls.end());
            Calls.clear();
            Pipelines.clear();
            Tints.clear();
            return result;
        }
    };
    const auto makePipeline = []()
    {
        return CreateRef<MockGraphicsPipeline>(RHIGraphicsPipelineSpecification{});
    };
    const Ref<RHIGraphicsPipeline> basic = makePipeline();
    const Ref<RHIGraphicsPipeline> special = makePipeline();
    std::vector<RHISceneDrawItem> items(3);
    for (std::size_t index = 0; index < items.size(); ++index)
    {
        items[index].VertexBuffer = CreateRef<MockDrawBuffer>(RHIBufferSpecification{});
        items[index].IndexBuffer = CreateRef<MockDrawBuffer>(RHIBufferSpecification{});
        items[index].IndexCount = 3u;
        items[index].EntityID = static_cast<uint32_t>(index) + 1u;
    }
    items[1].Material.SurfaceType = MaterialSurfaceType::Masked;
    items[1].Material.Tint = {0.1f, 0.2f, 0.3f, 0.4f};
    items[1].Pipeline = special;

    MaterialCommands commands;
    // Maskedだけ専用Pipelineへ切り替え、次の標準Unlitで元のPipelineへ戻します。
    assert(RHISceneMeshRenderer::Draw(commands, basic, basic, items));
    // 末尾のBindは、対象がなくても行う既存のTransparent Passの開始です。
    assert(commands.Pipelines.size() == 4u && commands.Pipelines[1] == special &&
        commands.Pipelines[2] == basic);
    assert(commands.Take() == "PMCDPMNCDPMCDP");
    // Entity IDは、同じ領域を使うTintより後に設定します。
    assert(RHISceneMeshRenderer::DrawEntityPicking(commands, basic, items, special));
    assert(commands.Take() == "PCEDPMNCEDPCED");
    assert(RHISceneMeshRenderer::DrawEntityPicking(commands, basic, items) == false);
    commands.Take();
    // Outline色へ変更しても、切り抜き判定に使うAlphaは維持します。
    assert(Renderer::DrawRHISelectionOutline(commands, basic, items, 2u, special));
    assert(commands.Pipelines.size() == 1u && commands.Pipelines[0] == special);
    assert((commands.Tints[0] == std::array<float, 4>{1.0f, 0.55f, 0.05f, 0.4f}));
    assert(commands.Take() == "PMNCD");
    assert(Renderer::DrawRHISelectionOutline(commands, basic, items, 2u) == false);

    // 対応Pipelineがない場合とCustom Materialは、GPU命令を記録する前に拒否します。
    commands.Take();
    items[1].Pipeline.reset();
    assert(RHISceneMeshRenderer::Draw(commands, basic, basic, items) == false);
    items[1].Pipeline = special;
    items[1].Material.ShadingModel = MaterialShadingModel::Custom;
    assert(RHISceneMeshRenderer::Draw(commands, basic, basic, items) == false);
    assert(commands.Take().empty());
}

void TestSubmittedMaterialSnapshot()
{
    struct IdentityCamera final : Camera
    {
        const math::Mat4& GetViewMatrix() const override { return Transform; }
        const math::Mat4& GetProjectionMatrix() const override { return Transform; }
        math::Mat4 Transform = math::Mat4::Identity();
    };
    const auto domain = CreateRHILifetimeToken();
    MockTextureAssetDevice device(domain);
    const auto mesh = PrimitiveMeshFactory::CreateCube(LegacyMeshResourceCreation::Deferred);
    const auto white = CreateRef<MockDrawTexture>();
    const IdentityCamera camera;
    std::vector<RHISceneDrawItem> items;
    const auto build = [&]()
    {
        items.clear();
        return Renderer::BuildRHISceneDrawItems(white, camera.Transform, items, &device);
    };
    assert(mesh != nullptr && mesh->PrepareResources(device));

    // Submit後のMaterial変更は、登録済みDrawのSnapshotへ影響しません。
    const auto material = CreateRef<Material>();
    material->SetShadingModel(MaterialShadingModel::DirectionalLit);
    material->SetSurfaceType(MaterialSurfaceType::Masked);
    material->SetAlphaCutoff(0.25f);
    DirectionalLightSettings light;
    light.Intensity = 3.0f;
    material->SetDirectionalLight(light);
    Renderer::BeginScene(camera);
    Renderer::Draw(mesh, material, camera.Transform, 1u);
    material->SetAlphaCutoff(0.75f);
    light.Intensity = 9.0f;
    material->SetDirectionalLight(light);
    material->SetShadingModel(MaterialShadingModel::Unlit);
    Renderer::Draw(mesh, material, camera.Transform, 2u);
    assert(build() && items.size() == 2u);
    assert(items[0].Material.ShadingModel == MaterialShadingModel::DirectionalLit);
    assert(items[0].Material.AlphaCutoff == 0.25f && items[0].Material.Light.Intensity == 3.0f);
    assert(items[1].Material.ShadingModel == MaterialShadingModel::Unlit);
    assert(items[1].Material.AlphaCutoff == 0.75f && items[1].Material.Light.Intensity == 9.0f);
    assert(items[0].NormalTransform[0] == 1.0f && items[0].Material.Texture == white);

    // Pipelineが未準備のBackendでは、Masked/LitをOpaque Unlitへ置き換えません。
    MockPipelineDevice pipelineDevice(RHIBackend::Vulkan);
    const RHIShaderBinary spirv = MakeShaderBinary(RHIShaderBinaryFormat::SPIRV);
    RHIMaterialPipelines pipelines;
    assert(Renderer::CreateRHIMaterialPipelines(
        pipelineDevice, {}, spirv, spirv, spirv, spirv, pipelines));
    Renderer::PreparedRHISceneFrame frame;
    assert(Renderer::PrepareRHISceneFrame(device, pipelines.LitOpaque, pipelines.LitTransparent,
        white, camera.Transform, frame) == false);
    assert(frame.Items.empty());

    // 任意ShaderのMaterialは標準Shaderへ置換せず失敗します。
    const auto custom = CreateRef<Material>();
    custom->SetShadingModel(MaterialShadingModel::Custom);
    Renderer::BeginScene(camera);
    Renderer::Draw(mesh, custom, camera.Transform, 1u);
    assert(build() == false && items.empty());

    // 未設定Textureは白Texture、設定済みで解決できないTextureは失敗として区別します。
    const auto textured = CreateRef<Material>();
    Renderer::BeginScene(camera);
    Renderer::Draw(mesh, textured, camera.Transform, 1u);
    assert(build() && items[0].Material.Texture == white);
    assert(textured->SetTexture("u_BaseColorTexture", CreateRef<MockLegacyTexture>(), 0));
    Renderer::BeginScene(camera);
    Renderer::Draw(mesh, textured, camera.Transform, 1u);
    assert(build() == false);

    // 別DeviceのTextureはBind前に拒否します。
    const auto otherDomain = CreateRHILifetimeToken();
    MockTextureAssetDevice otherDevice(otherDomain);
    const auto foreign = CreateRef<Material>();
    foreign->SetRHITexture(otherDevice.CreateTexture({}, nullptr, 0u));
    Renderer::BeginScene(camera);
    Renderer::Draw(mesh, foreign, camera.Transform, 1u);
    assert(build() == false);
    Renderer::BeginScene();
}

void TestResourceLifetimeAndCompletion()
{
    struct MockResource final : RHIResource {};
    auto sharingDomain = CreateRHILifetimeToken();
    auto mainContext = CreateRHILifetimeToken();
    const auto auxiliaryContext = CreateRHILifetimeToken();
    const auto foreignDomain = CreateRHILifetimeToken();
    const RHIContextIdentity main{sharingDomain, mainContext};
    const RHIContextIdentity sameDeviceAdapter{sharingDomain, mainContext};
    const RHIContextIdentity auxiliary{sharingDomain, auxiliaryContext};
    const RHIContextIdentity foreign{foreignDomain, auxiliaryContext};
    MockResource shared;
    MockResource contextOwned;
    MockResource local;
    shared.SetLifetime(main);
    contextOwned.SetLifetime(main, true);
    local.SetLifetime(main, true, true);
    assert(shared.IsCompatibleWith(sameDeviceAdapter));
    assert(shared.IsCompatibleWith(auxiliary));
    assert(shared.IsCompatibleWith(foreign) == false);
    assert(shared.IsCompatibleWith({}) == false);
    assert(contextOwned.IsCompatibleWith(auxiliary));
    assert(local.IsCompatibleWith(sameDeviceAdapter));
    assert(local.IsCompatibleWith(auxiliary) == false);

    mainContext.reset();
    const auto replacementContext = CreateRHILifetimeToken();
    const RHIContextIdentity recreated{sharingDomain, replacementContext};
    assert(main.IsLive() == false);
    assert(shared.IsCompatibleWith(recreated));
    assert(contextOwned.IsCompatibleWith(recreated) == false);
    assert(local.IsCompatibleWith(recreated) == false);
    sharingDomain.reset();
    const auto replacementDevice = CreateRHILifetimeToken();
    assert(shared.IsCompatibleWith({replacementDevice, replacementContext}) == false);

    const auto record = [](RHIExplicitComputeFrame&) { return true; };
    auto frame = CreateRef<RHIExplicitComputeFrame>(record);
    auto resource = CreateRef<MockResource>();
    std::weak_ptr<MockResource> tracked = resource;
    frame->Retain(std::move(resource));
    const auto completion = frame->TrackCompletion();
    assert(tracked.expired() == false && completion->Poll() == RHIComputeReadbackStatus::Pending);
    frame->Complete(true);
    assert(tracked.expired() && completion->Poll() == RHIComputeReadbackStatus::Ready);

    auto failedFrame = CreateRef<RHIExplicitComputeFrame>(record);
    auto pendingResource = CreateRef<MockResource>();
    tracked = pendingResource;
    failedFrame->Retain(std::move(pendingResource));
    const auto failed = failedFrame->TrackCompletion();
    failedFrame->Complete(false);
    assert(tracked.expired() == false && failed->Poll() == RHIComputeReadbackStatus::Failed);
    failedFrame.reset();
    assert(tracked.expired());
}

// Local AABBの8頂点を個別に変換し、最も奥の点までの深さを求める比較用の実装です。
float FarthestCornerDepth(const math::Mat4& modelView,
    const std::array<float, 3>& minimum, const std::array<float, 3>& maximum)
{
    float farthest = std::numeric_limits<float>::lowest();
    for (int corner = 0; corner < 8; ++corner)
    {
        const float x = (corner & 1) != 0 ? maximum[0] : minimum[0];
        const float y = (corner & 2) != 0 ? maximum[1] : minimum[1];
        const float z = (corner & 4) != 0 ? maximum[2] : minimum[2];
        farthest = std::max(farthest, -(modelView.m[2][0] * x + modelView.m[2][1] * y +
            modelView.m[2][2] * z + modelView.m[2][3]));
    }
    return farthest;
}

void TestTransparentSort()
{
    constexpr float maximumDepth = (std::numeric_limits<float>::max)();
    constexpr float infinity = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const std::array<float, 3> origin{};
    const std::array<float, 3> minimum{-1.0f, -2.0f, -0.5f};
    const std::array<float, 3> maximum{3.0f, 1.0f, 4.0f};
    const auto near = [](float left, float right) { return std::abs(left - right) < 1.0e-4f; };

    // 回転、非一様Scale、鏡映、Cameraの位置と向きのどれを変えても8頂点の計算と一致します。
    const std::vector<math::Mat4> models{
        math::Mat4::Identity(),
        math::Mat4::Translation({ 2.0f, -3.0f, -7.0f }) * math::Mat4::RotationY(0.7f) *
            math::Mat4::RotationX(-1.1f),
        math::Mat4::RotationZ(0.4f) * math::Mat4::RotationX(0.9f) * math::Mat4::Scaling({ 0.2f, 5.0f, 3.0f }),
        math::Mat4::RotationY(2.2f) * math::Mat4::Scaling({ -1.0f, 2.0f, 0.5f })
    };
    const std::vector<math::Mat4> views{
        math::Mat4::Identity(),
        math::Mat4::Translation({ 0.0f, -4.0f, -20.0f }),
        math::Mat4::RotationY(3.0f) * math::Mat4::RotationX(0.3f) * math::Mat4::Translation({ 5.0f, 1.0f, 9.0f })
    };
    for (const math::Mat4& view : views)
    {
        for (const math::Mat4& model : models)
        {
            assert(near(RHISceneDrawItemBuilder::ComputeSortDepth(view * model, minimum, maximum),
                FarthestCornerDepth(view * model, minimum, maximum)));
        }
    }

    // Boundsを取得できないMeshはEntity原点を代表点にします。
    const math::Mat4 behind = math::Mat4::Translation({ 9.0f, 9.0f, -6.0f });
    assert(RHISceneDrawItemBuilder::ComputeSortDepth(behind, origin, origin) == 6.0f);
    // 非有限値は、どの成分に現れても最も遠い扱いです。
    for (const float invalid : { nan, infinity, -infinity })
    {
        math::Mat4 broken = behind;
        broken.m[2][3] = invalid;
        assert(RHISceneDrawItemBuilder::ComputeSortDepth(broken, minimum, maximum) == maximumDepth);
        broken = behind;
        broken.m[2][0] = invalid;
        assert(RHISceneDrawItemBuilder::ComputeSortDepth(broken, minimum, maximum) == maximumDepth);
        assert(RHISceneDrawItemBuilder::ComputeSortDepth(behind, { 0.0f, 0.0f, invalid }, maximum) == maximumDepth);
    }

    // 不透明とMaskedは登録順、透明は遠い順です。同じ深さは登録順を保ちます。
    std::vector<RHISceneDrawItem> items(8);
    const std::array<float, 8> depths{ 1.0f, 2.0f, 50.0f, 7.0f, 7.0f, nan, 9.0f, infinity };
    const std::array<MaterialSurfaceType, 8> surfaces{
        MaterialSurfaceType::Transparent, MaterialSurfaceType::Transparent, MaterialSurfaceType::Masked,
        MaterialSurfaceType::Transparent, MaterialSurfaceType::Transparent, MaterialSurfaceType::Transparent,
        MaterialSurfaceType::Opaque, MaterialSurfaceType::Transparent
    };
    for (std::size_t index = 0; index < items.size(); ++index)
    {
        items[index].SortDepth = depths[index];
        items[index].Material.SurfaceType = surfaces[index];
    }
    assert((RHISceneMeshRenderer::BuildDrawOrder(items) == std::vector<std::size_t>{2, 6, 5, 7, 3, 4, 1, 0}));
    assert(RHISceneMeshRenderer::BuildDrawOrder({}).empty());
}

// Drawの成否だけを制御し、残りの命令は成功させます。
class MockStatisticsCommands final : public RHISceneCommandList
{
public:
    bool SetViewport(int32_t, int32_t, uint32_t, uint32_t) override { return true; }
    bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) override
    {
        Scissors.push_back({ static_cast<uint32_t>(x), static_cast<uint32_t>(y), width, height });
        return true;
    }
    bool ClearColor(const float[4]) override { return true; }
    bool BindPipeline(const Ref<RHIGraphicsPipeline>&) override { return true; }
    bool BindMaterial(const RHIMaterialProperties& material) override
    {
        BoundTextures.push_back(material.Texture);
        return true;
    }
    bool SetClipTransform(const std::array<float, 16>&) override { return true; }
    bool DrawIndexed(const Ref<RHIBuffer>&, const Ref<RHIBuffer>&, uint32_t, uint32_t) override
    {
        return FailDraw == false;
    }
    bool BeginOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>&, const float[4]) override { return true; }
    bool EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>&) override { return true; }
    bool BeginEntityPickingPass(const Ref<RHIOffscreenRenderTarget>&,
        const RHIEntityPickingRequest&) override { return true; }
    bool EndEntityPickingPass(const Ref<RHIOffscreenRenderTarget>&,
        const RHIEntityPickingRequest&) override { return true; }

    bool FailDraw = false;
    std::vector<std::array<uint32_t, 4>> Scissors;
    std::vector<Ref<RHITexture>> BoundTextures;
};

void TestDrawStatistics()
{
    RHIGraphicsPipelineSpecification specification{};
    specification.Topology = PrimitiveTopology::Triangles;
    const auto triangles = CreateRef<MockGraphicsPipeline>(specification);
    specification.Topology = PrimitiveTopology::Lines;
    const auto lines = CreateRef<MockGraphicsPipeline>(specification);

    Renderer::PreparedRHISceneFrame prepared;
    prepared.OpaquePipeline = triangles;
    prepared.TransparentPipeline = triangles;
    prepared.DebugLinePipeline = lines;
    RHISceneDrawItem item;
    item.VertexBuffer = CreateRef<MockDrawBuffer>(RHIBufferSpecification{});
    item.IndexBuffer = CreateRef<MockDrawBuffer>(RHIBufferSpecification{});
    item.IndexCount = 6u;
    prepared.Items.assign(2u, item);
    prepared.DebugLineItems.assign(1u, item);

    // off-screen View、Picking、UIに相当する追加Drawも、描画先ごとに数えます。
    const auto drawOverlays = [&](RHISceneCommandList& commands)
    {
        const float clear[4]{};
        return commands.BeginOffscreenRenderTarget(nullptr, clear) && commands.BindPipeline(triangles) &&
            commands.DrawIndexed(item.VertexBuffer, item.IndexBuffer, 30u, 0u) &&
            commands.EndOffscreenRenderTarget(nullptr) && commands.BeginEntityPickingPass(nullptr, {}) &&
            commands.DrawIndexed(item.VertexBuffer, item.IndexBuffer, 9u, 0u) &&
            commands.EndEntityPickingPass(nullptr, {}) && commands.BindPipeline(triangles) &&
            commands.DrawIndexed(item.VertexBuffer, item.IndexBuffer, 3u, 0u);
    };
    MockStatisticsCommands commands;
    MockSceneFrameLifecycle frame;
    Renderer::BeginFrame();
    assert(Renderer::DrawPreparedRHISceneFrame(frame, commands, prepared, drawOverlays) == RHIFrameResult::Success);
    const RendererStatistics drawn = Renderer::GetStatistics();
    assert(drawn.Main.DrawCalls == 4u && drawn.Main.IndexCount == 21u && drawn.Main.TriangleCount == 5u);
    assert(drawn.Offscreen.DrawCalls == 2u && drawn.Offscreen.IndexCount == 39u &&
        drawn.Offscreen.TriangleCount == 13u);
    assert(drawn.AuxiliaryWindow.DrawCalls == 0u);
    assert(drawn.DrawCalls == 6u && drawn.IndexCount == 60u && drawn.TriangleCount == 18u);

    // 途中のDraw失敗、追加Passの失敗、Presentの失敗では、記録済みのDrawも数えません。
    commands.FailDraw = true;
    assert(Renderer::DrawPreparedRHISceneFrame(frame, commands, prepared) == RHIFrameResult::FatalError);
    commands.FailDraw = false;
    assert(Renderer::DrawPreparedRHISceneFrame(frame, commands, prepared,
        [](RHISceneCommandList&) { return false; }) == RHIFrameResult::FatalError);
    frame.PresentResult = RHIFrameResult::ResizeRequired;
    assert(Renderer::DrawPreparedRHISceneFrame(frame, commands, prepared) == RHIFrameResult::ResizeRequired);
    assert(Renderer::GetStatistics().DrawCalls == 6u);

    // 補助Windowの区分は合計にも含めます。
    RHIStatisticsCommandList auxiliary(commands, RHIDrawScope::AuxiliaryWindow);
    assert(auxiliary.BindPipeline(triangles) && auxiliary.DrawIndexed(item.VertexBuffer, item.IndexBuffer, 3u, 0u));
    Renderer::RecordDraws(auxiliary);
    assert(Renderer::SetStatisticsScope(RHIDrawScope::AuxiliaryWindow) == RHIDrawScope::Main);
    Renderer::RecordIndexedDraw(6u, PrimitiveTopology::Triangles);
    assert(Renderer::SetStatisticsScope(RHIDrawScope::Main) == RHIDrawScope::AuxiliaryWindow);
    assert(Renderer::GetStatistics().AuxiliaryWindow.DrawCalls == 2u);
    assert(Renderer::GetStatistics().AuxiliaryWindow.TriangleCount == 3u);
    assert(Renderer::GetStatistics().DrawCalls == 8u);

    // 次のFrameを開始すると、完了したFrameの値として参照できます。
    Renderer::BeginFrame();
    assert(Renderer::GetStatistics().DrawCalls == 0u && Renderer::GetCompletedStatistics().DrawCalls == 8u);
}

void TestDebugLineQueue()
{
    MockPipelineDevice device(RHIBackend::DirectX12);
    const RHIShaderBinary dxil = MakeShaderBinary(RHIShaderBinaryFormat::DXIL);
    RHIDebugLinePipelines pipelines;
    assert(Renderer::CreateRHIDebugLinePipelines(device, dxil, dxil, pipelines) == true);
    const Ref<RHITexture> texture = CreateRef<MockDrawTexture>();
    const std::vector<Renderer::DebugLineVertex> vertices(4u);
    const std::vector<uint32_t> two{ 0u, 1u };
    const std::vector<uint32_t> four{ 0u, 1u, 2u, 3u };
    const std::vector<uint32_t> three{ 0u, 1u, 2u };
    const math::Mat4 identity = math::Mat4::Identity();

    // 深度の指定によらず登録順を保ち、線ごとに対応するPipelineを選びます。
    Renderer::SetExplicitSceneMode(true);
    Renderer::SubmitDebugLines(vertices, two, identity, identity, DebugLineDepth::Tested);
    Renderer::SubmitDebugLines(vertices, four, identity, identity);
    Renderer::SubmitDebugLines(vertices, three, identity, identity, DebugLineDepth::Tested);
    Renderer::SubmitDebugLines({}, two, identity, identity);
    std::vector<RHISceneDrawItem> items;
    assert(Renderer::PrepareRHIDebugLines(device, texture, pipelines, identity, items) == true);
    assert(items.size() == 3u);
    assert(items[0].IndexCount == 2u && items[0].Pipeline == pipelines.DepthTested);
    assert(items[1].IndexCount == 4u && items[1].Pipeline == pipelines.Overlay);
    assert(items[2].IndexCount == 3u && items[2].Pipeline == pipelines.DepthTested);

    // 取り出した線を次のFrameへ残しません。準備に失敗した場合も同じです。
    assert(Renderer::PrepareRHIDebugLines(device, texture, pipelines, identity, items) == true);
    assert(items.empty() == true);
    Renderer::SubmitDebugLines(vertices, two, identity, identity);
    assert(Renderer::PrepareRHIDebugLines(device, texture, {}, identity, items) == false);
    assert(Renderer::PrepareRHIDebugLines(device, texture, pipelines, identity, items) == true);
    assert(items.empty() == true);
    Renderer::SetExplicitSceneMode(false);
}

// 画面単位の処理だけが使う形式・契約・描画命令を、通常Scene用の契約と取り違えないことを確認します。
void TestScreenPassContract()
{
    RHIOffscreenRenderTargetSpecification target{};
    target.Width = 8u;
    target.Height = 8u;
    for (const RHITextureFormat format : { RHITextureFormat::RGBA8, RHITextureFormat::R16F, RHITextureFormat::R32F })
    {
        target.ColorFormat = format;
        target.EnableEntityPicking = false;
        assert(IsValidRHIOffscreenRenderTargetSpecification(target));
        target.EnableEntityPicking = true;
        assert(IsValidRHIOffscreenRenderTargetSpecification(target) == (format == RHITextureFormat::RGBA8));
    }
    target.ColorFormat = RHITextureFormat::RGB8;
    target.EnableEntityPicking = false;
    assert(IsValidRHIOffscreenRenderTargetSpecification(target) == false);
    assert(GetRHITextureDataSize(RHITextureFormat::R16F, 3u, 5u) == 30u);
    assert(GetRHITextureDataSize(RHITextureFormat::R32F, 3u, 5u) == 60u);
    // 形式への対応を宣言しないDeviceは、生成を試さずに拒否します。
    MockPipelineDevice device(RHIBackend::Vulkan);
    target.ColorFormat = RHITextureFormat::R32F;
    assert(device.SupportsOffscreenRenderTarget(target) == false);

    RHIGraphicsPipelineSpecification screen;
    screen.VertexShader = MakeShaderBinary(RHIShaderBinaryFormat::SPIRV);
    screen.FragmentShader = screen.VertexShader;
    screen.BindingLayout = RHIGraphicsBindingLayout::ScreenPass;
    screen.ColorFormat = RHIColorFormat::R16Float;
    screen.DepthTest = false;
    screen.DepthWrite = false;
    assert(screen.IsValidForBackend(RHIBackend::Vulkan));
    auto changed = screen;
    changed.BindingLayout = GetRHIGraphicsBindingLayout(RHIBackend::Vulkan);
    assert(changed.IsValidForBackend(RHIBackend::Vulkan) == false);
    changed = screen;
    changed.BlendMode = static_cast<RHIBlendMode>(7);
    assert(changed.IsValidForBackend(RHIBackend::Vulkan) == false);

    RHIGraphicsPipelineCache cache;
    const auto owner = CreateRHILifetimeToken();
    const RHIContextIdentity owned{ owner, owner };
    const auto pipeline = CreateRef<MockGraphicsPipeline>(screen);
    cache.Remember(owned, pipeline);
    assert(cache.Find(owned, screen) == pipeline);
    changed = screen;
    changed.Blend = true;
    changed.BlendMode = RHIBlendMode::Additive;
    assert(cache.Find(owned, changed) == nullptr);
    changed = screen;
    changed.ColorFormat = RHIColorFormat::R32Float;
    assert(cache.Find(owned, changed) == nullptr);

    assert(IsSceneVertexCountValid(3u, PrimitiveTopology::Triangles));
    assert(IsSceneVertexCountValid(2u, PrimitiveTopology::Lines));
    assert(IsSceneVertexCountValid(0u, PrimitiveTopology::Triangles) == false);
    assert(IsSceneVertexCountValid(4u, PrimitiveTopology::Triangles) == false);

    // 新しい命令に対応しないCommandListは記録せずに失敗し、GPU時間の計測だけは処理を続けます。
    class UnsupportedCommands final : public RHISceneCommandList
    {
    public:
        bool SetViewport(int32_t, int32_t, uint32_t, uint32_t) override { return true; }
        bool SetScissor(int32_t, int32_t, uint32_t, uint32_t) override { return true; }
        bool ClearColor(const float[4]) override { return true; }
        bool BindPipeline(const Ref<RHIGraphicsPipeline>&) override { return true; }
        bool BindMaterial(const RHIMaterialProperties&) override { return true; }
        bool SetClipTransform(const std::array<float, 16>&) override { return true; }
        bool DrawIndexed(const Ref<RHIBuffer>&, const Ref<RHIBuffer>&, uint32_t, uint32_t) override { return true; }
    };
    UnsupportedCommands unsupported;
    assert(unsupported.BindScreenPass(nullptr, nullptr, {}) == false && unsupported.Draw(3u) == false);
    assert(unsupported.BeginOffscreenSequence() == false && unsupported.EndOffscreenSequence() == false);
    Ref<RHIComputeTimestamp> timestamp;
    int recorded = 0;
    assert(unsupported.MeasureGpuTime([&recorded](RHISceneCommandList&) { ++recorded; return true; }, timestamp));
    assert(recorded == 1 && timestamp == nullptr);
}

// 画面単位の処理を記録する順序を、描画命令の列として残します。
class MockEffectCommands final : public RHISceneCommandList
{
public:
    bool SetViewport(int32_t, int32_t, uint32_t, uint32_t) override { return true; }
    bool SetScissor(int32_t, int32_t, uint32_t, uint32_t) override { return true; }
    bool ClearColor(const float[4]) override { return true; }
    bool BindPipeline(const Ref<RHIGraphicsPipeline>&) override { return true; }
    bool BindMaterial(const RHIMaterialProperties&) override { return true; }
    bool SetClipTransform(const std::array<float, 16>&) override { return true; }
    bool DrawIndexed(const Ref<RHIBuffer>&, const Ref<RHIBuffer>&, uint32_t indexCount, uint32_t) override
    {
        Calls += indexCount == 2u ? 'l' : 'm';
        return true;
    }
    bool Draw(uint32_t) override { Calls += 'd'; return true; }
    bool BeginOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>&, const float[4]) override
    {
        Calls += '(';
        return true;
    }
    bool EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>&) override { Calls += ')'; return true; }
    bool BeginOffscreenSequence() override { Calls += '['; return true; }
    bool EndOffscreenSequence() override { Calls += ']'; return true; }

    std::string Calls;
};

class MockEffectFrame final : public RHISceneEffectFrame
{
public:
    bool RecordPasses(RHISceneCommandList& commands) override
    {
        const float clear[4]{};
        return commands.BeginOffscreenRenderTarget(nullptr, clear) && commands.Draw(3u) &&
            commands.EndOffscreenRenderTarget(nullptr) && FailPasses == false;
    }
    bool RecordComposite(RHISceneCommandList& commands) override { return commands.Draw(3u); }
    bool FailPasses = false;
};

class MockEffect final : public RHISceneEffect
{
public:
    Ref<RHISceneEffectFrame> Prepare(RHIDevice&) override
    {
        ++Preparations;
        return Frame;
    }
    void Reject(const std::string&) override { ++Rejections; }
    Ref<MockEffectFrame> Frame;
    int Preparations = 0;
    int Rejections = 0;
};

void TestSceneEffects()
{
    struct IdentityCamera final : Camera
    {
        const math::Mat4& GetViewMatrix() const override { return Value; }
        const math::Mat4& GetProjectionMatrix() const override { return Value; }
        math::Mat4 Value = math::Mat4::Identity();
    };
    const IdentityCamera camera;
    MockPipelineDevice device(RHIBackend::Vulkan);
    const auto effect = CreateRef<MockEffect>();
    effect->Frame = CreateRef<MockEffectFrame>();
    const auto skipped = CreateRef<MockEffect>();

    Renderer::SetExplicitSceneMode(true);
    Renderer::BeginScene();
    assert(Renderer::SubmitSceneEffect(effect) == false);
    Renderer::BeginScene(camera);
    assert(Renderer::SubmitSceneEffect(nullptr) == false);
    assert(Renderer::SubmitSceneEffect(effect) && Renderer::SubmitSceneEffect(skipped));
    Renderer::EndScene();
    // 準備できない処理だけを除き、残りの描画は続けます。取り出した処理は次のFrameへ残しません。
    Renderer::PreparedRHISceneFrame prepared;
    prepared.Effects = Renderer::PrepareRHISceneEffects(device);
    assert(prepared.Effects.size() == 1u && effect->Preparations == 1 && skipped->Preparations == 1);
    assert(Renderer::PrepareRHISceneEffects(device).empty() && effect->Preparations == 1);
    Renderer::BeginScene(camera);
    assert(Renderer::SubmitSceneEffect(effect));
    Renderer::BeginScene(camera);
    assert(Renderer::PrepareRHISceneEffects(device).empty());
    Renderer::BeginScene();
    Renderer::SetExplicitSceneMode(false);

    prepared.OpaquePipeline = CreateRef<MockGraphicsPipeline>(RHIGraphicsPipelineSpecification{});
    prepared.TransparentPipeline = prepared.OpaquePipeline;
    prepared.DebugLinePipeline = prepared.OpaquePipeline;
    RHISceneDrawItem item;
    item.VertexBuffer = CreateRef<MockDrawBuffer>(RHIBufferSpecification{});
    item.IndexBuffer = CreateRef<MockDrawBuffer>(RHIBufferSpecification{});
    item.IndexCount = 3u;
    prepared.Items.assign(1u, item);
    item.IndexCount = 2u;
    prepared.DebugLineItems.assign(1u, item);

    // off-screen Passは物体より前にまとめ、合成は物体と線の間に置きます。
    MockEffectCommands commands;
    MockSceneFrameLifecycle frame;
    Renderer::BeginFrame();
    assert(Renderer::DrawPreparedRHISceneFrame(frame, commands, prepared) == RHIFrameResult::Success);
    assert(commands.Calls == "[(d)]mdl");
    assert(Renderer::GetStatistics().Offscreen.DrawCalls == 1u && Renderer::GetStatistics().Main.DrawCalls == 3u);

    // 途中で失敗しても描画先を戻し、不完全なFrameを表示しません。
    commands.Calls.clear();
    effect->Frame->FailPasses = true;
    assert(Renderer::DrawPreparedRHISceneFrame(frame, commands, prepared) == RHIFrameResult::FatalError);
    assert(commands.Calls == "[(d)]" && frame.AbortCount == 1 && frame.PresentCount == 1);

    // 処理がないFrameでは、描画先の切り替えを記録しません。
    commands.Calls.clear();
    prepared.Effects.clear();
    assert(Renderer::DrawPreparedRHISceneFrame(frame, commands, prepared) == RHIFrameResult::Success);
    assert(commands.Calls == "ml");
    Renderer::BeginFrame();
}

void TestUIPreparation()
{
    const RHILifetimeToken domain = CreateRHILifetimeToken();
    MockTextureAssetDevice device(domain);
    const Ref<RHITexture> white = CreateRef<MockDrawTexture>();
    const auto makeImage = [](const char* pName)
    {
        TextureAssetPixelData pixels{};
        pixels.Width = 1u;
        pixels.Height = 1u;
        pixels.Format = TextureFormat::RGBA8;
        pixels.GenerateMips = false;
        pixels.Pixels.resize(4u, std::byte{ 0xff });
        return CreateRef<TextureAsset>(pName, Ref<Texture>{}, std::move(pixels));
    };
    const math::Vec4 color{ 1.0f, 1.0f, 1.0f, 1.0f };
    const auto addImage = [&color](UIDrawList& list, const Ref<TextureAsset>& image)
    {
        list.AddImage({ 10.0f, 20.0f }, { 40.0f, 60.0f }, image, color);
    };

    // 生成に失敗した画像だけを省き、前後の矩形は描きます。診断とUploadの試行は1回です。
    device.FailUpload = true;
    ExplicitUIRenderer renderer;
    PreparedExplicitUI prepared;
    std::ostringstream log;
    std::streambuf* pPrevious = std::cerr.rdbuf(log.rdbuf());
    const Ref<TextureAsset> broken = makeImage("broken");
    for (int frame = 0; frame < 3; ++frame)
    {
        UIDrawList list;
        list.AddRect({ 0.0f, 0.0f }, { 5.0f, 5.0f }, color);
        addImage(list, broken);
        list.AddRect({ 50.0f, 50.0f }, { 55.0f, 55.0f }, color);
        assert(renderer.Prepare(device, list, 100u, 100u, white, nullptr, prepared) == true);
        assert(prepared.Commands.size() == 2u && prepared.Textures[0] == white && prepared.Textures[1] == white);
    }
    std::cerr.rdbuf(pPrevious);
    const std::string message = "Failed to resolve a UI texture";
    assert(log.str().find(message) != std::string::npos);
    assert(log.str().find(message) == log.str().rfind(message));
    assert(device.Creations == 1);

    // 全ての画像が失敗しても、空のUIとして成功します。
    UIDrawList onlyBroken;
    addImage(onlyBroken, broken);
    assert(renderer.Prepare(device, onlyBroken, 100u, 100u, white, nullptr, prepared) == true);
    assert(prepared.Commands.empty() == true);

    // 別の画像は失敗の影響を受けません。論理座標のClipは2倍のFramebuffer画素へ変換します。
    device.FailUpload = false;
    UIDrawList valid;
    addImage(valid, makeImage("valid"));
    valid.ApplyClip(0u, UIClipRect::FromRect(UIRect{ { 10.0f, 20.0f }, { 30.0f, 50.0f } }));
    assert(renderer.Prepare(device, valid, math::Vec2(100.0f, 100.0f), 200u, 200u, white, nullptr, prepared) == true);
    MockStatisticsCommands commands;
    const auto pipeline = CreateRef<MockGraphicsPipeline>(RHIGraphicsPipelineSpecification{});
    assert(renderer.Draw(commands, pipeline, prepared) == true);
    assert(commands.BoundTextures.size() == 1u && commands.BoundTextures[0] != nullptr &&
        commands.BoundTextures[0] != white);
    assert(commands.Scissors.size() == 1u);
    assert((commands.Scissors[0] == std::array<uint32_t, 4>{ 20u, 40u, 40u, 60u }));

    // DX12/VulkanはGPUが参照中かもしれないBufferを書き換えず、毎Frame生成します。
    const auto prepareRects = [&color, &prepared](ExplicitUIRenderer& target, RHIDevice& backend,
        const Ref<RHITexture>& texture, int count)
    {
        UIDrawList list;
        for (int index = 0; index < count; ++index)
        {
            const float left = static_cast<float>(index);
            list.AddRect({ left, 0.0f }, { left + 1.0f, 1.0f }, color);
        }
        assert(target.Prepare(backend, list, 100u, 100u, texture, nullptr, prepared) == true);
        return prepared.VertexBuffer;
    };
    ExplicitUIRenderer perFrame;
    const Ref<RHIBuffer> first = prepareRects(perFrame, device, white, 4);
    assert(prepareRects(perFrame, device, white, 4) != first);
    assert(perFrame.GetBufferStatistics().Creations == 4u && perFrame.GetBufferStatistics().Updates == 0u);

    // OpenGLは容量内なら同じBufferを書き換え、超えた場合だけ余裕を持たせて作り直します。
    MockPipelineDevice openGL(RHIBackend::OpenGL);
    ExplicitUIRenderer reused;
    const Ref<RHIBuffer> small = prepareRects(reused, openGL, nullptr, 4);
    const std::size_t capacity = reused.GetBufferStatistics().VertexCapacity;
    assert(capacity == 24u * sizeof(UIVertex));
    assert(prepareRects(reused, openGL, nullptr, 6) == small);
    assert(prepareRects(reused, openGL, nullptr, 2) == small);
    assert(reused.GetBufferStatistics().Creations == 2u && reused.GetBufferStatistics().Updates == 4u);
    const Ref<RHIBuffer> grown = prepareRects(reused, openGL, nullptr, 7);
    assert(grown != small && reused.GetBufferStatistics().Creations == 4u);
    assert(reused.GetBufferStatistics().VertexCapacity > capacity);
    static_cast<MockDrawBuffer&>(*grown).FailUpdate = true;
    assert(prepareRects(reused, openGL, nullptr, 7) != grown);
    assert(reused.GetBufferStatistics().Creations == 5u);
}

void TestScenePipelineSelection()
{
    struct IdentityCamera final : Camera
    {
        const math::Mat4& GetViewMatrix() const override { return Transform; }
        const math::Mat4& GetProjectionMatrix() const override { return Transform; }
        math::Mat4 Transform = math::Mat4::Identity();
    };
    class StatePipeline final : public Pipeline
    {
    public:
        explicit StatePipeline(const PipelineSpecification& specification) : m_Specification(specification) {}
        void Bind() const override {}
        void Unbind() const override {}
        const PipelineSpecification& GetSpecification() const override { return m_Specification; }
        Ref<Shader> GetShader() const override { return nullptr; }

    private:
        PipelineSpecification m_Specification;
    };

    MockPipelineDevice device(RHIBackend::Vulkan);
    const RHIShaderBinary spirv = MakeShaderBinary(RHIShaderBinaryFormat::SPIRV);
    RHIScenePipelineCache cache;
    RHISceneShaderSet shaders;
    shaders.Unlit = { spirv, spirv };
    shaders.DirectionalLit = { spirv, spirv };
    cache.SetShaders(shaders);
    const auto fallback = CreateRef<MockGraphicsPipeline>(RHIGraphicsPipelineSpecification{});
    const auto white = CreateRef<MockDrawTexture>();
    const auto mesh = PrimitiveMeshFactory::CreateCube(LegacyMeshResourceCreation::Deferred);
    const IdentityCamera camera;
    Renderer::PreparedRHISceneFrame frame;
    const auto prepare = [&]()
    {
        return Renderer::PrepareRHISceneFrame(
            device, fallback, fallback, white, camera.Transform, frame, {}, &cache);
    };

    PipelineSpecification source{};
    source.Cull = CullMode::Front;
    source.DepthCompare = DepthCompareOperator::LessEqual;
    source.DepthWrite = false;
    const auto material = CreateRef<Material>(CreateRef<StatePipeline>(source));
    // Stateが1項目だけ異なる場合も、別のPipelineとして扱います。
    source.Cull = CullMode::None;
    const auto otherMaterial = CreateRef<Material>(CreateRef<StatePipeline>(source));
    source.DepthTest = false;
    const auto depthMaterial = CreateRef<Material>(CreateRef<StatePipeline>(source));

    // DrawごとにMaterialの描画Stateを使います。同じStateのDrawは同じPipelineを共有します。
    Renderer::BeginScene(camera);
    Renderer::Draw(mesh, material, camera.Transform, 1u);
    Renderer::Draw(mesh, otherMaterial, camera.Transform, 2u);
    Renderer::Draw(mesh, material, camera.Transform, 3u);
    material->SetSurfaceType(MaterialSurfaceType::Transparent);
    Renderer::Draw(mesh, material, camera.Transform, 4u);
    Renderer::Draw(mesh, CreateRef<Material>(), camera.Transform, 5u);
    Renderer::Draw(mesh, depthMaterial, camera.Transform, 6u);
    assert(prepare() && frame.Items.size() == 6u);
    const auto findItem = [&frame](uint32_t entityID) -> const RHISceneDrawItem&
    {
        return *std::find_if(frame.Items.begin(), frame.Items.end(),
            [entityID](const RHISceneDrawItem& item) { return item.EntityID == entityID; });
    };
    const auto& first = findItem(1u).Pipeline->GetSpecification();
    assert(first.Cull == CullMode::Front && first.DepthCompare == DepthCompareOperator::LessEqual);
    // DepthWriteとBlendは全Backend共通で、Materialの値ではなくSurface分類から決めます。
    assert(first.DepthWrite && first.Blend == false);
    const auto& second = findItem(2u).Pipeline->GetSpecification();
    assert(second.Cull == CullMode::None && second.DepthTest);
    assert(findItem(6u).Pipeline->GetSpecification().DepthTest == false);
    assert(findItem(3u).Pipeline == findItem(1u).Pipeline);
    const auto& transparent = findItem(4u).Pipeline->GetSpecification();
    assert(transparent.Cull == CullMode::Front && transparent.DepthWrite == false && transparent.Blend);
    // Pipelineを持たないMaterialは、呼び出し側の既定Pipelineで描きます。
    assert(findItem(5u).Pipeline == nullptr);
    assert(device.Specifications.size() == 4u);

    // Sceneを切り替えても同じStateは再利用し、前のSceneの描画は残しません。
    Renderer::BeginScene(camera);
    Renderer::Draw(mesh, otherMaterial, camera.Transform, 8u);
    Renderer::BeginScene(camera);
    Renderer::Draw(mesh, otherMaterial, camera.Transform, 9u);
    assert(prepare() && frame.Items.size() == 1u && frame.Items[0].EntityID == 9u);
    assert(device.Specifications.size() == 4u);

    // 非有限の変換と、Indexを持たないMeshは登録しません。同じSceneの他のDrawは残します。
    math::Mat4 broken = camera.Transform;
    broken.m[0][0] = std::numeric_limits<float>::quiet_NaN();
    const auto empty = CreateRef<Mesh>(CreateRef<MeshGeometry>(), LegacyMeshResourceCreation::Deferred);
    Renderer::BeginScene(camera);
    Renderer::Draw(mesh, otherMaterial, broken, 10u);
    Renderer::Draw(empty, otherMaterial, camera.Transform, 11u);
    Renderer::Draw(mesh, otherMaterial, camera.Transform, 12u);
    assert(prepare() && frame.Items.size() == 1u && frame.Items[0].EntityID == 12u);

    // Shaderのない種別は別のShaderへ置き換えず、登録済みの描画も次のFrameへ持ち越しません。
    otherMaterial->SetSurfaceType(MaterialSurfaceType::Masked);
    Renderer::BeginScene(camera);
    Renderer::Draw(mesh, otherMaterial, camera.Transform, 13u);
    assert(prepare() == false && frame.Items.empty());
    Renderer::BeginScene();
}

enum class RuntimeCall
{
    BeginUpdate,
    Prepare,
    Draw,
    Discard,
    Resize,
    ReleaseScene,
    Shutdown
};

// 更新中に記録するBackendと、更新後にAcquireするBackendの両方を、GPUなしで再現します。
class MockSceneRuntime final : public ISceneRuntime
{
public:
    explicit MockSceneRuntime(bool recordsDuringUpdate) : m_RecordsDuringUpdate(recordsDuringUpdate) {}

    bool Init(Window&, const PipelineSpecification&, const RHIShaderAssetSpecification&,
        const RHIShaderAssetSpecification&) override
    {
        return true;
    }
    RHISceneFrameLifecycle* GetFrameLifecycle() override { return HasFrame == true ? &Frame : nullptr; }
    bool PrepareScene(Scene&) override { return true; }
    bool RecordsDuringUpdate() const override { return m_RecordsDuringUpdate; }
    RHIFrameResult BeginUpdate() override
    {
        Calls.push_back(RuntimeCall::BeginUpdate);
        return m_RecordsDuringUpdate == true ? Frame.BeginFrame() : ISceneRuntime::BeginUpdate();
    }
    void SubmitUIFrame(const UIDrawList&, uint32_t, uint32_t, const math::Vec2&) override {}
    bool PrepareFrame() override
    {
        // 更新後にAcquireするBackendでは、Frame開始より前にGPU Resourceを準備します。
        BeginCountAtPrepare = Frame.BeginCount;
        Calls.push_back(RuntimeCall::Prepare);
        return PrepareSucceeds;
    }
    RHIFrameResult DrawPreparedFrame() override
    {
        Calls.push_back(RuntimeCall::Draw);
        return RHISceneMeshRenderer::FinishActiveFrame(Frame);
    }
    void DiscardPreparedFrame() override { Calls.push_back(RuntimeCall::Discard); }
    bool Resize(uint32_t width, uint32_t height) override
    {
        Calls.push_back(RuntimeCall::Resize);
        ResizedWidth = width;
        ResizedHeight = height;
        return ResizeSucceeds;
    }
    uint32_t GetWidth() const override { return ResizedWidth; }
    uint32_t GetHeight() const override { return ResizedHeight; }
    bool IsInitialized() const override { return true; }
    void Shutdown() override
    {
        if (pShutdownLog != nullptr)
        {
            pShutdownLog->push_back(RuntimeCall::Shutdown);
        }
    }

    // 1 Frameを、Applicationと同じ順序で進めます。
    RHIFrameResult RunFrame()
    {
        Calls.clear();
        const RHIFrameResult begin = BeginUpdate();
        return begin == RHIFrameResult::Success ? Application::CompleteSceneFrame(*this, 640u, 360u) : begin;
    }

    MockSceneFrameLifecycle Frame;
    std::vector<RuntimeCall> Calls;
    std::vector<RuntimeCall>* pShutdownLog = nullptr;
    int BeginCountAtPrepare = 0;
    uint32_t ResizedWidth = 0u;
    uint32_t ResizedHeight = 0u;
    bool HasFrame = true;
    bool PrepareSucceeds = true;
    bool ResizeSucceeds = true;

private:
    bool m_RecordsDuringUpdate = false;
};

void TestSceneRuntimeFrame()
{
    using Call = RuntimeCall;
    using Log = std::vector<RuntimeCall>;
    for (const bool recordsDuringUpdate : { false, true })
    {
        // 成功したFrameの開始・Submit・Presentは、どちらの方式でも1回ずつです。
        MockSceneRuntime runtime(recordsDuringUpdate);
        MockSceneFrameLifecycle& frame = runtime.Frame;
        for (int count = 1; count <= 3; ++count)
        {
            assert(runtime.RunFrame() == RHIFrameResult::Success);
            assert((runtime.Calls == Log{ Call::BeginUpdate, Call::Prepare, Call::Draw }));
            assert(frame.BeginCount == count && frame.EndCount == count && frame.PresentCount == count);
            assert(runtime.BeginCountAtPrepare == (recordsDuringUpdate == true ? count : count - 1));
        }

        // Prepareに失敗したFrameは、SubmitもPresentもせず破棄します。
        runtime.PrepareSucceeds = false;
        assert(runtime.RunFrame() == RHIFrameResult::FatalError);
        assert((runtime.Calls == Log{ Call::BeginUpdate, Call::Prepare, Call::Discard }));
        assert(frame.BeginCount == (recordsDuringUpdate == true ? 4 : 3));
        assert(frame.EndCount == 3 && frame.PresentCount == 3);
        runtime.PrepareSucceeds = true;

        // Submitの失敗ではPresentせず、Presentの失敗でも同じ終了経路へ進みます。
        frame.EndResult = RHIFrameResult::FatalError;
        assert(runtime.RunFrame() == RHIFrameResult::FatalError);
        assert((runtime.Calls == Log{ Call::BeginUpdate, Call::Prepare, Call::Draw, Call::Discard }));
        assert(frame.EndCount == 4 && frame.PresentCount == 3);
        frame.EndResult = RHIFrameResult::Success;
        frame.PresentResult = RHIFrameResult::FatalError;
        assert(runtime.RunFrame() == RHIFrameResult::FatalError);
        assert((runtime.Calls == Log{ Call::BeginUpdate, Call::Prepare, Call::Draw, Call::Discard }));
        assert(frame.EndCount == 5 && frame.PresentCount == 4);

        // PresentのResizeRequiredは再生成して継続します。再生成の失敗は継続しません。
        frame.PresentResult = RHIFrameResult::ResizeRequired;
        assert(runtime.RunFrame() == RHIFrameResult::ResizeRequired);
        assert((runtime.Calls == Log{ Call::BeginUpdate, Call::Prepare, Call::Draw, Call::Discard, Call::Resize }));
        assert(runtime.GetWidth() == 640u && runtime.GetHeight() == 360u);
        runtime.ResizeSucceeds = false;
        assert(runtime.RunFrame() == RHIFrameResult::FatalError);
        assert((runtime.Calls == Log{ Call::BeginUpdate, Call::Prepare, Call::Draw, Call::Discard, Call::Resize }));
    }

    // Acquireに失敗したFrameは、記録もSubmitもPresentもしません。
    MockSceneRuntime deferred(false);
    deferred.Frame.BeginResult = RHIFrameResult::ResizeRequired;
    assert(deferred.RunFrame() == RHIFrameResult::ResizeRequired);
    assert((deferred.Calls == Log{ Call::BeginUpdate, Call::Prepare, Call::Discard, Call::Resize }));
    deferred.Frame.BeginResult = RHIFrameResult::FatalError;
    assert(deferred.RunFrame() == RHIFrameResult::FatalError);
    assert((deferred.Calls == Log{ Call::BeginUpdate, Call::Prepare, Call::Discard }));
    assert(deferred.Frame.EndCount == 0 && deferred.Frame.PresentCount == 0);
    // Frame境界を渡せないRuntimeでは、準備も始めません。
    deferred.HasFrame = false;
    assert(deferred.RunFrame() == RHIFrameResult::FatalError);
    assert((deferred.Calls == Log{ Call::BeginUpdate, Call::Discard }));

    // 更新前の開始に失敗したFrameは、更新へ進めません。
    MockSceneRuntime immediate(true);
    immediate.Frame.BeginResult = RHIFrameResult::FatalError;
    assert(immediate.RunFrame() == RHIFrameResult::FatalError);
    assert((immediate.Calls == Log{ Call::BeginUpdate }));

    // 既定の補助Window・Capture・Computeは未対応として拒否し、別の経路へ切り替えません。
    MockOpenGLWindow window;
    assert(immediate.CreateAuxiliaryUIWindow(window) == false);
    assert(immediate.RenderAuxiliaryUIWindow(window, UIDrawList{}) == RHIFrameResult::FatalError);
    assert(immediate.SupportsSceneFrameCapture() == false && immediate.CaptureMainSceneFrame() == false);
    assert(immediate.CreateComputeCommandEncoder() == nullptr);

    // 初期化前に失敗した場合も、Sceneの参照をRuntimeより先に解放します。
    Log shutdownLog;
    auto owned = CreateScope<MockSceneRuntime>(false);
    owned->pShutdownLog = &shutdownLog;
    Application::ExplicitSceneHooks hooks;
    hooks.OnScene = []() {};
    hooks.OnBeforeShutdown = [&shutdownLog]() { shutdownLog.push_back(Call::ReleaseScene); };
    assert(Application::RunInitializedExplicitScene(CreateScope<MockOpenGLWindow>(), std::move(owned),
        RHIExplicitSceneSpecification{}, hooks, [](ISceneRuntime&) { return true; }) == 1);
    assert((shutdownLog == Log{ Call::ReleaseScene, Call::Shutdown }));
}
} // namespace

void RunExplicitSceneFrameSelfTests()
{
    TestSceneRuntimeFrame();
    TestResourceLifetimeAndCompletion();
    TestTransparentSort();
    TestDrawStatistics();
    TestDebugLineQueue();
    TestScreenPassContract();
    TestSceneEffects();
    TestUIPreparation();
    TestScenePipelineSelection();
    TestMaterialColorContract();
    TestMaterialParameterContract();
    TestNormalTransform();
    TestMaterialPipelinesAndDraw();
    TestSubmittedMaterialSnapshot();
    TestTextureAssetDeviceCache();
    TestTextureAssetDecodedRGBA();
    TestMeshBufferRevisions();
    TestGraphicsPipelineContractAndCache();
    TestSceneCommandContract();
    MockPipelineDevice colorDevice(RHIBackend::DirectX12);
    TestSubmittedMaterialColors(colorDevice);

    // 比較SceneのCPU構成はGPUなしでも生成でき、経過時間やBackend専用Demoに依存しません。
    const PipelineSpecification comparisonPipeline = EditorBackendComparisonScene::GetPipelineSpecification();
    assert(comparisonPipeline.Topology == PrimitiveTopology::Triangles);
    assert(comparisonPipeline.Cull == CullMode::None);
    assert(comparisonPipeline.FrontFaceMode == FrontFace::CounterClockwise);
    assert(comparisonPipeline.DepthTest == true && comparisonPipeline.DepthWrite == true);
    assert(comparisonPipeline.DepthCompare == DepthCompareOperator::LessEqual);
    assert(comparisonPipeline.Blend == false && comparisonPipeline.Shader == nullptr);
    EditorBackendComparisonScene comparison(LegacyMeshResourceCreation::Deferred);
    comparison.OnCreate();
    assert(comparison.IsReady() == true);
    std::size_t entityCount = 0u;
    std::size_t meshCount = 0u;
    std::weak_ptr<Mesh> comparisonMesh;
    std::weak_ptr<Material> comparisonMaterial;
    for (auto [entity, tag] : comparison.View<TagComponent>())
    {
        ++entityCount;
        assert(entity.HasComponent<RigidBodyComponent>() == false);
        if (entity.HasComponent<MeshRendererComponent>() == true)
        {
            ++meshCount;
            const auto& renderer = entity.GetComponent<MeshRendererComponent>();
            assert(renderer.Mesh != nullptr && renderer.Material != nullptr);
            assert(renderer.Mesh->GetVertexArray() == nullptr);
            assert(renderer.Material->HasLegacyPipeline() == false);
            assert(renderer.Material->GetSurfaceType() == MaterialSurfaceType::Opaque);
            assert(renderer.Material->GetRHITexture() == nullptr);
            assert(renderer.Material->GetRHITint() == (std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f}));
            comparisonMesh = renderer.Mesh;
            comparisonMaterial = renderer.Material;
        }
    }
    assert(entityCount == 5u && meshCount == 4u);
    Entity comparisonCamera = SceneCameraSystem::FindPrimaryCameraEntity(comparison);
    assert(static_cast<bool>(comparisonCamera) == true);
    std::ostringstream initialManifest;
    comparison.WriteManifest(initialManifest);
    comparison.OnCreate(); // 二重AttachでEntityを増やしません。
    comparison.OnUpdate(100.0f);
    std::ostringstream unchangedManifest;
    comparison.WriteManifest(unchangedManifest);
    assert(initialManifest.str() == unchangedManifest.str());
    WindowResizeEvent comparisonResize(1000u, 1000u);
    comparison.OnEvent(comparisonResize);
    SceneCamera* resizedCamera = SceneCameraSystem::UpdatePrimaryCamera(comparison, 1000.0f, 1000.0f);
    assert(resizedCamera != nullptr && resizedCamera->GetAspectRatio() == 1.0f);
    comparison.OnDestroy();
    assert(comparison.IsReady() == false);
    assert(comparison.IsEntityAlive(comparisonCamera) == false);
    assert(comparisonMesh.expired() == true && comparisonMaterial.expired() == true);
    comparison.OnCreate();
    assert(comparison.IsReady() == true);
    comparison.OnDestroy();

    // 0寸法等でViewportを設定できない時、描画側は依然Fatalを返します。
    // 失敗したBeginはActive Frameを残さず、復帰後に同じLifecycleを再利用できます。
    MockOpenGLWindow glWindow;
    OpenGLSceneFrameLifecycle glFrame(glWindow);
    assert(glFrame.BeginFrame() == RHIFrameResult::FatalError);
    assert(glFrame.EndFrame() == RHIFrameResult::FatalError);
    assert(glFrame.Present() == RHIFrameResult::FatalError);
    assert(glWindow.PresentCalls == 0);
    glWindow.ViewportAvailable = true;
    for (int cycle = 0; cycle < 3; ++cycle)
    {
        assert(glFrame.BeginFrame() == RHIFrameResult::Success);
        assert(glFrame.BeginFrame() == RHIFrameResult::FatalError);
        assert(glFrame.EndFrame() == RHIFrameResult::Success);
        assert(glFrame.Present() == RHIFrameResult::Success);
        glWindow.ViewportAvailable = false;
        assert(glFrame.BeginFrame() == RHIFrameResult::FatalError);
        glWindow.ViewportAvailable = true;
    }
    assert(glWindow.PresentCalls == 3);
    const int viewportCalls = glWindow.ViewportCalls;
    glWindow.ContextAvailable = false;
    assert(glFrame.BeginFrame() == RHIFrameResult::FatalError);
    assert(glWindow.ViewportCalls == viewportCalls);

    // Picking用EntityIndexはScene QueueからCamera別Snapshotへ値でコピーします。
    // GenerationはReadback後にSceneの正規データから再取得するためGPU Snapshotへ含めません。
    RHISceneMesh pickingMesh{};
    pickingMesh.EntityID = 42u;
    const std::vector<RHISceneDrawItem> pickingItems =
        RHISceneDrawItemBuilder::Build(
            math::Mat4::Identity(), math::Mat4::Identity(),
            std::vector<RHISceneMesh>{ pickingMesh }, math::Mat4::Identity());
    assert(pickingItems.size() == 1u);
    assert(pickingItems[0].EntityID == 42u);

    // Vulkan GLSLはPosition/Color/UVの3属性、現行DXILは未使用NORMALを含む4属性です。
    // 共通Mesh strideは維持しつつ、Pipeline入力だけをShader Signatureへ一致させます。
    PipelineSpecification sourcePipeline{};
    MockPipelineDevice vulkanDevice(RHIBackend::Vulkan);
    Ref<RHIGraphicsPipeline> opaque;
    Ref<RHIGraphicsPipeline> transparent;
    const RHIShaderBinary spirv = MakeShaderBinary(RHIShaderBinaryFormat::SPIRV);
    assert(Renderer::CreateRHIScenePipelines(vulkanDevice, sourcePipeline,
        spirv, spirv, opaque, transparent) == true);
    assert(vulkanDevice.Specifications.size() == 2u);
    assert(vulkanDevice.Specifications[0].VertexAttributes.size() == 3u);
    assert(vulkanDevice.Specifications[1].VertexAttributes.size() == 3u);

    MockPipelineDevice dx12Device(RHIBackend::DirectX12);
    const RHIShaderBinary dxil = MakeShaderBinary(RHIShaderBinaryFormat::DXIL);
    assert(Renderer::CreateRHIScenePipelines(dx12Device, sourcePipeline,
        dxil, dxil, opaque, transparent) == true);
    assert(dx12Device.Specifications.size() == 2u);
    assert(dx12Device.Specifications[0].VertexAttributes.size() == 4u);
    assert(dx12Device.Specifications[0].VertexAttributes[3].Location == 3u);

    RHIDebugLinePipelines debugLines;
    assert(Renderer::CreateRHIDebugLinePipelines(
        dx12Device, dxil, dxil, debugLines) == true);
    assert(dx12Device.Specifications.size() == 4u);
    for (std::size_t index = 2u; index < 4u; ++index)
    {
        const RHIGraphicsPipelineSpecification& line = dx12Device.Specifications[index];
        assert(line.VertexAttributes.size() == 4u && line.VertexAttributes[3].Location == 3u);
        assert(line.Topology == PrimitiveTopology::Lines && line.DepthWrite == false);
        assert(line.DepthTest == (index == 3u));
    }
    assert(debugLines.DepthTested->GetSpecification().DepthCompare == DepthCompareOperator::LessEqual);

    Ref<RHIGraphicsPipeline> pickingPipeline;
    assert(Renderer::CreateRHIEntityPickingPipeline(
        dx12Device, sourcePipeline, dxil, dxil, pickingPipeline) == true);
    assert(dx12Device.Specifications.size() == 5u);
    const RHIGraphicsPipelineSpecification& pickingSpecification =
        dx12Device.Specifications[4];
    assert(pickingSpecification.ColorFormat == RHIColorFormat::R32Sint);
    assert(pickingSpecification.Cull == CullMode::None);
    assert(pickingSpecification.DepthCompare == DepthCompareOperator::LessEqual);
    assert(pickingSpecification.DepthTest == true);
    assert(pickingSpecification.DepthWrite == true);
    assert(pickingSpecification.Blend == false);

    Ref<RHIGraphicsPipeline> outlinePipeline;
    assert(Renderer::CreateRHISelectionOutlinePipeline(
        dx12Device, *opaque, dxil, outlinePipeline) == true);
    const RHIGraphicsPipelineSpecification& outline = outlinePipeline->GetSpecification();
    assert(outline.ColorFormat == opaque->GetSpecification().ColorFormat);
    assert(outline.DepthFormat == opaque->GetSpecification().DepthFormat);
    assert(outline.VertexAttributes.size() == 4u);
    assert(outline.Cull == CullMode::Front);
    assert(outline.FrontFaceMode == FrontFace::CounterClockwise);
    assert(outline.DepthCompare == DepthCompareOperator::LessEqual);
    assert(outline.DepthTest == true && outline.DepthWrite == false && outline.Blend == false);

    // TitleのようにCameraを登録しないFrameでも、古いMeshを捨ててUI描画へ進めます。
    Renderer::BeginScene();
    Renderer::PreparedRHISceneFrame uiOnlyFrame;
    uiOnlyFrame.Items.emplace_back();
    const auto clipCorrection = RHISceneDrawItemBuilder::VulkanClipCorrection();
    assert(Renderer::PrepareRHISceneFrame(dx12Device, opaque, transparent,
        nullptr, clipCorrection, uiOnlyFrame) == true);
    assert(uiOnlyFrame.Items.empty() == true);
    assert(uiOnlyFrame.OpaquePipeline == opaque && uiOnlyFrame.TransparentPipeline == transparent);
    assert(Renderer::PrepareRHISceneFrame(dx12Device, nullptr, transparent,
        nullptr, clipCorrection, uiOnlyFrame) == false);
    assert(uiOnlyFrame.OpaquePipeline == nullptr);

    // Explicit BackendのFont AtlasはLegacy Textureを作らず、Pixel Assetを描画準備時にUploadします。
    TextureAssetPixelData atlasPixels{};
    atlasPixels.Width = 2u;
    atlasPixels.Height = 2u;
    atlasPixels.Format = TextureFormat::RGBA8;
    atlasPixels.GenerateMips = false;
    atlasPixels.Pixels.resize(16u, std::byte{ 0xff });
    Ref<TextureAsset> pixelOnlyAsset = CreateRef<TextureAsset>(
        "explicit-font-atlas-test", Ref<Texture>{}, std::move(atlasPixels));
    assert(pixelOnlyAsset->IsValid() == true);
    assert(pixelOnlyAsset->GetTexture() == nullptr);
    assert(pixelOnlyAsset->HasPixelData() == true);
    UIFontAtlas fontAtlas;
    assert(fontAtlas.Initialize(pixelOnlyAsset, 2u, 2u) == true);
    assert(fontAtlas.GetTexture() == pixelOnlyAsset);

    using CallLog = std::vector<Call>;
    CallLog calls;
    uint32_t resizedWidth = 0u;
    uint32_t resizedHeight = 0u;
    bool forceResize = false;
    bool resizeSucceeds = true;

    Application::ExplicitSceneCallbacks callbacks;
    callbacks.DiscardPrepared = [&calls]()
    {
        calls.push_back(Call::Discard);
    };
    callbacks.Resize = [&calls, &resizedWidth, &resizedHeight,
        &forceResize, &resizeSucceeds](uint32_t width, uint32_t height, bool force)
    {
        calls.push_back(Call::Resize);
        resizedWidth = width;
        resizedHeight = height;
        forceResize = force;
        return resizeSucceeds;
    };

    // 成功時はSnapshotを保持したまま次のFrameへ進み、Resizeを呼びません。
    assert(Application::HandleExplicitSceneFrameResult(
        RHIFrameResult::Success, 1280u, 720u, callbacks) == true);
    assert(calls.empty() == true);

    // Surface変更では寸法が不変でもDiscard -> 強制Resizeの順序を守ります。
    assert(Application::HandleExplicitSceneFrameResult(
        RHIFrameResult::ResizeRequired, 1280u, 720u, callbacks) == true);
    assert(calls.size() == 2u);
    assert(calls[0] == Call::Discard);
    assert(calls[1] == Call::Resize);
    assert(resizedWidth == 1280u);
    assert(resizedHeight == 720u);
    assert(forceResize == true);

    // Resizeに失敗してもSnapshotを破棄した状態でRunnerへ失敗を返します。
    calls.clear();
    resizeSucceeds = false;
    assert(Application::HandleExplicitSceneFrameResult(
        RHIFrameResult::ResizeRequired, 1920u, 1080u, callbacks) == false);
    assert(calls.size() == 2u);
    assert(calls[0] == Call::Discard);
    assert(calls[1] == Call::Resize);
    assert(resizedWidth == 1920u);
    assert(resizedHeight == 1080u);

    // FatalErrorではResizeせずSnapshotだけを破棄します。
    calls.clear();
    assert(Application::HandleExplicitSceneFrameResult(
        RHIFrameResult::FatalError, 1920u, 1080u, callbacks) == false);
    assert(calls.size() == 1u);
    assert(calls[0] == Call::Discard);

    // Resize Callbackが未設定でも、先にSnapshotを破棄して安全に失敗します。
    calls.clear();
    callbacks.Resize = nullptr;
    assert(Application::HandleExplicitSceneFrameResult(
        RHIFrameResult::ResizeRequired, 1920u, 1080u, callbacks) == false);
    assert(calls.size() == 1u);
    assert(calls[0] == Call::Discard);

    // Discard Callbackがない場合もFatalErrorは継続扱いにしません。
    calls.clear();
    callbacks.DiscardPrepared = nullptr;
    assert(Application::HandleExplicitSceneFrameResult(
        RHIFrameResult::FatalError, 1920u, 1080u, callbacks) == false);
    assert(calls.empty() == true);

    // Window寸法変更時のResize失敗でも、Frameを開始せずSnapshotを破棄します。
    calls.clear();
    callbacks.DiscardPrepared = [&calls]()
    {
        calls.push_back(Call::Discard);
    };
    assert(Application::HandleExplicitSceneResizeResult(true, callbacks) == true);
    assert(calls.empty() == true);
    assert(Application::HandleExplicitSceneResizeResult(false, callbacks) == false);
    assert(calls.size() == 1u && calls[0] == Call::Discard);

    // Callback未設定でもResize失敗は成功扱いにしません。
    calls.clear();
    callbacks.DiscardPrepared = nullptr;
    assert(Application::HandleExplicitSceneResizeResult(false, callbacks) == false);
    assert(calls.empty() == true);

    // PrepareはBeginFrameより前に実行し、Acquire失敗時はDrawへ進めません。
    MockSceneFrameLifecycle frame;
    std::vector<int> frameCalls;
    const auto prepare = [&frameCalls]()
    {
        frameCalls.push_back(1);
        return true;
    };
    const auto draw = [&frameCalls]()
    {
        frameCalls.push_back(3);
        return RHIFrameResult::Success;
    };
    assert(Application::ExecuteExplicitSceneFrame(frame, prepare, draw) ==
        RHIFrameResult::Success);
    assert(frame.BeginCount == 1);
    assert(frameCalls.size() == 2u);
    assert(frameCalls[0] == 1 && frameCalls[1] == 3);
    // Drawの内部でEndFrame/Presentを行うため、MockのDrawはそれらを呼びません。
    assert(frame.EndCount == 0 && frame.PresentCount == 0);

    frameCalls.clear();
    frame.BeginResult = RHIFrameResult::ResizeRequired;
    assert(Application::ExecuteExplicitSceneFrame(frame, prepare, draw) ==
        RHIFrameResult::ResizeRequired);
    assert(frame.BeginCount == 2);
    assert(frameCalls.size() == 1u && frameCalls[0] == 1);

    frameCalls.clear();
    frame.BeginResult = RHIFrameResult::FatalError;
    assert(Application::ExecuteExplicitSceneFrame(frame, prepare, draw) ==
        RHIFrameResult::FatalError);
    assert(frame.BeginCount == 3);
    assert(frameCalls.size() == 1u && frameCalls[0] == 1);

    // Prepare失敗ではAcquire自体を開始しません。
    frameCalls.clear();
    const auto failedPrepare = [&frameCalls]()
    {
        frameCalls.push_back(1);
        return false;
    };
    assert(Application::ExecuteExplicitSceneFrame(frame, failedPrepare, draw) ==
        RHIFrameResult::FatalError);
    assert(frame.BeginCount == 3);
    assert(frameCalls.size() == 1u && frameCalls[0] == 1);

    // DrawのResizeRequired/FatalErrorは加工せずRunnerの後始末へ伝えます。
    frame.BeginResult = RHIFrameResult::Success;
    const auto resizeDraw = []() { return RHIFrameResult::ResizeRequired; };
    const auto failedDraw = []() { return RHIFrameResult::FatalError; };
    assert(Application::ExecuteExplicitSceneFrame(frame, prepare, resizeDraw) ==
        RHIFrameResult::ResizeRequired);
    assert(Application::ExecuteExplicitSceneFrame(frame, prepare, failedDraw) ==
        RHIFrameResult::FatalError);
    assert(frame.BeginCount == 5);

    // 必須Callback未設定はGPU Frameを開始せず失敗します。
    const std::function<bool()> missingPrepare;
    const std::function<RHIFrameResult()> missingDraw;
    assert(Application::ExecuteExplicitSceneFrame(frame, missingPrepare, draw) ==
        RHIFrameResult::FatalError);
    assert(Application::ExecuteExplicitSceneFrame(frame, prepare, missingDraw) ==
        RHIFrameResult::FatalError);
    assert(frame.BeginCount == 5);

    // Submit成功時だけPresentへ進み、両結果を加工せず返します。
    std::ostringstream measurementOutput;
    std::vector<Diagnostics::DiagnosticEvent> subsystemEvents;
    std::vector<std::unique_ptr<Diagnostics::IDiagnosticSink>> sinks;
    sinks.push_back(std::make_unique<Diagnostics::ConsoleSink>(measurementOutput));
    sinks.push_back(std::make_unique<SubsystemCaptureSink>(subsystemEvents));
    Diagnostics::DiagnosticSession measurementSession(std::move(sinks));
    const bool measurementsWereEnabled = Diagnostics::IsMeasurementsEnabled();
    Diagnostics::SetMeasurementsEnabled(true);
    frame.FinishCalls.clear();
    assert(RHISceneMeshRenderer::FinishActiveFrame(frame) ==
        RHIFrameResult::Success);
    assert(frame.FinishCalls.size() == 2u);
    assert(frame.FinishCalls[0] == 1 && frame.FinishCalls[1] == 2);
    Diagnostics::FlushDiagnostics();
    // 計測がSubmit/Presentの順序を変えず、成功値とCPU区間を同じSinkへ渡すことを確認します。
    if (measurementSession.IsActive() == true && Diagnostics::IsMeasurementsEnabled() == true)
    {
        assert(measurementOutput.str().find("name=RHI.Submit ") != std::string::npos);
        assert(measurementOutput.str().find("name=RHI.Submit.Success value=1") != std::string::npos);
    }
    assert(frame.EndCount == 1 && frame.PresentCount == 1);

    // Submit失敗・ResizeRequiredではPresentせず、Context終了/Resize判断へ渡します。
    frame.FinishCalls.clear();
    frame.EndResult = RHIFrameResult::FatalError;
    assert(RHISceneMeshRenderer::FinishActiveFrame(frame) ==
        RHIFrameResult::FatalError);
    assert(frame.FinishCalls.size() == 1u && frame.FinishCalls[0] == 1);
    assert(frame.PresentCount == 1);

    frame.FinishCalls.clear();
    frame.EndResult = RHIFrameResult::ResizeRequired;
    assert(RHISceneMeshRenderer::FinishActiveFrame(frame) ==
        RHIFrameResult::ResizeRequired);
    assert(frame.FinishCalls.size() == 1u && frame.FinishCalls[0] == 1);
    assert(frame.PresentCount == 1);
    Diagnostics::FlushDiagnostics();
    if (measurementSession.IsActive() == true && Diagnostics::IsMeasurementsEnabled() == true)
    {
        assert(measurementOutput.str().find("name=RHI.Submit.Success value=0") != std::string::npos);
    }

    // Present失敗・ResizeRequiredはSubmit済みFrameの結果としてRunnerへ伝えます。
    frame.EndResult = RHIFrameResult::Success;
    frame.FinishCalls.clear();
    frame.PresentResult = RHIFrameResult::FatalError;
    assert(RHISceneMeshRenderer::FinishActiveFrame(frame) ==
        RHIFrameResult::FatalError);
    assert(frame.FinishCalls.size() == 2u);
    assert(frame.FinishCalls[0] == 1 && frame.FinishCalls[1] == 2);

    frame.FinishCalls.clear();
    frame.PresentResult = RHIFrameResult::ResizeRequired;
    assert(RHISceneMeshRenderer::FinishActiveFrame(frame) ==
        RHIFrameResult::ResizeRequired);
    assert(frame.FinishCalls.size() == 2u);
    assert(frame.FinishCalls[0] == 1 && frame.FinishCalls[1] == 2);
    // 空のSceneでも実Physics Step入口を通し、GPU不要で接続箇所の発行を確認します。
    {
        Scene diagnosticScene;
        ph::PhysicsWorld physics;
        physics.Step(diagnosticScene, 1.0f / 60.0f);
    }
    Diagnostics::FlushDiagnostics();
    if (measurementSession.IsActive() == true && Diagnostics::IsMeasurementsEnabled() == true)
    {
        assert(measurementOutput.str().find("name=PhysicsStep ") != std::string::npos);
        assert(measurementOutput.str().find("name=Physics.Collision.Manifolds value=0") != std::string::npos);
    }
    // 診断有効/無効で同じ入力を進め、実集計値との一致と物理結果の不変性を確認します。
    const auto hasCounter = [&subsystemEvents](const char* name, Diagnostics::DiagnosticCategory category, double value)
    {
        return std::any_of(subsystemEvents.begin(), subsystemEvents.end(), [&](const auto& event)
        {
            const auto* metric = std::get_if<Diagnostics::DiagnosticMetric>(&event.Payload);
            return metric != nullptr && metric->Kind == Diagnostics::DiagnosticMetricKind::Counter
                && metric->GetName() == name && event.Category == category && metric->Value == value;
        });
    };
    {
        const auto makePair = [](Scene& scene)
        {
            Entity first = scene.CreateEntity("DiagnosticSphereA");
            first.AddComponent<ColliderComponent>().Type = ColliderType::Sphere;
            first.AddComponent<RigidBodyComponent>();
            Entity second = scene.CreateEntity("DiagnosticSphereB");
            second.GetComponent<TransformComponent>().Position = { 0.5f, 0.0f, 0.0f };
            second.AddComponent<ColliderComponent>().Type = ColliderType::Sphere;
            second.AddComponent<RigidBodyComponent>();
            return first;
        };
        Scene enabledScene, disabledScene;
        Entity enabledBody = makePair(enabledScene);
        Entity disabledBody = makePair(disabledScene);
        ph::PhysicsWorld enabledPhysics, disabledPhysics;
        Diagnostics::SetDiagnosticCategoryEnabled(Diagnostics::DiagnosticCategory::Physics, false);
        disabledPhysics.Step(disabledScene, 1.0f / 60.0f);
        Diagnostics::SetDiagnosticCategoryEnabled(Diagnostics::DiagnosticCategory::Physics, true);
        enabledPhysics.Step(enabledScene, 1.0f / 60.0f);
        const auto delta = enabledBody.GetComponent<TransformComponent>().Position
            - disabledBody.GetComponent<TransformComponent>().Position;
        assert(delta.Length() < 1.0e-6f);
        Diagnostics::FlushDiagnostics();
        if (measurementSession.IsActive() == true && Diagnostics::IsMeasurementsEnabled() == true)
        {
            const auto& statistics = enabledPhysics.GetSolverDebugStatistics();
            assert(statistics.ManifoldCount > 0 && statistics.ContactPointCount > 0);
            assert(hasCounter("Physics.Collision.BroadPhasePairs", Diagnostics::DiagnosticCategory::Physics,
                static_cast<double>(enabledPhysics.GetBroadPhasePairs().size())));
            assert(hasCounter("Physics.Collision.ContactPoints", Diagnostics::DiagnosticCategory::Physics, statistics.ContactPointCount));
            assert(hasCounter("Physics.Solver.VelocityIterations", Diagnostics::DiagnosticCategory::Physics, statistics.VelocityIterations));
        }
    }
    {
        ph::SoftBodySolver enabledSolver;
        enabledSolver.SetGravity({ 0, 0, 0 });
        enabledSolver.GetSettings().SolverIterations = 2;
        enabledSolver.GetSettings().DetailedParticleTriangleProfilingEnabled = true;
        ph::SoftBodyClothSettings clothSettings;
        clothSettings.Rows = 1;
        clothSettings.Columns = 1;
        clothSettings.PinTopLeft = false;
        clothSettings.PinTopRight = false;
        const auto cloth = ph::SoftBodyClothBuilder::Build(enabledSolver, clothSettings);
        const auto probe = enabledSolver.AddParticle({ 0, 0, 0.001f }, 1.0f);
        ph::SoftBodySolver disabledSolver(enabledSolver);
        ph::SoftBodySelfCollisionSettings particles;
        particles.Enabled = false;
        ph::SoftBodyParticleTriangleSelfCollisionSettings triangles;
        triangles.Enabled = true;
        triangles.Thickness = 0.05f;
        Diagnostics::SetDiagnosticCategoryEnabled(Diagnostics::DiagnosticCategory::SoftBody, false);
        disabledSolver.StepWithSelfCollisions(1.0f / 60.0f, cloth, particles, triangles);
        Diagnostics::SetDiagnosticCategoryEnabled(Diagnostics::DiagnosticCategory::SoftBody, true);
        enabledSolver.StepWithSelfCollisions(1.0f / 60.0f, cloth, particles, triangles);
        assert((enabledSolver.GetParticles()[probe].Position - disabledSolver.GetParticles()[probe].Position).Length() < 1.0e-6f);
        Diagnostics::FlushDiagnostics();
        if (measurementSession.IsActive() == true && Diagnostics::IsMeasurementsEnabled() == true)
        {
            const auto& statistics = enabledSolver.GetParticleTriangleCollisionStatistics();
            assert(statistics.CandidateCount > 0 && statistics.PositionCorrectionCount > 0);
            assert(hasCounter("SoftBody.ParticleTriangle.Candidates", Diagnostics::DiagnosticCategory::SoftBody, static_cast<double>(statistics.CandidateCount)));
            assert(hasCounter("SoftBody.ParticleTriangle.Constraints", Diagnostics::DiagnosticCategory::SoftBody, static_cast<double>(statistics.ConstraintCount)));
            assert(hasCounter("SoftBody.ParticleTriangle.Corrections", Diagnostics::DiagnosticCategory::SoftBody, static_cast<double>(statistics.PositionCorrectionCount)));
        }
        const auto detailedEnd = subsystemEvents.size();
        enabledSolver.GetSettings().DetailedParticleTriangleProfilingEnabled = false;
        enabledSolver.StepWithSelfCollisions(1.0f / 60.0f, cloth, particles, triangles);
        Diagnostics::FlushDiagnostics();
        if (measurementSession.IsActive() == true && Diagnostics::IsMeasurementsEnabled() == true)
        {
            assert(hasCounter("SoftBody.ParticleTriangle.DetailedCollected", Diagnostics::DiagnosticCategory::SoftBody, 0));
            for (std::size_t index = detailedEnd; index < subsystemEvents.size(); ++index)
            {
                const auto* metric = std::get_if<Diagnostics::DiagnosticMetric>(&subsystemEvents[index].Payload);
                if (metric != nullptr)
                {
                    assert(metric->GetName() != "SoftBody.ParticleTriangle.Constraints"
                        && metric->GetName() != "SoftBody.ParticleTriangle.Corrections");
                }
            }
        }
    }
    {
        Renderer::BeginFrame();
        {
            RendererFrameDiagnostics frameStatistics;
            Renderer::RecordIndexedDraw(6, PrimitiveTopology::Triangles);
            Renderer::RecordIndexedDraw(2, PrimitiveTopology::Lines);
        }
        Diagnostics::FlushDiagnostics();
        assert(Renderer::GetStatistics().DrawCalls == 2 && Renderer::GetStatistics().TriangleCount == 2);
        if (measurementSession.IsActive() == true && Diagnostics::IsMeasurementsEnabled() == true)
        {
            assert(hasCounter("Renderer.DrawCalls", Diagnostics::DiagnosticCategory::Renderer, 2));
            assert(hasCounter("Renderer.Indices", Diagnostics::DiagnosticCategory::Renderer, 8));
            assert(hasCounter("Renderer.RHI.LiveWrappers", Diagnostics::DiagnosticCategory::Renderer,
                static_cast<double>(RHIResource::GetLiveWrapperCount())));
        }
        const auto publishedCount = subsystemEvents.size();
        Renderer::PublishFrameDiagnostics();
        Diagnostics::FlushDiagnostics();
        assert(subsystemEvents.size() == publishedCount);
    }
    Diagnostics::SetMeasurementsEnabled(measurementsWereEnabled);
}
} // namespace Raven::tests
