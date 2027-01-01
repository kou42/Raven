// GPU Contextを作成してTexture upload診断を検証する独立した統合テストです。
// GLFW / GLAD / Raven本体をリンクし、描画可能なOpenGL環境で実行してください。
// 通常のUITextReflowTestsはGPU不要のまま維持します。
#include "ComputeSmokeReference.h"
#include "Raven/Renderer/Compute/GPUComputeResources.h"
#include "Raven/Renderer/Compute/GPUIndirectArguments.h"
#include "Raven/Renderer/Compute/GPUStreamCompaction.h"
#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Renderer/Texture/Texture.h"
#include "Raven/Renderer/RHI/RHITypes.h"
#include "Raven/Renderer/RHI/RHIShaderBinaryLoader.h"
#include "Raven/Scene/SceneManager.h"
#include "Raven/Platform/OpenGL/OpenGLContext.h"
#include "Raven/Platform/OpenGL/OpenGLSceneRuntime.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHITexture.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIDevice.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHICommandList.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/Camera/Camera.h"
#include "Raven/Renderer/Material/LitMaterialFactory.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Renderer/Mesh/PrimitiveMeshFactory.h"
#include "Raven/Physics/Fluid/Debug/FluidSurfaceRenderer.h"
#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/RHI/RHICompute.h"
#include "Raven/Renderer/RHI/RHISceneEffect.h"
#include "Raven/Renderer/RHI/RHISceneDrawItemBuilder.h"
#include "Raven/UI/Text/UIFontAtlasBuilder.h"
#include "Raven/UI/Core/UIContext.h"
#include "Raven/UI/Docking/UIDockSpace.h"
#include "Raven/UI/Widgets/UIPanel.h"
#include "Raven/Core/Window.h"
#include "Raven/Platform/DirectX12/DX12SceneRuntime.h"
#include "Raven/Platform/Vulkan/VulkanSceneRuntime.h"
#include "Raven/Platform/Vulkan/VulkanSceneRHIDevice.h"
#include "Raven/Platform/Vulkan/VulkanSceneCommandList.h"
#include "Raven/Assets/RHIShaderAsset.h"
#include "Raven/Platform/DirectX12/DX12OffscreenRenderTarget.h"
#include "Raven/UI/Rendering/OpenGLUIRenderer.h"
#include "Raven/UI/Svg/UISvg.h"
#include <algorithm>
#include <iterator>
#include <vector>
#include <cstring>
#include <functional>

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <cstddef>
#include <cstdint>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <cmath>
#include <array>

bool LoadComputeTestShader(Raven::RHIBackend backend, const std::string& sourceName,
    const std::string& binaryName, Raven::RHIComputePipelineSpecification& shader);

namespace
{
bool Check(bool condition, const char* label)
{
    if (condition == false)
    {
        std::cerr << "[FAIL] " << label << '\n';
        return false;
    }
    return true;
}

bool TestUpload()
{
    Raven::TextureSpecification specification{};
    specification.Width = 2u;
    specification.Height = 2u;
    specification.Format = Raven::TextureFormat::RGBA8;
    specification.GenerateMips = false;
    const std::uint8_t pixels[16] =
    {
        255u, 0u, 0u, 255u, 0u, 255u, 0u, 255u,
        0u, 0u, 255u, 255u, 255u, 255u, 255u, 255u
    };
    Raven::TextureCreationFailure failure = Raven::TextureCreationFailure::UploadFailed;
    Raven::Ref<Raven::Texture> texture =
        Raven::Texture::Create(specification, pixels, sizeof(pixels), &failure);
    if (Check(texture != nullptr, "valid diagnostic Texture creation") == false ||
        Check(failure == Raven::TextureCreationFailure::None, "valid upload diagnostic") == false)
    {
        return false;
    }

    // 単なるGL errorなしではなく、実際のGPU Texture内容まで読み戻して確認します。
    std::uint8_t readback[sizeof(pixels)]{};
    glBindTexture(GL_TEXTURE_2D, texture->GetID());
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, readback);
    if (Check(glGetError() == GL_NO_ERROR, "Texture readback GL error") == false)
    {
        return false;
    }
    for (std::size_t index = 0u; index < sizeof(pixels); ++index)
    {
        if (Check(readback[index] == pixels[index], "uploaded pixels match readback") == false)
        {
            return false;
        }
    }

    Raven::OpenGLRHITexture rhiTexture(
        Raven::RHITextureSpecification{ 2u, 2u, Raven::RHITextureFormat::RGBA8,
            Raven::RHITextureUsage::Sampled, false, "UI upload test" });
    if (Check(rhiTexture.GetRendererID() != 0u, "RHI Texture created") == false ||
        Check(rhiTexture.TrySetData(pixels, sizeof(pixels) - 1u) == false,
            "RHI rejects incorrect upload size") == false ||
        Check(rhiTexture.TrySetData(nullptr, sizeof(pixels)) == false,
            "RHI rejects null upload") == false ||
        Check(rhiTexture.TrySetData(pixels, sizeof(pixels)) == true,
            "RHI accepts valid upload") == false)
    {
        return false;
    }

    // 1 pixel幅RGB8は1行が3 bytesです。CPU Assetと同じく行間paddingなしで転送します。
    const std::uint8_t packedRGB[6] = {255, 0, 0, 0, 0, 255};
    Raven::OpenGLRHITexture rgbTexture(
        Raven::RHITextureSpecification{1u, 2u, Raven::RHITextureFormat::RGB8,
            Raven::RHITextureUsage::Sampled, false, "packed RGB8 upload test"},
        packedRGB, sizeof(packedRGB));
    if (Check(rgbTexture.GetRendererID() != 0u, "packed RGB8 texture created") == false)
    {
        return false;
    }

    GLint previousPack = 4;
    glGetIntegerv(GL_PACK_ALIGNMENT, &previousPack);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    std::uint8_t packedReadback[sizeof(packedRGB)]{};
    glBindTexture(GL_TEXTURE_2D, rgbTexture.GetRendererID());
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_UNSIGNED_BYTE, packedReadback);
    glPixelStorei(GL_PACK_ALIGNMENT, previousPack);
    if (Check(glGetError() == GL_NO_ERROR, "packed RGB8 readback GL error") == false ||
        Check(std::equal(std::begin(packedRGB), std::end(packedRGB), std::begin(packedReadback)),
            "packed RGB8 rows match") == false)
    {
        return false;
    }

    // 既存GL errorをTexture転送の成功として扱わないことを確認します。
    while (glGetError() != GL_NO_ERROR)
    {
    }
    glBindTexture(GL_TEXTURE_2D, texture->GetID());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, -1);
    if (Check(glGetError() == GL_INVALID_ENUM, "GL error injection") == false)
    {
        return false;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, -1);
    if (Check(rhiTexture.TrySetData(pixels, sizeof(pixels)) == false,
        "RHI rejects preexisting GL error") == false)
    {
        return false;
    }
    while (glGetError() != GL_NO_ERROR)
    {
    }
    return true;
}

class CommandTestWindow final : public Raven::Window
{
public:
    explicit CommandTestWindow(GLFWwindow* pWindow) : m_pWindow(pWindow)
    {
        glfwGetFramebufferSize(m_pWindow, &m_Width, &m_Height);
    }
    void OnUpdate() override {}
    void PollEvents() override {}
    void Present() override { ++Presents; }
    bool MakeContextCurrent() override
    {
        glfwMakeContextCurrent(m_pWindow);
        return glfwGetCurrentContext() == m_pWindow;
    }
    bool SetFramebufferViewport() override
    {
        glViewport(0, 0, m_Width, m_Height);
        return m_Width > 0 && m_Height > 0;
    }
    bool BindDefaultFramebuffer() override
    {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return true;
    }
    bool ClearDefaultFramebuffer(float red, float green, float blue, float alpha) override
    {
        glClearColor(red, green, blue, alpha);
        glClear(GL_COLOR_BUFFER_BIT);
        return CanClear;
    }
    unsigned int GetWidth() const override { return static_cast<unsigned int>(m_Width); }
    unsigned int GetHeight() const override { return static_cast<unsigned int>(m_Height); }
    Raven::RHIBackend GetBackend() const override { return Raven::RHIBackend::OpenGL; }
    Raven::WindowState GetState() const override { return State; }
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
    void* GetNativeWindow() const override { return m_pWindow; }
    void* GetPlatformWindowHandle() const override { return nullptr; }
    void SetEventCallback(const EventCallbackFn&) override {}
    void SetVSync(bool) override {}
    bool IsVSync() const override { return false; }
    int Presents = 0;
    Raven::WindowState State = Raven::WindowState::Normal;
    bool CanClear = true;

private:
    GLFWwindow* m_pWindow = nullptr;
    int m_Width = 0;
    int m_Height = 0;
};

// 製品のWindowと同じく、開始したFrameをRenderCommandの記録先に設定します。
class OpenGLWindowFrame final
{
public:
    explicit OpenGLWindowFrame(GLFWwindow* pWindow) : m_Window(pWindow), m_Frame(m_Window)
    {
    }
    ~OpenGLWindowFrame()
    {
        if (m_Active == true)
        {
            static_cast<void>(End());
        }
    }
    bool Begin()
    {
        if (m_Frame.BeginFrame() != Raven::RHIFrameResult::Success)
        {
            return false;
        }
        m_pPrevious = Raven::RenderCommand::SetSceneFrame(&m_Frame);
        m_Active = true;
        return true;
    }
    bool End()
    {
        m_Active = false;
        Raven::RenderCommand::SetSceneFrame(m_pPrevious);
        return m_Frame.EndFrame() == Raven::RHIFrameResult::Success &&
            m_Frame.Present() == Raven::RHIFrameResult::Success;
    }

private:
    CommandTestWindow m_Window;
    Raven::OpenGLSceneFrameLifecycle m_Frame;
    Raven::RHISceneFrameLifecycle* m_pPrevious = nullptr;
    bool m_Active = false;
};

bool TestOpenGLIndexedCommands(GLFWwindow* pWindow, Raven::OpenGLRHIDevice& device,
    const Raven::Ref<Raven::RHIGraphicsPipeline>& pipeline)
{
    CommandTestWindow window(pWindow);
    Raven::OpenGLSceneFrameLifecycle frame(window);
    Raven::OpenGLSceneCommandList commands(frame, device);

    // 先頭3 Indexは退化三角形です。赤が読めるのはfirstIndex=3で描いた場合だけです。
    const float vertices[]{
        -1, -1, 0, 1, 1, 1, 0, 0, 0, 0, 0,
         3, -1, 0, 1, 1, 1, 0, 0, 0, 0, 0,
        -1,  3, 0, 1, 1, 1, 0, 0, 0, 0, 0
    };
    const uint32_t indices[]{0, 0, 0, 0, 1, 2};
    Raven::RHIBufferSpecification vertexSpecification{};
    vertexSpecification.Size = sizeof(vertices);
    vertexSpecification.Usage = Raven::RHIBufferUsage::Vertex;
    Raven::RHIBufferSpecification indexSpecification{};
    indexSpecification.Size = sizeof(indices);
    indexSpecification.Usage = Raven::RHIBufferUsage::Index;
    const auto vertex = device.CreateBuffer(vertexSpecification, vertices);
    const auto index = device.CreateBuffer(indexSpecification, indices);
    const float black[]{0, 0, 0, 1};
    Raven::RHIMaterialProperties material;
    material.Tint = {1, 0, 0, 1};
    const std::array<float, 16> identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const uint32_t width = window.GetFramebufferWidth();
    const uint32_t height = window.GetFramebufferHeight();

    const bool oldScissor = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
    GLint previousScissor[4]{};
    glGetIntegerv(GL_SCISSOR_BOX, previousScissor);
    glScissor(2, 3, 4, 5);
    glEnable(GL_SCISSOR_TEST);
    const bool drawn = width >= 8 && height >= 8 && vertex != nullptr && index != nullptr &&
        frame.BeginFrame() == Raven::RHIFrameResult::Success && commands.ClearColor(black) &&
        commands.SetViewport(0, 0, width, height) &&
        commands.SetScissor(-2, 0, width / 2 + 2, height / 2) &&
        commands.BindPipeline(pipeline) && commands.BindMaterial(material) &&
        commands.SetClipTransform(identity) && commands.DrawIndexed(vertex, index, 3, 3) &&
        commands.DisableScissor() &&
        frame.EndFrame() == Raven::RHIFrameResult::Success &&
        frame.Present() == Raven::RHIFrameResult::Success;
    GLint restored[4]{};
    glGetIntegerv(GL_SCISSOR_BOX, restored);
    const bool restoredState = restored[0] == 2 && restored[1] == 3 &&
        restored[2] == 4 && restored[3] == 5 && glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
    glScissor(previousScissor[0], previousScissor[1], previousScissor[2], previousScissor[3]);
    if (oldScissor == false)
    {
        glDisable(GL_SCISSOR_TEST);
    }
    if (Check(drawn && restoredState, "draw Indexed Scene and restore GL clip") == false)
    {
        return false;
    }

    uint8_t upper[4]{};
    uint8_t lower[4]{};
    glReadPixels(static_cast<GLint>(width / 4), static_cast<GLint>(height * 3 / 4),
        1, 1, GL_RGBA, GL_UNSIGNED_BYTE, upper);
    glReadPixels(static_cast<GLint>(width / 4), static_cast<GLint>(height / 4),
        1, 1, GL_RGBA, GL_UNSIGNED_BYTE, lower);
    if (Check(glGetError() == GL_NO_ERROR && upper[0] == 255u && lower[0] == 0u,
        "verify indexed color and top-left clip by readback") == false)
    {
        return false;
    }

    const bool invalidSuppressed = frame.BeginFrame() == Raven::RHIFrameResult::Success &&
        commands.BindPipeline(pipeline) && commands.BindMaterial(material) && commands.SetClipTransform(identity) &&
        commands.DrawIndexed(vertex, index, 0, 0) == false &&
        commands.DrawIndexed(vertex, index, 3, 3) == false &&
        frame.Present() == Raven::RHIFrameResult::FatalError && window.Presents == 1;
    return Check(invalidSuppressed, "zero indices discard frame and suppress later draws");
}

// 画面を縦3列に分け、全Backendで同じ入力と期待色を使うMaterial描画の基準です。
// 左: Unlit Masked(左半分だけ不透明)、中央: Directional Lit、右: 全体が切り抜かれるLit Masked。
constexpr std::array<float, 4> MaterialReferenceClear{0.0f, 0.0f, 1.0f, 1.0f};

bool BuildMaterialReference(Raven::RHIDevice& device, const Raven::RHIShaderBinary& unlitVertex,
    const Raven::RHIShaderBinary& unlitFragment, const Raven::RHIShaderBinary& litVertex,
    const Raven::RHIShaderBinary& litFragment, const Raven::math::Mat4& clipCorrection,
    Raven::RHIMaterialPipelines& pipelines, std::vector<Raven::RHISceneDrawItem>& items)
{
    Raven::PipelineSpecification source;
    source.Cull = Raven::CullMode::None;
    if (Check(Raven::Renderer::CreateRHIMaterialPipelines(device, source, unlitVertex, unlitFragment,
        litVertex, litFragment, pipelines), "create Masked/Directional Lit pipelines") == false)
    {
        return false;
    }

    // Local法線は+Xです。Modelの回転を法線へ適用しないと、光源に正対する色になりません。
    const float vertices[]{
        0, -1, -1, 1, 1, 1, 0, 0, 1, 0, 0,
        0, -1,  1, 1, 1, 1, 1, 0, 1, 0, 0,
        0,  1,  1, 1, 1, 1, 1, 1, 1, 0, 0,
        0,  1, -1, 1, 1, 1, 0, 1, 1, 0, 0
    };
    // Local +Xから見て反時計回りです。
    const uint32_t indices[]{0, 2, 1, 0, 3, 2};
    Raven::RHIBufferSpecification vertexSpecification{};
    vertexSpecification.Size = sizeof(vertices);
    vertexSpecification.Usage = Raven::RHIBufferUsage::Vertex;
    Raven::RHIBufferSpecification indexSpecification{};
    indexSpecification.Size = sizeof(indices);
    indexSpecification.Usage = Raven::RHIBufferUsage::Index;
    Raven::RHITextureSpecification textureSpecification{};
    textureSpecification.Width = 2u;
    textureSpecification.GenerateMips = false;
    const std::uint8_t cutout[]{255, 255, 255, 0, 255, 255, 255, 255};
    const std::uint8_t opaque[]{255, 255, 255, 255, 255, 255, 255, 255};

    Raven::RHISceneMesh mesh;
    mesh.VertexBuffer = device.CreateBuffer(vertexSpecification, vertices);
    mesh.IndexBuffer = device.CreateBuffer(indexSpecification, indices);
    mesh.IndexCount = 6u;
    const auto cutoutTexture = device.CreateTexture(textureSpecification, cutout, sizeof(cutout));
    const auto opaqueTexture = device.CreateTexture(textureSpecification, opaque, sizeof(opaque));
    if (Check(mesh.VertexBuffer != nullptr && mesh.IndexBuffer != nullptr &&
        cutoutTexture != nullptr && opaqueTexture != nullptr, "create Material reference resources") == false)
    {
        return false;
    }

    std::vector<Raven::RHISceneMesh> meshes(3, mesh);
    for (std::size_t column = 0; column < meshes.size(); ++column)
    {
        meshes[column].EntityID = static_cast<uint32_t>(column) + 1u;
        // Local +XをWorld +Z、Local +ZをWorld -Xへ写す回転と、列ごとの縮小・移動です。
        meshes[column].Model = {
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            -1.0f / 3.0f, 0.0f, 0.0f, 0.0f,
            (static_cast<float>(column) * 2.0f - 2.0f) / 3.0f, 0.0f, 0.0f, 1.0f
        };
    }
    meshes[0].Material.SurfaceType = Raven::MaterialSurfaceType::Masked;
    meshes[0].Material.Tint = {0.0f, 1.0f, 0.0f, 1.0f};
    meshes[0].Material.Texture = cutoutTexture;
    auto& lit = meshes[1].Material;
    lit.ShadingModel = Raven::MaterialShadingModel::DirectionalLit;
    lit.Tint = {1.0f, 0.5f, 0.0f, 1.0f};
    lit.Texture = opaqueTexture;
    // World Normal(+Z)と60度をなす光源です。色は 0.2 + 0.8 * cos(60度) = 0.6倍になります。
    lit.Light.Direction = {std::sqrt(3.0f), 0.0f, -1.0f};
    lit.Light.Color = {1.0f, 1.0f, 1.0f};
    lit.Light.Intensity = 0.8f;
    lit.Light.AmbientIntensity = 0.2f;
    meshes[2].Material = lit;
    meshes[2].Material.SurfaceType = Raven::MaterialSurfaceType::Masked;
    meshes[2].Material.Tint[3] = 0.4f;

    const auto identity = Raven::math::Mat4::Identity();
    items = Raven::RHISceneDrawItemBuilder::Build(identity, identity, meshes, clipCorrection);
    for (auto& item : items)
    {
        item.Pipeline = pipelines.Resolve(item.Material);
    }
    return true;
}

// pixelsはRGBA8です。行の上下に依存しない高さ中央だけを比較します。
bool CheckMaterialReference(const std::uint8_t* pPixels, uint32_t width, uint32_t height)
{
    struct Expected
    {
        float X;
        std::array<int, 3> Color;
        const char* Label;
    };
    const std::array<Expected, 4> samples{{
        {1.0f / 12.0f, {0, 255, 0}, "Unlit Masked keeps opaque texels"},
        {3.0f / 12.0f, {0, 0, 255}, "Unlit Masked discards transparent texels"},
        {6.0f / 12.0f, {153, 77, 0}, "Directional Lit applies the world normal"},
        {10.0f / 12.0f, {0, 0, 255}, "Lit Masked discards alpha below cutoff"}
    }};
    for (const auto& sample : samples)
    {
        const auto x = static_cast<uint32_t>(sample.X * static_cast<float>(width));
        const auto* pPixel = pPixels + (static_cast<std::size_t>(height / 2u) * width + x) * 4u;
        for (std::size_t channel = 0; channel < sample.Color.size(); ++channel)
        {
            if (std::abs(static_cast<int>(pPixel[channel]) - sample.Color[channel]) > 2)
            {
                std::cerr << "[FAIL] " << sample.Label << " RGB=" << static_cast<int>(pPixel[0]) << ','
                    << static_cast<int>(pPixel[1]) << ',' << static_cast<int>(pPixel[2]) << '\n';
                return false;
            }
        }
        std::cout << "[PASS] " << sample.Label << '\n';
    }
    return true;
}

bool TestOpenGLMaterials(GLFWwindow* pWindow, Raven::OpenGLRHIDevice& device,
    const Raven::RHIShaderBinary& unlitVertex, const Raven::RHIShaderBinary& unlitFragment)
{
    Raven::RHIShaderAssetManager assets;
    const auto vertex = assets.Load("Raven/Assets/Shaders/Vertex/lit.vert", Raven::RHIBackend::OpenGL);
    const auto fragment = assets.Load("Raven/Assets/Shaders/Fragment/lit.frag", Raven::RHIBackend::OpenGL);
    if (Check(vertex != nullptr && fragment != nullptr, "load built-in Directional Lit GLSL") == false)
    {
        return false;
    }
    Raven::RHIMaterialPipelines pipelines;
    std::vector<Raven::RHISceneDrawItem> items;
    if (BuildMaterialReference(device, unlitVertex, unlitFragment, vertex->GetBinary(), fragment->GetBinary(),
        Raven::math::Mat4::Identity(), pipelines, items) == false)
    {
        return false;
    }

    CommandTestWindow window(pWindow);
    Raven::OpenGLSceneFrameLifecycle frame(window);
    Raven::OpenGLSceneCommandList commands(frame, device);
    const uint32_t width = window.GetFramebufferWidth();
    const uint32_t height = window.GetFramebufferHeight();
    // 共通のClearColorはDepthを消去しないため、直前のPipelineの状態に依存せず初期化します。
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
    if (Check(frame.BeginFrame() == Raven::RHIFrameResult::Success &&
        commands.ClearColor(MaterialReferenceClear.data()) &&
        Raven::RHISceneMeshRenderer::Draw(commands, pipelines.LitOpaque, pipelines.LitTransparent, items) &&
        frame.EndFrame() == Raven::RHIFrameResult::Success &&
        frame.Present() == Raven::RHIFrameResult::Success, "draw OpenGL Material reference") == false)
    {
        return false;
    }
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4u);
    glReadPixels(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height),
        GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    if (Check(glGetError() == GL_NO_ERROR, "read OpenGL Material reference") == false ||
        CheckMaterialReference(pixels.data(), width, height) == false)
    {
        return false;
    }

    // Lit用Programへ種別の異なるMaterialを渡した場合は、Frameを破棄して表示しません。
    Raven::RHIMaterialProperties unlit;
    return Check(frame.BeginFrame() == Raven::RHIFrameResult::Success &&
        commands.BindPipeline(pipelines.LitOpaque) && commands.BindMaterial(unlit) == false &&
        frame.Present() == Raven::RHIFrameResult::FatalError, "reject mismatched Material and program");
}

// 共通off-screen Targetへの描画、左上原点の座標、Picking、失敗時の復元を実際の画素で確認します。
class OpenGLOffscreenFixture final
{
public:
    static constexpr std::uint32_t Width = 24u;
    static constexpr std::uint32_t Height = 16u;

    bool Init(Raven::OpenGLRHIDevice& device, const Raven::Ref<Raven::RHIGraphicsPipeline>& colorPipeline)
    {
        ColorPipeline = colorPipeline;
        Raven::RHIShaderAssetManager assets;
        const auto vertex = assets.Load(
            "Raven/Assets/Shaders/Vertex/test.vert", Raven::RHIBackend::OpenGL);
        const auto fragment = assets.Load(
            "Raven/Assets/Shaders/Fragment/EntityPicking.frag", Raven::RHIBackend::OpenGL);
        if (Check(vertex != nullptr && fragment != nullptr && Raven::Renderer::CreateRHIEntityPickingPipeline(
            device, {}, vertex->GetBinary(), fragment->GetBinary(), PickingPipeline),
            "create OpenGL picking pipeline outside a pass") == false)
        {
            return false;
        }

        const float vertices[]{
            -1, -1, 0, 1, 1, 1, 0, 0, 0, 0, 0,
             3, -1, 0, 1, 1, 1, 0, 0, 0, 0, 0,
            -1,  3, 0, 1, 1, 1, 0, 0, 0, 0, 0
        };
        const uint32_t indices[]{0, 1, 2};
        Raven::RHIBufferSpecification vertexSpecification{};
        vertexSpecification.Size = sizeof(vertices);
        vertexSpecification.Usage = Raven::RHIBufferUsage::Vertex;
        Raven::RHIBufferSpecification indexSpecification{};
        indexSpecification.Size = sizeof(indices);
        indexSpecification.Usage = Raven::RHIBufferUsage::Index;
        Vertices = device.CreateBuffer(vertexSpecification, vertices);
        Indices = device.CreateBuffer(indexSpecification, indices);

        Specification.Width = Width;
        Specification.Height = Height;
        Specification.EnableEntityPicking = true;
        Specification.ClearColor = {0.0f, 0.0f, 1.0f, 1.0f};
        Target = device.CreateOffscreenRenderTarget(Specification);
        return Check(Vertices != nullptr && Indices != nullptr && Target != nullptr &&
            Target->GetColorOrigin() == Raven::RHIRenderTargetOrigin::BottomLeft &&
            Target->SupportsEntityPicking(), "create OpenGL offscreen target");
    }

    // 画像の上側4分の1だけを赤で塗ります。上下を取り違えると別の行が赤になります。
    bool DrawColor(Raven::RHISceneCommandList& commands)
    {
        Raven::RHIMaterialProperties material;
        material.Tint = {1.0f, 0.0f, 0.0f, 1.0f};
        return commands.SetScissor(0, 0, Width, Height / 4u) &&
            commands.BindPipeline(ColorPipeline) && commands.BindMaterial(material) &&
            commands.SetClipTransform(Identity) && commands.DrawIndexed(Vertices, Indices, 3u);
    }

    // Entity IDは左上の1/4だけに書き込みます。
    bool DrawEntity(Raven::RHISceneCommandList& commands, std::int32_t entityID)
    {
        return commands.SetViewport(0, 0, Width / 2u, Height / 2u) &&
            commands.BindPipeline(PickingPipeline) && commands.SetClipTransform(Identity) &&
            commands.SetEntityID(entityID) && commands.DrawIndexed(Vertices, Indices, 3u);
    }

    bool PickAt(Raven::OpenGLSceneFrameLifecycle& frame, Raven::RHISceneCommandList& commands,
        std::uint32_t x, std::uint32_t y, std::int32_t entityID, std::int32_t expected)
    {
        std::uint64_t sequence = 0u;
        std::uint64_t completed = 0u;
        std::int32_t result = 0;
        Raven::RHIEntityPickingRequest request{};
        return Target->RequestEntityPicking(x, y, sequence) &&
            Target->TakePendingEntityPickingRequest(request) &&
            frame.BeginFrame() == Raven::RHIFrameResult::Success &&
            commands.BeginOffscreenRenderTarget(Target, Specification.ClearColor.data()) &&
            commands.BeginEntityPickingPass(Target, request) && DrawEntity(commands, entityID) &&
            commands.EndEntityPickingPass(Target, request) &&
            commands.EndOffscreenRenderTarget(Target) &&
            frame.EndFrame() == Raven::RHIFrameResult::Success &&
            frame.Present() == Raven::RHIFrameResult::Success &&
            Target->ConsumeEntityPickingResult(completed, result) &&
            completed == sequence && result == expected;
    }

    // imageYは左上原点です。
    static bool CheckTexel(const Raven::Ref<Raven::RHITexture>& texture,
        std::uint32_t x, std::uint32_t imageY, const std::array<std::uint8_t, 3>& expected)
    {
        const auto native = std::dynamic_pointer_cast<Raven::OpenGLRHITexture>(texture);
        if (native == nullptr || native->GetRendererID() == 0u)
        {
            return false;
        }
        const auto& specification = native->GetSpecification();
        std::vector<std::uint8_t> pixels(
            static_cast<std::size_t>(specification.Width) * specification.Height * 4u);
        glBindTexture(GL_TEXTURE_2D, native->GetRendererID());
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        const std::size_t row = specification.Height - 1u - imageY;
        const auto* pPixel = pixels.data() + (row * specification.Width + x) * 4u;
        return glGetError() == GL_NO_ERROR && std::equal(expected.begin(), expected.end(), pPixel);
    }

    static constexpr std::array<float, 16> Identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    Raven::RHIOffscreenRenderTargetSpecification Specification{};
    Raven::Ref<Raven::RHIOffscreenRenderTarget> Target;
    Raven::Ref<Raven::RHIGraphicsPipeline> ColorPipeline;
    Raven::Ref<Raven::RHIGraphicsPipeline> PickingPipeline;
    Raven::Ref<Raven::RHIBuffer> Vertices;
    Raven::Ref<Raven::RHIBuffer> Indices;
};

// 直前に緑で塗ったWindowが、off-screen処理の後も変わっていないことを確認します。
bool IsDefaultFramebufferGreen()
{
    GLint framebuffer = -1;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    std::uint8_t pixel[4]{};
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    return framebuffer == 0 && glGetError() == GL_NO_ERROR &&
        pixel[0] == 0u && pixel[1] == 255u && pixel[2] == 0u;
}

bool TestOpenGLOffscreenFailures(Raven::OpenGLSceneFrameLifecycle& frame,
    Raven::OpenGLSceneCommandList& commands, OpenGLOffscreenFixture& fixture)
{
    using RHIFrameResult = Raven::RHIFrameResult;
    const float* pClear = fixture.Specification.ClearColor.data();
    const auto begin = [&]()
    {
        return frame.BeginFrame() == RHIFrameResult::Success &&
            commands.BeginOffscreenRenderTarget(fixture.Target, pClear);
    };
    const auto discarded = [&]()
    {
        return frame.EndFrame() == RHIFrameResult::FatalError &&
            frame.Present() == RHIFrameResult::FatalError && IsDefaultFramebufferGreen();
    };

    if (Check(begin() && commands.BeginOffscreenRenderTarget(fixture.Target, pClear) == false &&
            fixture.DrawColor(commands) == false && discarded(),
            "reject nested offscreen pass without drawing to the window") == false ||
        Check(frame.BeginFrame() == RHIFrameResult::Success &&
            commands.EndOffscreenRenderTarget(fixture.Target) == false && discarded(),
            "reject offscreen end without begin") == false ||
        Check(frame.BeginFrame() == RHIFrameResult::Success &&
            commands.BeginOffscreenRenderTarget(nullptr, pClear) == false && discarded(),
            "reject missing offscreen target") == false ||
        Check(begin() && discarded(), "discard frame with an open offscreen pass") == false ||
        Check(begin() && commands.BindPipeline(fixture.PickingPipeline) == false && discarded(),
            "reject integer pipeline in the color pass") == false)
    {
        return false;
    }

    Raven::RHIMaterialProperties feedback;
    feedback.Texture = fixture.Target->GetColorAttachment();
    if (Check(begin() && commands.BindPipeline(fixture.ColorPipeline) &&
        commands.BindMaterial(feedback) == false && discarded(),
        "reject sampling the active color attachment") == false)
    {
        return false;
    }

    std::uint64_t sequence = 0u;
    Raven::RHIEntityPickingRequest request{};
    return Check(fixture.Target->RequestEntityPicking(0u, 0u, sequence) &&
            fixture.Target->TakePendingEntityPickingRequest(request) && begin() &&
            commands.BeginEntityPickingPass(fixture.Target, request) &&
            commands.BindPipeline(fixture.ColorPipeline) == false && discarded(),
            "reject color pipeline in the integer pass") &&
        Check(fixture.PickAt(frame, commands, 0u, 0u, 5, 5) && IsDefaultFramebufferGreen(),
            "recover after discarded offscreen frames");
}

// RenderCommandがViewの描画先を開く処理でも、Windowの状態を戻すことを確認します。
bool TestOpenGLViewTargetSwitch(OpenGLOffscreenFixture& fixture)
{
    Raven::OpenGLRHICommandList commands;
    const float* pClear = fixture.Specification.ClearColor.data();
    commands.SetViewport(1, 2, 30u, 20u);
    glScissor(3, 4, 5, 6);
    glEnable(GL_SCISSOR_TEST);
    glDepthMask(GL_FALSE);
    const bool passed = commands.BeginOffscreenRenderTarget(fixture.Target, pClear) &&
        commands.BeginOffscreenRenderTarget(fixture.Target, pClear) == false &&
        commands.EndOffscreenRenderTarget(fixture.Target) &&
        commands.EndOffscreenRenderTarget(fixture.Target) == false;
    const auto viewport = commands.GetViewport();
    const auto scissor = commands.GetScissor();
    GLboolean depthWrite = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    const bool restored = viewport.X == 1 && viewport.Y == 2 &&
        viewport.Width == 30u && viewport.Height == 20u && scissor.Enabled == true &&
        scissor.X == 3 && scissor.Y == 4 && scissor.Width == 5u && scissor.Height == 6u &&
        depthWrite == GL_FALSE;
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    return Check(passed && restored && IsDefaultFramebufferGreen(),
        "view target switch restores window state");
}

bool TestOpenGLOffscreenTargets(GLFWwindow* pWindow, Raven::OpenGLRHIDevice& device,
    const Raven::Ref<Raven::RHIGraphicsPipeline>& pipeline)
{
    OpenGLOffscreenFixture fixture;
    if (fixture.Init(device, pipeline) == false)
    {
        return false;
    }
    CommandTestWindow window(pWindow);
    Raven::OpenGLSceneFrameLifecycle frame(window);
    Raven::OpenGLSceneCommandList commands(frame, device);
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // 前のTargetのColorは、Target交換後も参照が残る間は内容を維持します。
    const auto color = fixture.Target->GetColorAttachment();
    if (Check(frame.BeginFrame() == Raven::RHIFrameResult::Success &&
            commands.BeginOffscreenRenderTarget(
                fixture.Target, fixture.Specification.ClearColor.data()) &&
            fixture.DrawColor(commands) && commands.EndOffscreenRenderTarget(fixture.Target) &&
            frame.EndFrame() == Raven::RHIFrameResult::Success &&
            frame.Present() == Raven::RHIFrameResult::Success, "draw OpenGL offscreen target") == false ||
        Check(OpenGLOffscreenFixture::CheckTexel(color, 1u, 0u, {255u, 0u, 0u}) &&
            OpenGLOffscreenFixture::CheckTexel(color, 1u, 3u, {255u, 0u, 0u}) &&
            OpenGLOffscreenFixture::CheckTexel(color, 1u, 4u, {0u, 0u, 255u}) &&
            OpenGLOffscreenFixture::CheckTexel(color, 1u, 15u, {0u, 0u, 255u}),
            "offscreen color uses top-left coordinates") == false ||
        Check(IsDefaultFramebufferGreen(), "offscreen drawing keeps the window unchanged") == false)
    {
        return false;
    }

    if (Check(fixture.PickAt(frame, commands, 0u, 0u, 7, 7) &&
            fixture.PickAt(frame, commands, 11u, 7u, 2147483647, 2147483647),
            "pick Entity ID by top-left pixel") == false ||
        Check(fixture.PickAt(frame, commands, 0u, 8u, 7, -1) &&
            fixture.PickAt(frame, commands, 12u, 0u, 7, -1), "empty picking result is -1") == false ||
        TestOpenGLOffscreenFailures(frame, commands, fixture) == false ||
        TestOpenGLViewTargetSwitch(fixture) == false)
    {
        return false;
    }

    auto invalid = fixture.Specification;
    invalid.SampleCount = 4u;
    const bool rejectsSamples = device.CreateOffscreenRenderTarget(invalid) == nullptr;
    invalid = fixture.Specification;
    invalid.Width = 0u;
    const bool rejectsZero = device.CreateOffscreenRenderTarget(invalid) == nullptr;
    GLint maximumSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximumSize);
    invalid.Width = static_cast<std::uint32_t>(maximumSize) + 1u;
    const bool rejectsOversize = device.CreateOffscreenRenderTarget(invalid) == nullptr;
    if (Check(rejectsSamples && rejectsZero && rejectsOversize && fixture.Target->IsValid() &&
        IsDefaultFramebufferGreen(), "failed target creation keeps the current target") == false)
    {
        return false;
    }

    auto resized = fixture.Specification;
    resized.Width = 40u;
    resized.EnableEntityPicking = false;
    const auto replacement = device.CreateOffscreenRenderTarget(resized);
    if (Check(frame.BeginFrame() == Raven::RHIFrameResult::Success &&
        commands.BeginOffscreenRenderTarget(fixture.Target, fixture.Specification.ClearColor.data()) &&
        fixture.DrawColor(commands) && commands.EndOffscreenRenderTarget(fixture.Target) &&
        frame.EndFrame() == Raven::RHIFrameResult::Success &&
        frame.Present() == Raven::RHIFrameResult::Success, "redraw before target replacement") == false)
    {
        return false;
    }
    fixture.Target = replacement;
    return Check(replacement != nullptr && replacement->SupportsEntityPicking() == false &&
        replacement->GetColorAttachment()->GetSpecification().Width == 40u &&
        OpenGLOffscreenFixture::CheckTexel(color, 1u, 0u, {255u, 0u, 0u}),
        "replaced target keeps the referenced color texture alive");
}

// OpenGLの通常Sceneを共通Draw Itemで描いた結果を、合成後の色の計算値と比較します。
class OpenGLSceneFixture final
{
public:
    // Camera前方(-Z)ほど深度が大きくなる正射影です。Viewは単位行列です。
    struct FrontCamera final : Raven::Camera
    {
        const Raven::math::Mat4& GetViewMatrix() const override { return View; }
        const Raven::math::Mat4& GetProjectionMatrix() const override { return Projection; }
        Raven::math::Mat4 View = Raven::math::Mat4::Identity();
        Raven::math::Mat4 Projection = Raven::math::Mat4::Scaling({ 1.0f, 1.0f, -1.0f });
    };

    static constexpr std::uint32_t DrawCount = 7u;

    bool Init()
    {
        const Raven::math::Vec3 white{ 1.0f, 1.0f, 1.0f };
        const Raven::math::Vec3 normal{ 0.0f, 0.0f, 1.0f };
        std::vector<Raven::MeshVertex> vertices{
            { { -1.0f, -1.0f, 0.0f }, white, { 0.0f, 1.0f }, normal },
            { { 1.0f, -1.0f, 0.0f }, white, { 1.0f, 1.0f }, normal },
            { { 1.0f, 1.0f, 0.0f }, white, { 1.0f, 0.0f }, normal },
            { { -1.0f, 1.0f, 0.0f }, white, { 0.0f, 0.0f }, normal }
        };
        Quad = Raven::CreateRef<Raven::Mesh>(Raven::CreateRef<Raven::MeshGeometry>(
            std::move(vertices), std::vector<std::uint32_t>{ 0u, 1u, 2u, 0u, 2u, 3u }));

        Raven::PipelineSpecification source;
        source.Cull = Raven::CullMode::Back;
        Floor = CreateMaterial(source, { 1.0f, 0.0f, 0.0f, 1.0f });
        source.DepthCompare = Raven::DepthCompareOperator::LessEqual;
        source.DepthWrite = false;
        Shadow = CreateMaterial(source, { 0.0f, 1.0f, 0.0f, 1.0f });
        source = {};
        source.Cull = Raven::CullMode::Front;
        Culled = CreateMaterial(source, { 1.0f, 1.0f, 1.0f, 1.0f });
        source.Cull = Raven::CullMode::None;
        NearBlue = CreateMaterial(source, { 0.0f, 0.0f, 1.0f, 0.5f });
        MiddleYellow = CreateMaterial(source, { 1.0f, 1.0f, 0.0f, 0.5f });
        FarWhite = CreateMaterial(source, { 1.0f, 1.0f, 1.0f, 0.5f });
        Lit = Raven::LitMaterialFactory::CreateDirectionalLit({});
        if (Floor == nullptr || Shadow == nullptr || Culled == nullptr || NearBlue == nullptr ||
            MiddleYellow == nullptr || FarWhite == nullptr || Lit == nullptr)
        {
            return Check(false, "create scene Materials");
        }
        for (const auto& material : { NearBlue, MiddleYellow, FarWhite })
        {
            material->SetSurfaceType(Raven::MaterialSurfaceType::Transparent);
        }
        return true;
    }

    void Draw() const
    {
        using Mat4 = Raven::math::Mat4;
        Raven::Renderer::BeginScene(Camera);
        Raven::Renderer::Draw(Quad, Floor, Mat4::Translation({ 0.0f, 0.0f, -0.9f }), 1u);
        // 同じ深度に重ねるため、MaterialのLessEqualを使わない場合は表示されません。
        Raven::Renderer::Draw(Quad, Shadow,
            Mat4::Translation({ -0.5f, 0.0f, -0.9f }) * Mat4::Scaling({ 0.5f, 1.0f, 1.0f }), 2u);
        // 表面を除去するMaterialです。Cullを無視すると画面全体が白になります。
        Raven::Renderer::Draw(Quad, Culled, Mat4::Translation({ 0.0f, 0.0f, -0.1f }), 3u);
        Raven::Renderer::Draw(Quad, Lit,
            Mat4::Translation({ 0.75f, -0.75f, -0.3f }) * Mat4::Scaling({ 0.25f, 0.25f, 1.0f }), 4u);
        // 近い順に登録します。描画は遠い順です。
        const Mat4 upperHalf = Mat4::Scaling({ 1.0f, 0.5f, 1.0f });
        Raven::Renderer::Draw(Quad, NearBlue, Mat4::Translation({ 0.0f, 0.5f, -0.2f }) * upperHalf, 5u);
        Raven::Renderer::Draw(Quad, MiddleYellow, Mat4::Translation({ 0.0f, 0.5f, -0.4f }) * upperHalf, 6u);
        Raven::Renderer::Draw(Quad, FarWhite, Mat4::Translation({ 0.0f, 0.5f, -0.6f }) * upperHalf, 7u);
        Raven::Renderer::EndScene();
    }

    static std::vector<std::uint8_t> ReadPixels(std::uint32_t width, std::uint32_t height)
    {
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4u);
        glReadPixels(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height),
            GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        return pixels;
    }

    // xとyは左下原点の比率です。
    static bool Matches(const std::vector<std::uint8_t>& pixels, std::uint32_t width, std::uint32_t height,
        float x, float y, const std::array<int, 3>& expected)
    {
        const auto column = static_cast<std::size_t>(x * static_cast<float>(width));
        const auto row = static_cast<std::size_t>(y * static_cast<float>(height));
        const auto* pPixel = pixels.data() + (row * width + column) * 4u;
        for (std::size_t channel = 0; channel < expected.size(); ++channel)
        {
            if (std::abs(static_cast<int>(pPixel[channel]) - expected[channel]) > 2)
            {
                std::cerr << "[FAIL] scene pixel RGB=" << static_cast<int>(pPixel[0]) << ','
                    << static_cast<int>(pPixel[1]) << ',' << static_cast<int>(pPixel[2]) << '\n';
                return false;
            }
        }
        return true;
    }

    static bool MatchesScene(const std::vector<std::uint8_t>& pixels, std::uint32_t width, std::uint32_t height)
    {
        return Matches(pixels, width, height, 0.25f, 0.25f, { 0, 255, 0 }) &&
            Matches(pixels, width, height, 0.625f, 0.25f, { 255, 0, 0 }) &&
            Matches(pixels, width, height, 0.75f, 0.75f, { 128, 96, 159 });
    }

    FrontCamera Camera;
    Raven::Ref<Raven::Mesh> Quad;
    Raven::Ref<Raven::Material> Floor;
    Raven::Ref<Raven::Material> Shadow;
    Raven::Ref<Raven::Material> Culled;
    Raven::Ref<Raven::Material> Lit;
    Raven::Ref<Raven::Material> NearBlue;
    Raven::Ref<Raven::Material> MiddleYellow;
    Raven::Ref<Raven::Material> FarWhite;

private:
    static Raven::Ref<Raven::Material> CreateMaterial(
        const Raven::PipelineSpecification& source, const std::array<float, 4>& color)
    {
        const auto pipeline = Raven::Renderer::CreateUnlitScenePipeline(source);
        if (pipeline == nullptr)
        {
            return nullptr;
        }
        auto material = Raven::CreateRef<Raven::Material>(pipeline);
        material->SetBaseColor(color);
        return material;
    }
};

Raven::Ref<Raven::Material> CreateTexturedLit(const Raven::Ref<Raven::RHITexture>& texture)
{
    auto material = Raven::LitMaterialFactory::CreateDirectionalLit({});
    const auto baseColor = Raven::Texture::FromRHITexture(texture);
    if (material == nullptr || baseColor == nullptr ||
        material->SetTexture("u_BaseColorTexture", baseColor, 0) == false)
    {
        return nullptr;
    }
    return material;
}

// Editor Viewの選択OutlineとPickingを、通常描画と同じDraw Itemから描くことを確認します。
bool TestOpenGLEditorView(CommandTestWindow& window, Raven::OpenGLSceneFrameLifecycle& frame,
    const OpenGLSceneFixture& fixture)
{
    using Mat4 = Raven::math::Mat4;
    Raven::RHIOffscreenRenderTargetSpecification specification{};
    specification.Width = 200u;
    specification.Height = 200u;
    specification.EnableEntityPicking = true;
    const auto target = Raven::RenderCommand::GetDevice()->CreateOffscreenRenderTarget(specification);
    if (Check(target != nullptr, "create the editor view target") == false)
    {
        return false;
    }
    std::vector<std::uint8_t> pixels;
    std::uint64_t sequence = 0u;
    // Outlineは拡大した物体の裏面で描くため、厚みのある1辺100画素の立方体を使います。
    const auto cube = Raven::PrimitiveMeshFactory::CreateCube();
    auto material = fixture.Floor;
    const auto drawView = [&](std::uint32_t selectedEntityID, bool pick, std::uint32_t x, std::uint32_t y)
    {
        if (pick == true && target->RequestEntityPicking(x, y, sequence) == false)
        {
            return false;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        Raven::Renderer::BeginFrame();
        if (frame.BeginFrame() != Raven::RHIFrameResult::Success)
        {
            return false;
        }
        bool drawn = Raven::Renderer::BeginImmediateSceneView(target) &&
            Raven::Renderer::BeginImmediateSceneView(target) == false;
        Raven::Renderer::BeginScene(fixture.Camera);
        Raven::Renderer::Draw(cube, material,
            Mat4::Translation({ 0.0f, 0.0f, -0.5f }) * Mat4::Scaling({ 1.0f, 1.0f, 0.5f }), 9u);
        Raven::Renderer::EndScene();
        drawn = Raven::Renderer::EndImmediateSceneView(target, selectedEntityID) && drawn;
        const auto native = std::dynamic_pointer_cast<Raven::OpenGLRHITexture>(target->GetColorAttachment());
        pixels.resize(static_cast<std::size_t>(specification.Width) * specification.Height * 4u);
        glBindTexture(GL_TEXTURE_2D, native->GetRendererID());
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        const bool restored = Raven::RenderCommand::IsOffscreenRenderTargetActive() == false &&
            IsDefaultFramebufferGreen();
        const bool ended = frame.EndFrame() == Raven::RHIFrameResult::Success;
        return frame.Present() == Raven::RHIFrameResult::Success && ended && drawn && restored;
    };
    const auto matches = [&](float x, float y, const std::array<int, 3>& color)
    {
        return OpenGLSceneFixture::Matches(pixels, specification.Width, specification.Height, x, y, color);
    };
    const auto picked = [&](std::int32_t expected)
    {
        std::uint64_t completed = 0u;
        std::int32_t entityID = 0;
        return target->ConsumeEntityPickingResult(completed, entityID) &&
            completed == sequence && entityID == expected;
    };

    // 立方体の左端は50画素目です。Outlineは1.035倍で48.25画素目から始まるため、49画素目だけを調べます。
    const float outlineX = 49.5f / 200.0f;
    // 立方体の頂点色0.85とMaterialの赤を掛けた色です。
    const std::array<int, 3> surface{ 217, 0, 0 };
    const std::array<int, 3> clear{
        static_cast<int>(specification.ClearColor[0] * 255.0f + 0.5f),
        static_cast<int>(specification.ClearColor[1] * 255.0f + 0.5f),
        static_cast<int>(specification.ClearColor[2] * 255.0f + 0.5f) };
    bool passed = Check(drawView(0u, false, 0u, 0u) && matches(0.5f, 0.5f, surface) &&
            matches(outlineX, 0.5f, clear) &&
            Raven::Renderer::GetStatistics().Offscreen.DrawCalls == 1u, "draw an unselected view") &&
        Check(drawView(9u, false, 0u, 0u) && matches(0.5f, 0.5f, surface) &&
            matches(outlineX, 0.5f, { 255, 140, 13 }) && matches(0.1f, 0.5f, clear) &&
            Raven::Renderer::GetStatistics().Offscreen.DrawCalls == 2u,
            "outline the selected Entity behind its surface") &&
        Check(drawView(0u, true, 100u, 100u) && picked(9), "pick the drawn Entity") &&
        Check(drawView(9u, true, 5u, 5u) && picked(-1), "pick the empty area of a selected view");

    // 全体が切り抜かれるMaskedの物体は、Outlineも描かず、選択もできません。
    material = Raven::CreateRef<Raven::Material>(fixture.Floor->GetPipeline());
    material->SetBaseColor({ 1.0f, 0.0f, 0.0f, 0.4f });
    material->SetSurfaceType(Raven::MaterialSurfaceType::Masked);
    passed = passed && Check(drawView(9u, true, 100u, 100u) && picked(-1) &&
        matches(0.5f, 0.5f, clear) && matches(outlineX, 0.5f, clear),
        "skip the outline and picking of cut-out texels");
    material = fixture.Floor;

    // 途中で中断したViewも、描画先をWindowへ戻し、次のFrameから描けます。
    const int presents = window.Presents;
    const bool cancelled = frame.BeginFrame() == Raven::RHIFrameResult::Success &&
        Raven::Renderer::BeginImmediateSceneView(target);
    Raven::Renderer::CancelImmediateSceneView(target);
    const bool returned = Raven::RenderCommand::IsOffscreenRenderTargetActive() == false &&
        Raven::Renderer::EndImmediateSceneView(target, 0u) == false;
    const bool ended = frame.EndFrame() == Raven::RHIFrameResult::Success &&
        frame.Present() == Raven::RHIFrameResult::Success;
    return passed && Check(cancelled && returned && ended && window.Presents == presents + 1 &&
        drawView(0u, false, 0u, 0u), "cancel the view and recover");
}

bool TestOpenGLCommonScene(GLFWwindow* pWindow)
{
    // 共通経路はContextの寿命を追跡できる場合だけ使うため、製品のWindowと同じく登録します。
    Raven::OpenGLContext context(pWindow);
    context.Init();
    OpenGLSceneFixture fixture;
    CommandTestWindow window(pWindow);
    Raven::OpenGLSceneFrameLifecycle frame(window);
    if (fixture.Init() == false)
    {
        return false;
    }
    const std::uint32_t width = window.GetWidth();
    const std::uint32_t height = window.GetHeight();
    const auto drawToWindow = [&]()
    {
        Raven::Renderer::BeginFrame();
        const bool began = frame.BeginFrame() == Raven::RHIFrameResult::Success;
        Raven::Renderer::ClearSceneTarget(0.0f, 0.0f, 0.0f, 1.0f);
        fixture.Draw();
        return began && frame.EndFrame() == Raven::RHIFrameResult::Success &&
            frame.Present() == Raven::RHIFrameResult::Success;
    };
    const auto countsMain = []()
    {
        const auto& statistics = Raven::Renderer::GetStatistics();
        return statistics.DrawCalls == OpenGLSceneFixture::DrawCount &&
            statistics.Main.DrawCalls == OpenGLSceneFixture::DrawCount &&
            statistics.TriangleCount == OpenGLSceneFixture::DrawCount * 2u && statistics.Offscreen.DrawCalls == 0u;
    };

    Raven::Renderer::SetSceneFrame(&frame);
    const bool drawn = drawToWindow() && countsMain();
    bool passed = Check(drawn && glGetError() == GL_NO_ERROR && OpenGLSceneFixture::MatchesScene(
        OpenGLSceneFixture::ReadPixels(width, height), width, height), "draw the common scene");

    // 白Textureを設定したMaterialは、Textureなしと同じ色で描けます。
    Raven::RHITextureSpecification sampledSpecification{};
    sampledSpecification.GenerateMips = false;
    const std::uint8_t opaqueWhite[]{ 255u, 255u, 255u, 255u };
    const auto untexturedLit = fixture.Lit;
    fixture.Lit = CreateTexturedLit(Raven::RenderCommand::GetDevice()->CreateTexture(
        sampledSpecification, opaqueWhite, sizeof(opaqueWhite)));
    const bool textured = fixture.Lit != nullptr && drawToWindow() && countsMain() &&
        OpenGLSceneFixture::MatchesScene(OpenGLSceneFixture::ReadPixels(width, height), width, height);
    fixture.Lit = untexturedLit;
    passed = passed && Check(textured, "draw a textured material in the common scene");

    // Editor Viewと同じく、RenderCommandが開いたoff-screen Passの中でもSceneを描きます。
    Raven::RHIOffscreenRenderTargetSpecification specification{};
    specification.Width = 40u;
    specification.Height = 32u;
    const auto target = Raven::RenderCommand::GetDevice()->CreateOffscreenRenderTarget(specification);
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    Raven::Renderer::BeginFrame();
    std::vector<std::uint8_t> offscreen;
    bool offscreenDrawn = target != nullptr && frame.BeginFrame() == Raven::RHIFrameResult::Success &&
        Raven::RenderCommand::BeginOffscreenRenderTarget(target, specification.ClearColor.data());
    if (offscreenDrawn == true)
    {
        fixture.Draw();
        const bool stillOpen = Raven::RenderCommand::IsOffscreenRenderTargetActive();
        offscreen = OpenGLSceneFixture::ReadPixels(specification.Width, specification.Height);
        offscreenDrawn = Raven::RenderCommand::EndOffscreenRenderTarget(target) && stillOpen &&
            frame.EndFrame() == Raven::RHIFrameResult::Success &&
            frame.Present() == Raven::RHIFrameResult::Success;
    }
    const auto& statistics = Raven::Renderer::GetStatistics();
    passed = passed && Check(offscreenDrawn && IsDefaultFramebufferGreen() &&
            OpenGLSceneFixture::MatchesScene(offscreen, specification.Width, specification.Height),
            "draw the common scene to an offscreen view") &&
        Check(statistics.Offscreen.DrawCalls == OpenGLSceneFixture::DrawCount && statistics.Main.DrawCalls == 0u,
            "count offscreen draws separately");

    // 準備に失敗したSceneは一部だけを描かず、Frameを表示しません。次のFrameは通常どおり描けます。
    const int presents = window.Presents;
    const auto foreignDevice = Raven::CreateRHILifetimeToken();
    Raven::RHITextureSpecification textureSpecification{};
    textureSpecification.GenerateMips = false;
    const std::uint8_t white[]{ 255u, 255u, 255u, 255u };
    // Device経由の生成は現在のContextを所有者にするため、直接生成して別Deviceの寿命を設定します。
    const auto foreign = Raven::CreateRef<Raven::OpenGLRHITexture>(textureSpecification, white, sizeof(white));
    if (Check(foreign != nullptr, "create texture for scene failure") == false)
    {
        return false;
    }
    // Materialへ設定した後に、所有Deviceが変わった状態を再現します。
    fixture.Lit = CreateTexturedLit(foreign);
    foreign->SetLifetime({ foreignDevice, foreignDevice });
    const bool discarded = fixture.Lit != nullptr && drawToWindow() == false && window.Presents == presents &&
        Raven::Renderer::GetStatistics().DrawCalls == 0u;
    fixture.Lit = untexturedLit;
    passed = passed && Check(discarded, "discard the frame when scene preparation fails") &&
        Check(drawToWindow() && countsMain() && OpenGLSceneFixture::MatchesScene(
            OpenGLSceneFixture::ReadPixels(width, height), width, height), "recover after a discarded scene");

    // 共通契約にないUniformを持つMaterialは、別のShaderへ置き換えずにFrameを破棄します。
    const auto standardMaterial = fixture.MiddleYellow;
    fixture.MiddleYellow = Raven::CreateRef<Raven::Material>(standardMaterial->GetPipeline());
    fixture.MiddleYellow->SetUniform("u_CustomParameter", 1.0f);
    const bool customDiscarded = drawToWindow() == false && window.Presents == presents + 1 &&
        Raven::Renderer::GetStatistics().DrawCalls == 0u;
    fixture.MiddleYellow = standardMaterial;
    passed = passed && Check(customDiscarded, "discard the frame for a custom shader Material") &&
        Check(drawToWindow() && countsMain(), "recover after a custom shader Material") &&
        TestOpenGLEditorView(window, frame, fixture);
    Raven::Renderer::SetSceneFrame(nullptr);
    return passed;
}

// Editorが別の描画先と状態を使った直後でも、UIはWindowへ描き、呼び出し前の状態へ戻します。
bool TestOpenGLUIFrame(GLFWwindow* pWindow)
{
    Raven::OpenGLContext context(pWindow);
    context.Init();
    const CommandTestWindow window(pWindow);
    const std::uint32_t width = window.GetWidth();
    const std::uint32_t height = window.GetHeight();
    const Raven::math::Vec2 size(static_cast<float>(width), static_cast<float>(height));
    const Raven::math::Vec4 red{ 1.0f, 0.0f, 0.0f, 1.0f };
    const Raven::math::Vec4 blue{ 0.0f, 0.0f, 1.0f, 1.0f };
    const auto matches = [width, height](float x, float y, const std::array<int, 3>& color)
    {
        return OpenGLSceneFixture::Matches(
            OpenGLSceneFixture::ReadPixels(width, height), width, height, x, y, color);
    };
    const auto clear = []()
    {
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    };
    Raven::OpenGLUIRenderer renderer;
    Raven::UIDrawList list;
    list.AddRect({ 0.0f, 0.0f }, { size.x * 0.5f, size.y }, red);

    Raven::RHIOffscreenRenderTargetSpecification specification{};
    specification.Width = 40u;
    specification.Height = 32u;
    const auto target = Raven::RenderCommand::GetDevice()->CreateOffscreenRenderTarget(specification);
    OpenGLWindowFrame frame(pWindow);
    if (Check(target != nullptr && frame.Begin(), "begin the UI window frame") == false)
    {
        return false;
    }
    clear();
    GLuint framebuffer = 0u;
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(3, 4, 17, 19);
    glEnable(GL_SCISSOR_TEST);
    glScissor(5, 6, 7, 8);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glActiveTexture(GL_TEXTURE3);
    renderer.Render(list, size, size);
    GLint boundFramebuffer = 0;
    GLint viewport[4]{};
    GLint scissor[4]{};
    GLint activeTexture = 0;
    GLint polygonMode[2]{};
    GLboolean depthWrite = GL_FALSE;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &boundFramebuffer);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_SCISSOR_BOX, scissor);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
    glGetIntegerv(GL_POLYGON_MODE, polygonMode);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    const bool restored = boundFramebuffer == static_cast<GLint>(framebuffer) &&
        viewport[0] == 3 && viewport[1] == 4 && viewport[2] == 17 && viewport[3] == 19 &&
        scissor[0] == 5 && scissor[1] == 6 && scissor[2] == 7 && scissor[3] == 8 &&
        glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE && glIsEnabled(GL_DEPTH_TEST) == GL_TRUE &&
        glIsEnabled(GL_CULL_FACE) == GL_TRUE && glIsEnabled(GL_BLEND) == GL_FALSE &&
        depthWrite == GL_TRUE && polygonMode[0] == GL_LINE && activeTexture == GL_TEXTURE3;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &framebuffer);
    glActiveTexture(GL_TEXTURE0);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisable(GL_CULL_FACE);
    glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    bool passed = Check(restored, "UI restores the previous target and raster state") &&
        Check(matches(0.25f, 0.5f, { 255, 0, 0 }) && matches(0.75f, 0.5f, { 0, 0, 0 }) &&
            glGetError() == GL_NO_ERROR, "UI draws to the window from another target");

    // 使えない画像だけを省きます。同じ大きさのUIはBufferを作り直しません。
    const auto otherDevice = Raven::CreateRHILifetimeToken();
    Raven::RHITextureSpecification textureSpecification{};
    textureSpecification.GenerateMips = false;
    const std::uint8_t white[]{ 255u, 255u, 255u, 255u };
    const auto foreign = Raven::CreateRef<Raven::OpenGLRHITexture>(textureSpecification, white, sizeof(white));
    foreign->SetLifetime({ otherDevice, otherDevice });
    list.Clear();
    list.AddImage({ 0.0f, 0.0f }, size, Raven::UITextureView::FromRHITexture(foreign));
    list.AddRect({ size.x * 0.5f, 0.0f }, size, blue);
    renderer.Render(list, size, size);
    const auto creations = renderer.GetBufferStatistics().Creations;
    clear();
    renderer.Render(list, size, size);
    passed = passed && Check(matches(0.25f, 0.5f, { 0, 0, 0 }) && matches(0.75f, 0.5f, { 0, 0, 255 }),
            "skip only the unavailable UI image") &&
        Check(creations > 0u && renderer.GetBufferStatistics().Creations == creations, "UI reuses vertex and index buffers") &&
        Check(frame.End(), "present the UI frame");

    // 破棄したFrameへは描かず、次のFrameから復帰します。
    if (frame.Begin() == false)
    {
        return false;
    }
    clear();
    Raven::RenderCommand::AbortSceneFrame();
    renderer.Render(list, size, size);
    const bool untouched = matches(0.75f, 0.5f, { 0, 0, 0 });
    passed = passed && Check(frame.End() == false && untouched, "do not draw UI to a discarded frame");
    if (frame.Begin() == false)
    {
        return false;
    }
    clear();
    renderer.Render(list, size, size);
    return passed && Check(matches(0.75f, 0.5f, { 0, 0, 255 }) && frame.End(), "UI recovers in the next frame");
}

// 線の深度の扱いと統計を、通常Sceneの面と組み合わせて確認します。
bool TestOpenGLDebugLines(GLFWwindow* pWindow)
{
    using Mat4 = Raven::math::Mat4;
    using Vertex = Raven::Renderer::DebugLineVertex;
    Raven::OpenGLContext context(pWindow);
    context.Init();
    OpenGLSceneFixture fixture;
    CommandTestWindow window(pWindow);
    Raven::OpenGLSceneFrameLifecycle frame(window);
    if (fixture.Init() == false)
    {
        return false;
    }
    const std::uint32_t width = window.GetWidth();
    const std::uint32_t height = window.GetHeight();
    const auto submit = [height](float y, float z, const Raven::math::Vec3& color, Raven::DebugLineDepth depth)
    {
        // 幅1の線が画素中心を通るよう、行の中央へ合わせます。
        const float row = std::floor(y * static_cast<float>(height)) + 0.5f;
        const float clipY = row / static_cast<float>(height) * 2.0f - 1.0f;
        const std::vector<Vertex> vertices{ Vertex{ { -1.0f, clipY, z }, color, {} }, Vertex{ { 1.0f, clipY, z }, color, {} } };
        Raven::Renderer::SubmitDebugLines(vertices, { 0u, 1u }, Mat4::Identity(),
            Mat4::Scaling({ 1.0f, 1.0f, -1.0f }), depth);
    };
    const auto draw = [&](bool duringScene)
    {
        const Raven::math::Vec3 green{ 0.0f, 1.0f, 0.0f };
        const Raven::math::Vec3 blue{ 0.0f, 0.0f, 1.0f };
        const auto submitAll = [&]()
        {
            // 面の深度は0.5です。奥の線は、深度比較を使う場合だけ隠れます。
            submit(0.2f, -0.8f, green, Raven::DebugLineDepth::Overlay);
            submit(0.4f, -0.8f, green, Raven::DebugLineDepth::Tested);
            submit(0.6f, -0.2f, blue, Raven::DebugLineDepth::Tested);
            // 線は深度を書き込まないため、同じ位置では後に登録した線が見えます。
            submit(0.8f, -0.2f, blue, Raven::DebugLineDepth::Tested);
            submit(0.8f, -0.4f, green, Raven::DebugLineDepth::Tested);
        };
        Raven::Renderer::BeginFrame();
        const bool began = frame.BeginFrame() == Raven::RHIFrameResult::Success;
        Raven::Renderer::ClearSceneTarget(0.0f, 0.0f, 0.0f, 1.0f);
        Raven::Renderer::BeginScene(fixture.Camera);
        Raven::Renderer::Draw(fixture.Quad, fixture.Floor, Mat4::Translation({ 0.0f, 0.0f, -0.5f }), 1u);
        if (duringScene == true)
        {
            Raven::Renderer::EndScene(submitAll);
        }
        else
        {
            Raven::Renderer::EndScene();
            submitAll();
        }
        return began && frame.EndFrame() == Raven::RHIFrameResult::Success &&
            frame.Present() == Raven::RHIFrameResult::Success;
    };
    const auto matchesLines = [&]()
    {
        const auto pixels = OpenGLSceneFixture::ReadPixels(width, height);
        return OpenGLSceneFixture::Matches(pixels, width, height, 0.5f, 0.2f, { 0, 255, 0 }) &&
            OpenGLSceneFixture::Matches(pixels, width, height, 0.5f, 0.4f, { 255, 0, 0 }) &&
            OpenGLSceneFixture::Matches(pixels, width, height, 0.5f, 0.6f, { 0, 0, 255 }) &&
            OpenGLSceneFixture::Matches(pixels, width, height, 0.5f, 0.8f, { 0, 255, 0 }) &&
            OpenGLSceneFixture::Matches(pixels, width, height, 0.5f, 0.9f, { 255, 0, 0 });
    };

    Raven::Renderer::SetSceneFrame(&frame);
    bool passed = Check(draw(true) && matchesLines() && glGetError() == GL_NO_ERROR,
        "draw depth-tested and overlay debug lines");
    const auto& statistics = Raven::Renderer::GetStatistics();
    passed = passed && Check(statistics.DrawCalls == 6u && statistics.TriangleCount == 2u,
            "debug lines are counted without triangles") &&
        Check(draw(false) && matchesLines(), "draw debug lines submitted after the scene");
    Raven::Renderer::SetSceneFrame(nullptr);
    return passed;
}

bool TestOpenGLCommonGraphicsPipeline(GLFWwindow* pWindow)
{
    Raven::RHIShaderAssetManager assets;
    const auto vertex = assets.Load("Raven/Assets/Shaders/Vertex/test.vert", Raven::RHIBackend::OpenGL);
    const auto fragment = assets.Load("Raven/Assets/Shaders/Fragment/test.frag", Raven::RHIBackend::OpenGL);
    if (Check(vertex != nullptr && fragment != nullptr, "load built-in Unlit GLSL") == false)
    {
        return false;
    }

    Raven::OpenGLRHIDevice device;
    Raven::PipelineSpecification source;
    source.DepthTest = false;
    source.DepthWrite = false;
    Raven::Ref<Raven::RHIGraphicsPipeline> opaque;
    Raven::Ref<Raven::RHIGraphicsPipeline> transparent;
    if (Check(Raven::Renderer::CreateRHIScenePipelines(
        device, source, vertex->GetBinary(), fragment->GetBinary(), opaque, transparent),
        "create RHI Unlit pipelines") == false ||
        Check(device.BindGraphicsPipeline(opaque), "bind opaque RHI pipeline") == false ||
        Check(glIsEnabled(GL_BLEND) == GL_FALSE, "opaque disables blend") == false ||
        Check(device.BindGraphicsPipeline(transparent), "bind transparent RHI pipeline") == false)
    {
        return false;
    }

    GLint alphaSource = 0;
    GLint program = 0;
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &alphaSource);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    const bool bound = Check(alphaSource == GL_ONE && program != 0, "transparent RHI state and program");
    auto invalid = opaque->GetSpecification();
    invalid.VertexAttributes[1].Type = Raven::ShaderDataType::Float2;
    const bool layoutRejected = Check(device.CreateGraphicsPipeline(invalid) == nullptr,
        "reject mismatched linked vertex layout");
    invalid = opaque->GetSpecification();
    invalid.SampleCount = 4;
    const bool targetRejected = Check(device.CreateGraphicsPipeline(invalid) == nullptr,
        "reject mismatched default framebuffer sample count");
    glUseProgram(0);
    return bound && layoutRejected && targetRejected && TestOpenGLIndexedCommands(pWindow, device, opaque) &&
        TestOpenGLOffscreenTargets(pWindow, device, opaque) &&
        TestOpenGLMaterials(pWindow, device, vertex->GetBinary(), fragment->GetBinary()) &&
        TestOpenGLCommonScene(pWindow) && TestOpenGLUIFrame(pWindow) && TestOpenGLDebugLines(pWindow);
}

bool TestFontAtlas()
{
    std::string fontPath;
#if defined(_MSC_VER)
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
    if (fontPath.empty())
    {
        std::cout << "[SKIP] GPU Font Atlas: set RAVEN_UI_TEST_FONT to a TTF/TTC path\n";
        return true;
    }
    if (Check(std::filesystem::is_regular_file(fontPath), "configured GPU test font exists") == false)
    {
        return false;
    }
    Raven::UIFontAtlas atlas;
    Raven::UIFontAtlasBuildOptions options{};
    options.AtlasWidth = 128u;
    options.AtlasHeight = 128u;
    Raven::UIFontAtlasBuildFailure failure = Raven::UIFontAtlasBuildFailure::TextureUploadFailed;
    return Check(Raven::UIFontAtlasBuilder::BuildFromFile(
            fontPath, { 65u }, options, atlas, &failure), "GPU Font Atlas build") &&
        Check(failure == Raven::UIFontAtlasBuildFailure::None, "GPU Font Atlas diagnostic");
}

bool CheckRedFrame(GLFWwindow* window, Raven::UIContext& context, bool requireCacheHit)
{
    int width = 0;
    int height = 0;
    int framebufferWidth = 0;
    int framebufferHeight = 0;
    glfwGetWindowSize(window, &width, &height);
    glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
    if (Check(width > 0 && height > 0 && framebufferWidth > 0 && framebufferHeight > 0,
        "UI GPU test drawable dimensions") == false)
    {
        return false;
    }
    OpenGLWindowFrame windowFrame(window);
    if (Check(windowFrame.Begin(), "begin the UI test frame") == false)
    {
        return false;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    // Layout変更後の通常生成→安定Frame採取→Replayを同じGPUで確認します。
    for (int frame = 0; frame < 3; ++frame)
    {
        context.BeginFrame({ static_cast<float>(width), static_cast<float>(height) },
            { static_cast<float>(framebufferWidth), static_cast<float>(framebufferHeight) }, 1.0f, 1.0f);
        context.EndFrame();
    }
    if (requireCacheHit == true && Check(context.GetLastFrameMetrics().DrawListCache.HitCount > 0u,
        "GPU cache replay actually used") == false)
    {
        return false;
    }
    std::uint8_t pixel[4]{};
    glReadBuffer(GL_BACK);
    // Win32の装飾付きWindowは要求64pxより広い最小幅を持つことがあります。
    // Window中央ではなく64x64のDock本文内（Headerの下）の論理座標を採取します。
    const int sampleX = 32 * framebufferWidth / width;
    const int sampleY = framebufferHeight - 47 * framebufferHeight / height;
    glReadPixels(sampleX, sampleY, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    const GLenum error = glGetError();
    if (error != GL_NO_ERROR || pixel[0] != 255u)
    {
        std::cerr << "UI render GL error=" << error << ", pixel=" << static_cast<int>(pixel[0])
            << ',' << static_cast<int>(pixel[1]) << ',' << static_cast<int>(pixel[2]) << '\n';
        for (const auto& command : context.GetDrawList().GetCommands())
        {
            if (command.Color.x == 1.0f && command.Color.y == 0.0f)
            {
                std::cerr << "red rect=" << command.Rect.Min.x << ',' << command.Rect.Min.y
                    << '-' << command.Rect.Max.x << ',' << command.Rect.Max.y << " clip="
                    << command.Clip.Rect.Min.x << ',' << command.Clip.Rect.Min.y << '-'
                    << command.Clip.Rect.Max.x << ',' << command.Clip.Rect.Max.y
                    << " alpha=" << command.Color.w << '\n';
            }
        }
    }
    GLint mode[2]{};
    glGetIntegerv(GL_POLYGON_MODE, mode);
    if (pixel[0] != 255u || mode[0] != GL_LINE)
    {
        std::cerr << "polygon mode=" << mode[0] << " framebuffer="
            << framebufferWidth << ',' << framebufferHeight << '\n';
    }
    return Check(windowFrame.End(), "present the UI test frame") &&
        Check(error == GL_NO_ERROR, "UI shared-context render/readback GL error") &&
        Check(mode[0] == GL_LINE, "UI restores Core polygon mode") &&
        Check(pixel[0] == 255u && pixel[1] == 0u && pixel[2] == 0u && pixel[3] == 255u,
            "detached UI produces visible red pixel");
}

bool TestDetachedUIRendering(GLFWwindow* mainWindow, bool enableCache)
{
    // Windowsのdefault framebufferは非表示/遮蔽時のpixelを保証しません。
    // Texture uploadとは異なり、この回帰は実Window描画を確認するので表示して採取します。
    glfwShowWindow(mainWindow);
    glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);
    glfwPollEvents();
    // 通常Editorと同じShader相対Pathを使います。テスト実行側の作業Dirは終了時に戻します。
    struct WorkingDirectoryScope
    {
        std::filesystem::path Original = std::filesystem::current_path();
        ~WorkingDirectoryScope()
        {
            std::error_code error;
            std::filesystem::current_path(Original, error);
        }
    } directory;
    if (std::filesystem::exists("Raven/Assets/Shaders/Vertex/UI.vert") == false)
    {
        std::filesystem::current_path(directory.Original / "Root" / "Root");
    }
    // UIのGPU Resourceは、製品のWindowと同じく登録済みのContextへ所属させます。
    Raven::OpenGLContext mainContext(mainWindow);
    mainContext.Init();
    Raven::UIContext main;
    main.SetRenderer(Raven::UIRenderer::Create(Raven::RHIBackend::OpenGL));
    auto dock = std::make_unique<Raven::UIDockSpace>();
    auto* dockPtr = dock.get();
    dock->SetSize({ 64.0f, 64.0f });
    const auto leaf = dock->GetLayout().GetRoot()->GetId();
    if (Check(dock->CreateTabView(leaf) != nullptr, "GPU detached pane creation") == false)
    {
        return false;
    }
    auto page = std::make_unique<Raven::UIElement>();
    auto* pagePtr = page.get();
    page->SetHorizontalAlignment(Raven::UIAlignment::Stretch);
    page->SetVerticalAlignment(Raven::UIAlignment::Stretch);
    page->SetClipChildren(true);
    page->SetDrawListCacheEnabled(enableCache);
    auto panel = std::make_unique<Raven::UIPanel>();
    panel->SetAffectsParentMeasure(false);
    panel->SetHorizontalAlignment(Raven::UIAlignment::Stretch);
    panel->SetVerticalAlignment(Raven::UIAlignment::Stretch);
    panel->SetBackgroundColor({ 1.0f, 0.0f, 0.0f, 1.0f });
    page->AddChild(std::move(panel));
    if (Check(dock->AddTab(leaf, 701u, "Detached", std::move(page), false), "GPU detached tab creation") == false)
    {
        return false;
    }
    main.AddRootChild(std::move(dock));
    if (CheckRedFrame(mainWindow, main, enableCache) == false)
    {
        return false;
    }
    // VAOはContext別、Texture/Shader等は共有する通常補助Windowと同じ条件で反復します。
    for (int iteration = 0; iteration < 3; ++iteration)
    {
        GLFWwindow* window = glfwCreateWindow(64, 64, "Raven Auxiliary UI Test", nullptr, mainWindow);
        if (Check(window != nullptr, "GPU auxiliary shared Window") == false)
        {
            return false;
        }
        glfwMakeContextCurrent(window);
        bool success = false;
        {
            // RendererのVAO/VBO/EBOは所属ContextがCurrentな間に破棄します。
            Raven::OpenGLContext auxiliaryContext(window, mainWindow);
            auxiliaryContext.Init();
            Raven::UIContext auxiliary;
            auxiliary.SetRenderer(Raven::UIRenderer::Create(Raven::RHIBackend::OpenGL));
            Raven::UITabItem metadata;
            auto content = dockPtr->ExtractTabForWindow(leaf, 701u, metadata);
            success = Check(content != nullptr, "GPU tab extraction");
            if (success == true)
            {
                auxiliary.AddRootChild(std::move(content));
                success = CheckRedFrame(window, auxiliary, enableCache);
                if (success == true)
                {
                    glfwSetWindowSize(window, 96, 96);
                    glfwPollEvents();
                    success = CheckRedFrame(window, auxiliary, enableCache);
                }
                auto restored = auxiliary.DetachRootChild(pagePtr);
                success = Check(dockPtr->AddTab(leaf, metadata.Id, metadata.Title,
                    std::move(restored), metadata.Closable), "GPU tab restoration") && success;
            }
        }
        glfwMakeContextCurrent(mainWindow);
        glfwDestroyWindow(window);
        if (success == false || CheckRedFrame(mainWindow, main, enableCache) == false)
        {
            return false;
        }
    }
    std::cout << "[PASS] GPU detached UI shared-context rendering (3 Close/restore cycles)\n";
    std::cout << "[PASS] GPU subtree cache enabled=" << enableCache << '\n';
    return true;
}

// 通常Applicationが使うOpenGL Runtimeの、Frame回数・補助Window・失敗後の拒否・再初期化を確認します。
bool TestOpenGLSceneRuntime(GLFWwindow* pMainWindow)
{
    using RHIFrameResult = Raven::RHIFrameResult;
    GLFWwindow* pAuxiliaryWindow = glfwCreateWindow(64, 64, "Raven Runtime Auxiliary Test", nullptr, pMainWindow);
    if (Check(pAuxiliaryWindow != nullptr, "OpenGL Runtime auxiliary Window") == false)
    {
        return false;
    }
    bool passed = true;
    {
        glfwMakeContextCurrent(pAuxiliaryWindow);
        Raven::OpenGLContext auxiliaryContext(pAuxiliaryWindow, pMainWindow);
        auxiliaryContext.Init();
        glfwMakeContextCurrent(pMainWindow);
        Raven::OpenGLContext mainContext(pMainWindow);
        mainContext.Init();
        CommandTestWindow main(pMainWindow);
        CommandTestWindow auxiliary(pAuxiliaryWindow);
        Raven::UIDrawList list;
        list.AddRect({ 0.0f, 0.0f }, { static_cast<float>(auxiliary.GetWidth()),
            static_cast<float>(auxiliary.GetHeight()) }, { 0.0f, 1.0f, 0.0f, 1.0f });

        Raven::OpenGLSceneRuntime runtime;
        const auto initialize = [&runtime, &main]()
        {
            return runtime.Init(main, {}, {}, {}) && runtime.IsInitialized() &&
                Raven::RenderCommand::GetDevice() != nullptr;
        };
        const auto runFrame = [&runtime]()
        {
            return runtime.BeginUpdate() == RHIFrameResult::Success && runtime.PrepareFrame() &&
                runtime.DrawPreparedFrame() == RHIFrameResult::Success;
        };
        const auto drawAuxiliary = [&runtime, &auxiliary, &list, pMainWindow]()
        {
            const RHIFrameResult result = runtime.RenderAuxiliaryUIWindow(auxiliary, list);
            return glfwGetCurrentContext() == pMainWindow ? result : RHIFrameResult::FatalError;
        };

        passed = Check(runtime.BeginUpdate() == RHIFrameResult::FatalError && runtime.PrepareFrame() == false,
            "OpenGL Runtime rejects frames before Init");
        runtime.Shutdown();
        // 終了後はDeviceを残さず、同じRuntimeを初期化し直せます。
        for (int cycle = 0; cycle < 2 && passed == true; ++cycle)
        {
            const int mainPresents = main.Presents;
            const int auxiliaryPresents = auxiliary.Presents;
            passed = Check(initialize() && runtime.RecordsDuringUpdate() && runFrame() && runFrame() &&
                main.Presents == mainPresents + 2, "OpenGL Runtime presents each frame once") &&
                Check(runtime.CreateAuxiliaryUIWindow(main) == false && runtime.CreateAuxiliaryUIWindow(auxiliary) &&
                    runtime.CreateAuxiliaryUIWindow(auxiliary) == false && glfwGetCurrentContext() == pMainWindow,
                    "OpenGL Runtime registers an auxiliary Window once");
            if (passed == false)
            {
                break;
            }

            Raven::Renderer::BeginFrame();
            passed = Check(drawAuxiliary() == RHIFrameResult::Success &&
                auxiliary.Presents == auxiliaryPresents + 1 && main.Presents == mainPresents + 2 &&
                Raven::Renderer::GetStatistics().AuxiliaryWindow.DrawCalls == 1u &&
                Raven::Renderer::GetStatistics().Main.DrawCalls == 0u,
                "OpenGL Runtime completes one auxiliary frame");
            glfwMakeContextCurrent(pAuxiliaryWindow);
            std::array<std::uint8_t, 4> pixel{};
            glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
            glfwMakeContextCurrent(pMainWindow);
            passed = passed && Check(pixel[0] == 0u && pixel[1] == 255u && pixel[2] == 0u,
                "OpenGL Runtime draws UI to the auxiliary Window");

            // 最小化は失敗にせず、復帰後に描画を続けます。
            auxiliary.State = Raven::WindowState::Minimized;
            passed = passed && Check(drawAuxiliary() == RHIFrameResult::ResizeRequired &&
                auxiliary.Presents == auxiliaryPresents + 1, "OpenGL Runtime waits for a minimized Window");
            auxiliary.State = Raven::WindowState::Normal;
            passed = passed && Check(drawAuxiliary() == RHIFrameResult::Success, "OpenGL Runtime resumes the Window");

            // Mainの記録中は切り替えません。補助Windowの失敗はMainへ影響しません。
            passed = passed && Check(runtime.BeginUpdate() == RHIFrameResult::Success &&
                drawAuxiliary() == RHIFrameResult::FatalError && runtime.PrepareFrame() &&
                runtime.DrawPreparedFrame() == RHIFrameResult::Success, "OpenGL Runtime separates Window frames");
            const int completedPresents = auxiliary.Presents;
            auxiliary.CanClear = false;
            const bool failed = drawAuxiliary() == RHIFrameResult::FatalError;
            auxiliary.CanClear = true;
            passed = passed && Check(failed && drawAuxiliary() == RHIFrameResult::FatalError &&
                auxiliary.Presents == completedPresents && runFrame(),
                "OpenGL Runtime rejects a failed auxiliary Window only");
            runtime.DestroyAuxiliaryUIWindow(auxiliary);
            runtime.DestroyAuxiliaryUIWindow(auxiliary);
            passed = passed && Check(drawAuxiliary() == RHIFrameResult::FatalError &&
                runtime.CreateAuxiliaryUIWindow(auxiliary) && drawAuxiliary() == RHIFrameResult::Success,
                "OpenGL Runtime reopens an auxiliary Window");

            // 記録に失敗したFrameはPresentせず、再初期化まで次のFrameを拒否します。
            const int presents = main.Presents;
            passed = passed && Check(runtime.BeginUpdate() == RHIFrameResult::Success, "begin a frame to abort");
            Raven::RenderCommand::AbortSceneFrame();
            passed = passed && Check(runtime.DrawPreparedFrame() == RHIFrameResult::FatalError &&
                main.Presents == presents && runtime.BeginUpdate() == RHIFrameResult::FatalError &&
                runtime.GetFrameLifecycle() == nullptr && drawAuxiliary() == RHIFrameResult::FatalError &&
                runtime.Resize(64u, 64u) == false, "OpenGL Runtime rejects reuse after a fatal error");
            // 補助Windowが残っていても、所属Contextで解放してからDeviceを終えます。
            runtime.Shutdown();
            runtime.Shutdown();
            passed = passed && Check(runtime.IsInitialized() == false && Raven::RenderCommand::GetDevice() == nullptr &&
                glfwGetCurrentContext() == pMainWindow && glGetError() == GL_NO_ERROR,
                "OpenGL Runtime Shutdown is idempotent");
        }
        glfwMakeContextCurrent(pMainWindow);
    }
    glfwDestroyWindow(pAuxiliaryWindow);
    if (passed == true)
    {
        std::cout << "[PASS] OpenGL Scene Runtime frame, auxiliary Window, failure and re-Init\n";
    }
    return passed;
}
} // namespace

// DX12専用起動ではOpenGLを初期化せず、実SwapChainと共有Deviceの寿命を検証します。
bool TestDX12AuxiliaryWindows()
{
    Raven::WindowSpecification specification("DX12 Main UI Test", 480, 320,
        Raven::RHIBackend::DirectX12);
    auto mainWindow = Raven::Window::Create(specification);
    auto auxiliary = Raven::Window::Create(specification);
    if (Check(mainWindow != nullptr && auxiliary != nullptr, "DX12 test Windows") == false)
    {
        return false;
    }
    {
        Raven::DX12SceneContext main;
        Raven::DX12SceneContext child;
        if (Check(main.Init(*mainWindow), "DX12 main Context") == false ||
            Check(child.Init(*auxiliary, &main), "DX12 shared Context") == false ||
            Check(main.GetNativeDevice() == child.GetNativeDevice(), "DX12 same Device") == false)
        {
            return false;
        }
        // Main終了後も共有所有がDevice/Queueを生存させ、補助のFence待機まで保持します。
        main.Shutdown();
        if (Check(child.BeginFrame() == Raven::RHIFrameResult::Success &&
            child.EndFrame() == Raven::RHIFrameResult::Success &&
            child.Present() == Raven::RHIFrameResult::Success,
            "DX12 shared Device survives source Shutdown") == false)
        {
            return false;
        }
    }
    Raven::DX12SceneRuntime runtime;
    Raven::PipelineSpecification pipeline{};
    pipeline.Topology = Raven::PrimitiveTopology::Triangles;
    pipeline.Cull = Raven::CullMode::None;
    pipeline.DepthTest = true;
    pipeline.DepthWrite = true;
    Raven::RHIShaderAssetSpecification vertex{};
    vertex.DirectX12Path = "Raven/Assets/Shaders/DirectX12/SceneMesh.vs.dxil";
    Raven::RHIShaderAssetSpecification fragment{};
    fragment.DirectX12Path = "Raven/Assets/Shaders/DirectX12/SceneMesh.ps.dxil";
    if (Check(runtime.Init(*mainWindow, pipeline, vertex, fragment), "DX12 Runtime Init") == false ||
        Check(runtime.CreateAuxiliaryUIWindow(*mainWindow) == false, "DX12 rejects Main registration") == false)
    {
        return false;
    }
    Raven::UIContext ui;
    auto panel = Raven::CreateScope<Raven::UIPanel>();
    panel->SetSize({ 128.0f, 128.0f });
    panel->SetBackgroundColor({ 1.0f, 0.0f, 0.0f, 1.0f });
    ui.AddRootChild(std::move(panel));
    for (int cycle = 0; cycle < 3; ++cycle)
    {
        if (Check(runtime.CreateAuxiliaryUIWindow(*auxiliary), "DX12 auxiliary registration") == false ||
            Check(runtime.CreateAuxiliaryUIWindow(*auxiliary) == false, "DX12 duplicate registration rejected") == false)
        {
            return false;
        }
        for (int frame = 0; frame < 5; ++frame)
        {
            if (frame == 2)
            {
                glfwSetWindowSize(static_cast<GLFWwindow*>(auxiliary->GetNativeWindow()),
                    640 + cycle * 16, 400 + cycle * 16);
                auxiliary->PollEvents();
            }
            ui.BeginFrame({ static_cast<float>(auxiliary->GetWidth()),
                static_cast<float>(auxiliary->GetHeight()) });
            ui.EndFrame();
            if (Check(runtime.RenderAuxiliaryUIWindow(*auxiliary, ui.GetDrawList()) == Raven::RHIFrameResult::Success,
                "DX12 auxiliary draw/Resize") == false)
            {
                return false;
            }
        }
        runtime.DestroyAuxiliaryUIWindow(*auxiliary);
        runtime.DestroyAuxiliaryUIWindow(*auxiliary); // 再通知でも二重解放しません。
        if (Check(runtime.RenderAuxiliaryUIWindow(*auxiliary, ui.GetDrawList()) == Raven::RHIFrameResult::FatalError,
            "DX12 closed auxiliary rejected") == false)
        {
            return false;
        }
    }
    // Shutdown時にまだ登録された補助がある経路もNative Window破棄前に解放します。
    if (Check(runtime.CreateAuxiliaryUIWindow(*auxiliary), "DX12 final auxiliary registration") == false)
    {
        return false;
    }
    runtime.Shutdown();
    std::cout << "[PASS] DX12 auxiliary shared Device, Resize and Close (3 cycles)\n";
    return true;
}

bool TestVulkanSurfaceFormats()
{
    VkClearColorValue displayClear{};
    displayClear.float32[0] = 0.5f;
    displayClear.float32[1] = 0.01f;
    displayClear.float32[2] = 1.0f;
    displayClear.float32[3] = 0.375f;
    const auto srgbClear = Raven::VulkanSwapChain::PrepareTransferClearValue(VK_FORMAT_B8G8R8A8_SRGB, displayClear);
    const auto unormClear = Raven::VulkanSwapChain::PrepareTransferClearValue(VK_FORMAT_B8G8R8A8_UNORM, displayClear);
    if (Check(std::abs(srgbClear.float32[0] - 0.21404114f) < 0.000002f &&
        std::abs(srgbClear.float32[1] - 0.000773994f) < 0.000002f && srgbClear.float32[2] == 1.0f &&
        srgbClear.float32[3] == 0.375f && unormClear.float32[0] == 0.5f && unormClear.float32[1] == 0.01f &&
        unormClear.float32[3] == 0.375f, "Transfer Clear compensates native sRGB only; alpha unchanged") == false)
    {
        return false;
    }
    VkSurfaceFormatKHR selected{};
    VkFormat attachment = VK_FORMAT_UNDEFINED;
    const auto select = [&](const std::vector<VkSurfaceFormatKHR>& formats, bool mutableFormat)
    {
        return Raven::VulkanSwapChain::SelectSurfaceFormat(formats, mutableFormat, selected, attachment);
    };
    const auto nonlinear = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    if (Check(select({{VK_FORMAT_B8G8R8A8_SRGB, nonlinear}, {VK_FORMAT_R8G8B8A8_UNORM, nonlinear},
        {VK_FORMAT_B8G8R8A8_UNORM, nonlinear}}, true) && selected.format == VK_FORMAT_B8G8R8A8_UNORM &&
        attachment == VK_FORMAT_B8G8R8A8_UNORM, "Surface prefers BGRA UNORM regardless of order") == false ||
        Check(select({{VK_FORMAT_R8G8B8A8_UNORM, nonlinear}}, false) && attachment == VK_FORMAT_R8G8B8A8_UNORM,
            "Surface RGBA UNORM fallback without extensions") == false ||
        Check(select({{VK_FORMAT_B8G8R8A8_SRGB, nonlinear}}, true) && selected.format == VK_FORMAT_B8G8R8A8_SRGB &&
            attachment == VK_FORMAT_B8G8R8A8_UNORM, "sRGB Surface uses mutable UNORM attachment") == false ||
        Check(select({{VK_FORMAT_R8G8B8A8_SRGB, nonlinear}}, true) && attachment == VK_FORMAT_R8G8B8A8_UNORM,
            "RGBA sRGB mutable fallback") == false ||
        Check(select({{VK_FORMAT_B8G8R8A8_SRGB, nonlinear}}, false) == false && attachment == VK_FORMAT_UNDEFINED,
            "sRGB-only unsupported extension fails explicitly") == false ||
        Check(select({}, true) == false, "empty Surface list rejected") == false ||
        Check(select({{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_HDR10_ST2084_EXT}}, true) == false,
            "unsupported HDR color space rejected") == false ||
        Check(select({{VK_FORMAT_A2B10G10R10_UNORM_PACK32, nonlinear}}, true) == false,
            "unsupported 10bit output rejected") == false ||
        Check(select({{VK_FORMAT_UNDEFINED, nonlinear}}, false) && attachment == VK_FORMAT_B8G8R8A8_UNORM,
            "legacy undefined Surface permits UNORM selection") == false)
    {
        return false;
    }
    std::cout << "[PASS] Vulkan SDR Surface format selection\n";
    return true;
}

// 診断BufferはContextより先に破棄します。途中失敗時もGPUの利用完了を待ってから解放します。
class VulkanColorReadback
{
public:
    explicit VulkanColorReadback(const Raven::VulkanDevice& device) : Device(device.GetHandle()) {}
    VulkanColorReadback(const VulkanColorReadback&) = delete;
    VulkanColorReadback& operator=(const VulkanColorReadback&) = delete;
    ~VulkanColorReadback()
    {
        vkDeviceWaitIdle(Device);
        if (Buffer != VK_NULL_HANDLE) { vkDestroyBuffer(Device, Buffer, nullptr); }
        if (Memory != VK_NULL_HANDLE) { vkFreeMemory(Device, Memory, nullptr); }
    }
    bool Init(VkPhysicalDevice physical, VkDeviceSize size)
    {
        Size = size;
        VkBufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        info.size = size;
        info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(Device, &info, nullptr, &Buffer) != VK_SUCCESS) { return false; }
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(Device, Buffer, &requirements);
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(physical, &properties);
        for (uint32_t index = 0; index < properties.memoryTypeCount; ++index)
        {
            const auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            if ((requirements.memoryTypeBits & (1u << index)) != 0 &&
                (properties.memoryTypes[index].propertyFlags & flags) == flags)
            {
                VkMemoryAllocateInfo allocation{};
                allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                allocation.allocationSize = requirements.size;
                allocation.memoryTypeIndex = index;
                return vkAllocateMemory(Device, &allocation, nullptr, &Memory) == VK_SUCCESS &&
                    vkBindBufferMemory(Device, Buffer, Memory, 0) == VK_SUCCESS;
            }
        }
        return false;
    }
    bool CheckPixel(const void* pixels, uint32_t width, uint32_t x, uint32_t y, bool bgra,
        const std::array<int, 4>& expected, const char* label) const
    {
        const auto* pixel = static_cast<const std::uint8_t*>(pixels) + (static_cast<std::size_t>(y) * width + x) * 4u;
        const std::array<int, 4> actual = {pixel[bgra ? 2 : 0], pixel[1], pixel[bgra ? 0 : 2], pixel[3]};
        for (std::size_t channel = 0; channel < actual.size(); ++channel)
        {
            if (std::abs(actual[channel] - expected[channel]) > 2)
            {
                std::cerr << "[FAIL] " << label << " channel=" << channel << " actual=" << actual[channel]
                    << " expected=" << expected[channel] << '\n';
                return false;
            }
        }
        std::cout << "[PASS] " << label << " RGBA=" << actual[0] << ',' << actual[1] << ',' << actual[2] << ',' << actual[3] << '\n';
        return true;
    }
    VkDevice Device;
    VkBuffer Buffer = VK_NULL_HANDLE;
    VkDeviceMemory Memory = VK_NULL_HANDLE;
    VkDeviceSize Size = 0;
};

bool CheckVulkanColorFrame(Raven::VulkanSceneContext& context)
{
    Raven::VulkanSceneRHIDevice device(context);
    Raven::VulkanSceneCommandList commands(context);
    Raven::RHIShaderAssetManager shaders;
    auto vertex = shaders.Load("Raven/Assets/Shaders/Vulkan/UI.vert.spv", Raven::RHIBackend::Vulkan);
    auto fragment = shaders.Load("Raven/Assets/Shaders/Vulkan/UI.frag.spv", Raven::RHIBackend::Vulkan);
    Raven::Ref<Raven::RHIGraphicsPipeline> pipeline;
    if (Check(vertex != nullptr && fragment != nullptr &&
        Raven::ExplicitUIRenderer::CreatePipeline(device, vertex->GetBinary(), fragment->GetBinary(), pipeline),
        "Vulkan reference color pipeline") == false) { return false; }
    Raven::RHITextureSpecification whiteSpecification{};
    whiteSpecification.GenerateMips = false;
    const std::uint8_t white[] = {255, 255, 255, 255};
    auto texture = device.CreateTexture(whiteSpecification, white, sizeof(white));
    Raven::RHIOffscreenRenderTargetSpecification targetSpecification{};
    targetSpecification.Width = 16;
    targetSpecification.Height = 16;
    targetSpecification.ClearColor = {0.2f, 0.4f, 0.6f, 1.0f};
    auto target = device.CreateOffscreenRenderTarget(targetSpecification);
    if (Check(texture != nullptr && target != nullptr, "Vulkan reference color textures") == false) { return false; }
    Raven::UIDrawList list;
    list.AddRect({16.0f, 16.0f}, {64.0f, 64.0f}, {0.25f, 0.5f, 0.75f, 1.0f});
    list.AddRect({80.0f, 16.0f}, {128.0f, 64.0f}, {1.0f, 0.0f, 0.0f, 0.5f});
    list.AddImage({144.0f, 16.0f}, {192.0f, 64.0f}, Raven::UITextureView::FromRHITexture(target->GetColorAttachment()));
    const auto extent = context.GetExtent();
    Raven::ExplicitUIRenderer renderer;
    Raven::PreparedExplicitUI prepared;
    const float background[] = {0.1f, 0.2f, 0.3f, 1.0f};
    context.SetClearColor(background);
    VulkanColorReadback readback(context.GetDevice());
    if (Check(renderer.Prepare(device, list, extent.width, extent.height, texture, pipeline, prepared) &&
        readback.Init(context.GetDevice().GetPhysicalDeviceHandle(), static_cast<VkDeviceSize>(extent.width) * extent.height * 4u),
        "Vulkan reference color preparation") == false ||
        Check(context.CopyColorToBuffer(readback.Buffer, readback.Size) == false,
            "Vulkan readback outside Frame rejected") == false ||
        Check(context.BeginFrame() == Raven::RHIFrameResult::Success &&
            context.CopyColorToBuffer(VK_NULL_HANDLE, readback.Size) == false &&
            context.CopyColorToBuffer(readback.Buffer, readback.Size - 1u) == false &&
            context.BeginOffscreenRenderTarget(target, targetSpecification.ClearColor.data()) &&
            context.CopyColorToBuffer(readback.Buffer, readback.Size) == false &&
            context.EndOffscreenRenderTarget(target) && renderer.Draw(commands, pipeline, prepared) &&
            context.CopyColorToBuffer(readback.Buffer, readback.Size) &&
            context.EndFrame() == Raven::RHIFrameResult::Success &&
            context.Present() != Raven::RHIFrameResult::FatalError && context.GetDevice().WaitIdle(),
            "Vulkan reference draw/copy/Present") == false) { return false; }
    void* pixels = nullptr;
    if (Check(vkMapMemory(readback.Device, readback.Memory, 0, readback.Size, 0, &pixels) == VK_SUCCESS,
        "Vulkan color readback map") == false) { return false; }
    const bool bgra = context.GetColorFormat() == VK_FORMAT_B8G8R8A8_UNORM;
    const bool matches = readback.CheckPixel(pixels, extent.width, 8, 8, bgra, {26, 51, 77, 255}, "Scene clear color") &&
        readback.CheckPixel(pixels, extent.width, 32, 32, bgra, {64, 128, 191, 255}, "UI opaque reference") &&
        readback.CheckPixel(pixels, extent.width, 96, 32, bgra, {140, 26, 38, 191}, "UI half alpha blend (OpenGL-compatible Alpha)") &&
        readback.CheckPixel(pixels, extent.width, 160, 32, bgra, {51, 102, 153, 255}, "Viewport texture sampled once");
    vkUnmapMemory(readback.Device, readback.Memory);
    return matches;
}

bool CheckVulkanMaterialFrame(Raven::VulkanSceneContext& context)
{
    Raven::VulkanSceneRHIDevice device(context);
    Raven::VulkanSceneCommandList commands(context);
    Raven::RHIShaderAssetManager shaders;
    const auto vertex = shaders.Load(
        "Raven/Assets/Shaders/Vulkan/SceneMaterial.vert.spv", Raven::RHIBackend::Vulkan);
    const auto fragment = shaders.Load(
        "Raven/Assets/Shaders/Vulkan/SceneMaterial.frag.spv", Raven::RHIBackend::Vulkan);
    Raven::RHIMaterialPipelines pipelines;
    std::vector<Raven::RHISceneDrawItem> items;
    if (Check(vertex != nullptr && fragment != nullptr, "load Vulkan Material shaders") == false ||
        BuildMaterialReference(device, vertex->GetBinary(), fragment->GetBinary(), vertex->GetBinary(),
            fragment->GetBinary(), Raven::RHISceneDrawItemBuilder::VulkanClipCorrection(), pipelines, items) == false)
    {
        return false;
    }
    std::vector<Raven::Ref<Raven::RHITexture>> textures;
    for (const auto& item : items)
    {
        textures.push_back(item.Material.Texture);
    }
    const auto extent = context.GetExtent();
    VulkanColorReadback readback(context.GetDevice());
    context.SetClearColor(MaterialReferenceClear.data());
    const auto count = static_cast<uint32_t>(items.size());
    const auto render = [&](uint32_t reserved)
    {
        return device.PrepareSceneTextures(textures, pipelines.LitOpaque) && device.PrepareSceneMaterialConstants(reserved) &&
            context.BeginFrame() == Raven::RHIFrameResult::Success &&
            Raven::RHISceneMeshRenderer::Draw(commands, pipelines.LitOpaque, pipelines.LitTransparent, items);
    };
    if (Check(readback.Init(context.GetDevice().GetPhysicalDeviceHandle(),
        static_cast<VkDeviceSize>(extent.width) * extent.height * 4u), "Vulkan Material readback") == false)
    {
        return false;
    }
    // 全Frame Slotを2回以上使い、予約件数の増加と領域の再利用でも同じ結果になることを確認します。
    for (uint32_t index = 0; index < 6u; ++index)
    {
        // Readback先は1つだけなので、GPU実行中のFrameと重ならない最後のFrameだけをコピーします。
        if (Check(render(count + index) &&
            (index < 5u || context.CopyColorToBuffer(readback.Buffer, readback.Size)) &&
            context.EndFrame() == Raven::RHIFrameResult::Success &&
            context.Present() != Raven::RHIFrameResult::FatalError, "draw Vulkan Material reference") == false)
        {
            return false;
        }
    }
    void* pMapped = nullptr;
    if (Check(context.GetDevice().WaitIdle() && vkMapMemory(readback.Device, readback.Memory, 0,
        readback.Size, 0, &pMapped) == VK_SUCCESS, "map Vulkan Material readback") == false)
    {
        return false;
    }
    auto* pPixels = static_cast<std::uint8_t*>(pMapped);
    if (context.GetColorFormat() == VK_FORMAT_B8G8R8A8_UNORM)
    {
        for (std::size_t offset = 0; offset < readback.Size; offset += 4u)
        {
            std::swap(pPixels[offset], pPixels[offset + 2u]);
        }
    }
    const bool matches = CheckMaterialReference(pPixels, extent.width, extent.height);
    vkUnmapMemory(readback.Device, readback.Memory);
    return matches;
}

bool TestVulkanColorOutput()
{
    if (TestVulkanSurfaceFormats() == false) { return false; }
    Raven::WindowSpecification specification("Vulkan Color Output Test", 320, 240, Raven::RHIBackend::Vulkan);
    auto mainWindow = Raven::Window::Create(specification);
    auto childWindow = Raven::Window::Create(specification);
    if (Check(mainWindow != nullptr && childWindow != nullptr, "Vulkan color Windows") == false) { return false; }
    Raven::VulkanSceneContext main;
    Raven::VulkanSceneContext child;
    if (Check(main.Init(*mainWindow), "Vulkan UNORM color Context") == false ||
        Check(main.GetSurfaceFormat() == main.GetColorFormat(), "Vulkan default native UNORM Surface") == false ||
        Check(CheckVulkanColorFrame(main), "Vulkan UNORM color bytes") == false ||
        Check(CheckVulkanMaterialFrame(main), "Vulkan Material reference") == false) { return false; }
    // Resizeで破棄したMaterial定数Bufferが、次のFrameで再生成されることを確認します。
    mainWindow->SetSize(360, 280);
    mainWindow->PollEvents();
    if (Check(main.Resize(mainWindow->GetFramebufferWidth(), mainWindow->GetFramebufferHeight()) &&
        CheckVulkanMaterialFrame(main), "Vulkan Material reference after Resize") == false) { return false; }
    if (Check(main.GetDevice().SupportsMutableSwapChainFormat(), "Vulkan mutable fallback capability required for this test") == false ||
        Check(child.Init(*childWindow, &main, VK_FORMAT_B8G8R8A8_SRGB), "Vulkan forced sRGB Surface fallback") == false ||
        Check(child.GetSurfaceFormat() == VK_FORMAT_B8G8R8A8_SRGB && child.GetColorFormat() == VK_FORMAT_B8G8R8A8_UNORM,
            "Vulkan sRGB native/UNORM attachment separation") == false ||
        Check(CheckVulkanColorFrame(child), "Vulkan sRGB fallback color bytes") == false) { return false; }
    // 再生成後もSurfaceの選択方針・View/RenderPass/Pipelineの形式が一致することを確認します。
    childWindow->SetSize(400, 300);
    childWindow->PollEvents();
    if (Check(child.Resize(childWindow->GetFramebufferWidth(), childWindow->GetFramebufferHeight()) &&
        child.GetSurfaceFormat() == VK_FORMAT_B8G8R8A8_SRGB && child.GetColorFormat() == VK_FORMAT_B8G8R8A8_UNORM &&
        CheckVulkanColorFrame(child), "Vulkan fallback color after Resize") == false) { return false; }
    std::cout << "[PASS] Vulkan UNORM/sRGB mutable output, clear/opaque/blend/Viewport readback and Resize\n";
    return true;
}

bool TestVulkanAuxiliaryWindows()
{
    Raven::WindowSpecification specification("Vulkan Auxiliary UI Test", 480, 320,
        Raven::RHIBackend::Vulkan);
    auto mainWindow = Raven::Window::Create(specification);
    auto auxiliary = Raven::Window::Create(specification);
    auto second = Raven::Window::Create(specification);
    if (Check(mainWindow != nullptr && auxiliary != nullptr && second != nullptr,
        "Vulkan test Windows") == false)
    {
        return false;
    }
    {
        Raven::VulkanSceneContext main;
        Raven::VulkanSceneContext child;
        if (Check(main.Init(*mainWindow), "Vulkan main Context") == false ||
            Check(child.Init(*auxiliary, &main), "Vulkan shared Context") == false ||
            Check(main.GetDevice().GetHandle() == child.GetDevice().GetHandle(),
                "Vulkan same Device") == false ||
            Check(main.GetDevice().GetGraphicsQueue() == child.GetDevice().GetGraphicsQueue(),
                "Vulkan same Queue") == false)
        {
            return false;
        }
        main.Shutdown();
        if (Check(child.BeginFrame() == Raven::RHIFrameResult::Success &&
            child.EndFrame() == Raven::RHIFrameResult::Success &&
            child.Present() != Raven::RHIFrameResult::FatalError,
            "Vulkan shared Instance survives source Shutdown") == false)
        {
            return false;
        }
    }
    Raven::VulkanSceneRuntime runtime;
    Raven::PipelineSpecification pipeline{};
    pipeline.Topology = Raven::PrimitiveTopology::Triangles;
    pipeline.Cull = Raven::CullMode::None;
    pipeline.DepthTest = true;
    pipeline.DepthWrite = true;
    Raven::RHIShaderAssetSpecification vertex{};
    vertex.VulkanPath = "Raven/Assets/Shaders/Vulkan/SceneTriangle.vert.spv";
    Raven::RHIShaderAssetSpecification fragment{};
    fragment.VulkanPath = "Raven/Assets/Shaders/Vulkan/SceneTriangle.frag.spv";
    if (Check(runtime.Init(*mainWindow, pipeline, vertex, fragment), "Vulkan Runtime Init") == false ||
        Check(runtime.CreateAuxiliaryUIWindow(*mainWindow) == false, "Vulkan rejects Main registration") == false ||
        Check(runtime.CreateAuxiliaryUIWindow(*second), "Vulkan second auxiliary") == false)
    {
        return false;
    }
    // Mainが書いたoff-screen Colorを、二つのSurfaceで共有してSamplingします。
    Raven::RHIOffscreenRenderTargetSpecification targetSpecification{};
    targetSpecification.Width = 64;
    targetSpecification.Height = 64;
    targetSpecification.ClearColor = { 1.0f, 0.0f, 0.0f, 1.0f };
    auto target = runtime.CreateOffscreenRenderTarget(targetSpecification);
    auto* context = static_cast<Raven::VulkanSceneContext*>(runtime.GetFrameLifecycle());
    if (Check(target != nullptr && context != nullptr, "Vulkan shared Viewport target") == false)
    {
        return false;
    }
    Raven::UIDrawList drawList;
    drawList.AddImage({ 0.0f, 0.0f }, { 128.0f, 128.0f },
        Raven::UITextureView::FromRHITexture(target->GetColorAttachment()));
    for (int cycle = 0; cycle < 3; ++cycle)
    {
        if (cycle > 0)
        {
            // 二つ目の補助が旧ColorのDescriptorを持ったまま、Main RenderPass/Targetを交換。
            // 次のPrepareで無効化済みImageViewを再利用せず、新しいColorへ切り替えます。
            if (Check(runtime.Resize(mainWindow->GetFramebufferWidth(), mainWindow->GetFramebufferHeight()),
                "Vulkan Main Resize with live auxiliary") == false)
            {
                return false;
            }
            target = runtime.CreateOffscreenRenderTarget(targetSpecification);
            if (Check(target != nullptr, "Vulkan replacement Viewport") == false)
            {
                return false;
            }
            drawList.Clear();
            drawList.AddImage({ 0.0f, 0.0f }, { 128.0f, 128.0f },
                Raven::UITextureView::FromRHITexture(target->GetColorAttachment()));
        }
        if (Check(runtime.CreateAuxiliaryUIWindow(*auxiliary), "Vulkan auxiliary registration") == false ||
            Check(runtime.CreateAuxiliaryUIWindow(*auxiliary) == false,
                "Vulkan duplicate registration rejected") == false)
        {
            return false;
        }
        int completed = 0;
        for (int frame = 0; frame < 10; ++frame)
        {
            if (frame == 2)
            {
                glfwSetWindowSize(static_cast<GLFWwindow*>(auxiliary->GetNativeWindow()),
                    640 + cycle * 16, 400 + cycle * 16);
                auxiliary->PollEvents();
            }
            if (Check(context->BeginFrame() == Raven::RHIFrameResult::Success &&
                context->BeginOffscreenRenderTarget(target, targetSpecification.ClearColor.data()) &&
                context->EndOffscreenRenderTarget(target) &&
                context->EndFrame() == Raven::RHIFrameResult::Success &&
                context->Present() != Raven::RHIFrameResult::FatalError,
                "Vulkan Main writes shared Viewport") == false)
            {
                return false;
            }
            const auto firstResult = runtime.RenderAuxiliaryUIWindow(*auxiliary, drawList);
            const auto secondResult = runtime.RenderAuxiliaryUIWindow(*second, drawList);
            if (Check(firstResult != Raven::RHIFrameResult::FatalError &&
                secondResult != Raven::RHIFrameResult::FatalError,
                "Vulkan shared Viewport Sampling/Resize") == false)
            {
                return false;
            }
            if (firstResult == Raven::RHIFrameResult::Success &&
                secondResult == Raven::RHIFrameResult::Success)
            {
                ++completed;
            }
        }
        if (Check(completed >= 3, "Vulkan completed auxiliary frames after Resize") == false)
        {
            return false;
        }
        runtime.DestroyAuxiliaryUIWindow(*auxiliary);
        runtime.DestroyAuxiliaryUIWindow(*auxiliary);
        if (Check(runtime.RenderAuxiliaryUIWindow(*auxiliary, drawList) ==
            Raven::RHIFrameResult::FatalError, "Vulkan closed auxiliary rejected") == false)
        {
            return false;
        }
    }
    runtime.Shutdown(); // 登録済みsecondと共有Texture/RenderPassもNative Windowより先に解放。
    std::cout << "[PASS] Vulkan auxiliary shared Viewport, Resize and Close (3 cycles)\n";
    return true;
}

namespace
{
using ParityPixels = std::vector<std::uint8_t>;

// API間ではPixel中心が辺上に重なる場合の微小丸め/充填規約が異なり得ます。
// 任意の1 Pixel幅を許すのではなく、共有Geometryの辺に中心がほぼ一致する点だけを区別します。
bool IsUIRasterBoundary(uint32_t x, uint32_t y, const Raven::UIRenderGeometry& geometry,
    const Raven::math::Vec2& logical, uint32_t width, uint32_t height)
{
    const double px = x + 0.5, py = y + 0.5;
    for (const auto& batch : geometry.Batches)
    {
        if (x < batch.Clip.X || y < batch.Clip.Y || x >= batch.Clip.X + batch.Clip.Width || y >= batch.Clip.Y + batch.Clip.Height)
        {
            continue;
        }
        for (uint32_t i = batch.FirstIndex; i < batch.FirstIndex + batch.IndexCount; i += 3u)
        {
            for (uint32_t edge = 0; edge < 3u; ++edge)
            {
                const auto& a = geometry.Vertices[geometry.Indices[i + edge]].Position;
                const auto& b = geometry.Vertices[geometry.Indices[i + (edge + 1u) % 3u]].Position;
                const double ax = static_cast<double>(a.x) * width / logical.x;
                const double ay = static_cast<double>(a.y) * height / logical.y;
                const double dx = static_cast<double>(b.x - a.x) * width / logical.x;
                const double dy = static_cast<double>(b.y - a.y) * height / logical.y;
                const double squared = dx * dx + dy * dy;
                const double projection = (px - ax) * dx + (py - ay) * dy;
                constexpr double pixelEpsilon = 0.0001;
                if (squared > 0.0 && projection >= 0.0 && projection <= squared &&
                    std::abs((px - ax) * dy - (py - ay) * dx) <= pixelEpsilon * std::sqrt(squared))
                {
                    return true;
                }
            }
        }
    }
    return false;
}

bool CompareUIReadback(const ParityPixels& reference, const ParityPixels& actual, const char* backend,
    const Raven::UIRenderGeometry& geometry, const Raven::math::Vec2& logical, uint32_t width, uint32_t height)
{
    if (reference.size() != actual.size()) { return Check(false, "UI parity image dimensions"); }
    std::size_t interiors = 0u, boundaries = 0u;
    int maximum = 0;
    for (std::size_t i = 0; i < reference.size(); i += 4u)
    {
        int delta = 0;
        for (std::size_t channel = 0; channel < 4u; ++channel)
        {
            delta = std::max(delta, std::abs(static_cast<int>(reference[i + channel]) - actual[i + channel]));
        }
        maximum = std::max(maximum, delta);
        if (delta > 3)
        {
            const uint32_t x = static_cast<uint32_t>(i / 4u % width);
            const uint32_t y = static_cast<uint32_t>(i / 4u / width);
            if (IsUIRasterBoundary(x, y, geometry, logical, width, height) == true)
            {
                ++boundaries;
            }
            else
            {
                if (interiors < 3u) { std::cout << "UI parity non-boundary difference " << x << ',' << y << " error=" << delta << '\n'; }
                ++interiors;
            }
        }
    }
    std::cout << "UI parity " << backend << " interior_pixels_over_3=" << interiors
        << " exact_edge_ties=" << boundaries << " max_error=" << maximum << '\n';
    return Check(interiors == 0u, "OpenGL/RHI RGBA parity except exact shared-geometry edge ties");
}

// Backendごとの画素を同じ描画で比較するための処理です。
// PrepareはFrame開始前、RecordPassesは描画先を開く前、Drawは比較する描画先へ記録します。
struct ParityDrawing
{
    std::function<bool(Raven::RHIDevice&)> Prepare;
    std::function<bool(Raven::RHISceneCommandList&)> RecordPasses;
    std::function<bool(Raven::RHISceneCommandList&)> Draw;
};

// drawingが参照するGPU Resourceは、drawingと一緒にContextより先に破棄します。
bool ReadVulkanFrame(ParityDrawing source, uint32_t width, uint32_t height, ParityPixels& pixels)
{
    Raven::WindowSpecification specification("Vulkan parity", width, height, Raven::RHIBackend::Vulkan);
    auto window = Raven::Window::Create(specification);
    Raven::VulkanSceneContext context;
    if (window == nullptr || context.Init(*window) == false) { return Check(false, "Vulkan parity Context"); }
    Raven::VulkanSceneRHIDevice device(context);
    Raven::VulkanSceneCommandList commands(context);
    const ParityDrawing drawing = std::move(source);
    const auto extent = context.GetExtent();
    VulkanColorReadback readback(context.GetDevice());
    if (extent.width != width || extent.height != height ||
        drawing.Prepare(device) == false ||
        readback.Init(context.GetDevice().GetPhysicalDeviceHandle(), static_cast<VkDeviceSize>(width) * height * 4u) == false ||
        context.BeginFrame() != Raven::RHIFrameResult::Success ||
        drawing.RecordPasses(commands) == false || drawing.Draw(commands) == false ||
        context.CopyColorToBuffer(readback.Buffer, readback.Size) == false ||
        context.EndFrame() != Raven::RHIFrameResult::Success || context.Present() == Raven::RHIFrameResult::FatalError ||
        context.GetDevice().WaitIdle() == false) { return Check(false, "Vulkan parity render/readback"); }
    void* mapped = nullptr;
    if (vkMapMemory(readback.Device, readback.Memory, 0, readback.Size, 0, &mapped) != VK_SUCCESS) { return false; }
    pixels.assign(static_cast<std::uint8_t*>(mapped), static_cast<std::uint8_t*>(mapped) + width * height * 4u);
    vkUnmapMemory(readback.Device, readback.Memory);
    if (context.GetColorFormat() == VK_FORMAT_B8G8R8A8_UNORM)
    {
        for (std::size_t i = 0; i < pixels.size(); i += 4u) { std::swap(pixels[i], pixels[i + 2u]); }
    }
    return true;
}

bool ReadDX12Frame(ParityDrawing source, uint32_t width, uint32_t height, ParityPixels& pixels)
{
    Raven::WindowSpecification specification("DX12 parity", width, height, Raven::RHIBackend::DirectX12);
    auto window = Raven::Window::Create(specification);
    Raven::DX12SceneContext context;
    if (window == nullptr || context.Init(*window) == false) { return Check(false, "DX12 parity Context"); }
    Raven::DX12SceneRHIDevice device(context);
    Raven::DX12SceneCommandList commands(context);
    const ParityDrawing drawing = std::move(source);
    Raven::RHIOffscreenRenderTargetSpecification targetSpecification{};
    targetSpecification.Width = width; targetSpecification.Height = height;
    targetSpecification.ClearColor = {0.0f, 0.0f, 0.0f, 1.0f};
    auto target = device.CreateOffscreenRenderTarget(targetSpecification);
    auto native = std::dynamic_pointer_cast<Raven::DX12OffscreenRenderTarget>(target);
    if (native == nullptr || drawing.Prepare(device) == false) { return Check(false, "DX12 parity prepare"); }
    auto* nativeDevice = context.GetNativeDevice();
    const auto description = native->GetColorResource()->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 size = 0;
    nativeDevice->GetCopyableFootprints(&description, 0, 1, 0, &footprint, nullptr, nullptr, &size);
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC buffer{};
    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; buffer.Width = size;
    buffer.Height = 1; buffer.DepthOrArraySize = 1; buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1; buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Microsoft::WRL::ComPtr<ID3D12Resource> readback;
    if (FAILED(nativeDevice->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback))) ||
        context.BeginFrame() != Raven::RHIFrameResult::Success || drawing.RecordPasses(commands) == false ||
        context.BeginOffscreenRenderTarget(target, targetSpecification.ClearColor.data()) == false ||
        drawing.Draw(commands) == false || context.EndOffscreenRenderTarget(target) == false)
    { return Check(false, "DX12 parity draw"); }
    // 計測専用Readback。既存公開native境界を借用し、Resourceを元のSampling状態へ戻します。
    // ContextのFrame Fenceが終わるまでreadback/target/drawingをこのStackで保持します。
    auto* cmd = context.GetActiveCommandList();
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = native->GetColorResource();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    cmd->ResourceBarrier(1, &barrier);
    D3D12_TEXTURE_COPY_LOCATION copySource{}, destination{};
    copySource.pResource = native->GetColorResource(); copySource.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    destination.pResource = readback.Get(); destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    destination.PlacedFootprint = footprint;
    cmd->CopyTextureRegion(&destination, 0, 0, 0, &copySource, nullptr);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    cmd->ResourceBarrier(1, &barrier);
    if (context.EndFrame() != Raven::RHIFrameResult::Success || context.Present() == Raven::RHIFrameResult::FatalError ||
        context.Resize(width, height) == false) { return Check(false, "DX12 parity Fence/Resize"); }
    // Resizeは旧FrameのFence完了を待つ既存契約なので、ここからCPUで読み取れます。
    void* mapped = nullptr;
    D3D12_RANGE range{0, static_cast<SIZE_T>(size)};
    if (FAILED(readback->Map(0, &range, &mapped))) { return false; }
    pixels.resize(static_cast<std::size_t>(width) * height * 4u);
    for (uint32_t y = 0; y < height; ++y)
    {
        std::memcpy(pixels.data() + static_cast<std::size_t>(y) * width * 4u,
            static_cast<std::uint8_t*>(mapped) + footprint.Offset + static_cast<std::size_t>(y) * footprint.Footprint.RowPitch, width * 4u);
    }
    D3D12_RANGE noWrites{0, 0}; readback->Unmap(0, &noWrites);
    return true;
}

// UIを描くための準備結果です。Shaderの読み込み先だけがBackendで異なります。
ParityDrawing MakeUIDrawing(const Raven::UIDrawList& list, const Raven::math::Vec2& logical,
    uint32_t width, uint32_t height)
{
    struct State
    {
        Raven::ExplicitUIRenderer Renderer;
        Raven::PreparedExplicitUI Prepared;
        Raven::Ref<Raven::RHIGraphicsPipeline> Pipeline;
        Raven::Ref<Raven::RHITexture> White;
    };
    const auto state = Raven::CreateRef<State>();
    ParityDrawing drawing;
    drawing.Prepare = [state, &list, logical, width, height](Raven::RHIDevice& device)
    {
        Raven::RHIShaderAssetManager shaders;
        Raven::RHIShaderAssetSpecification vs{}, fs{};
        vs.VulkanPath = "Raven/Assets/Shaders/Vulkan/UI.vert.spv";
        fs.VulkanPath = "Raven/Assets/Shaders/Vulkan/UI.frag.spv";
        vs.DirectX12Path = "Raven/Assets/Shaders/DirectX12/UI.vs.dxil";
        fs.DirectX12Path = "Raven/Assets/Shaders/DirectX12/UI.ps.dxil";
        if (device.GetBackend() == Raven::RHIBackend::DirectX12)
        {
            vs.EntryPoint = "VSMain";
            fs.EntryPoint = "PSMain";
        }
        const auto vertex = shaders.Load(vs, device.GetBackend());
        const auto fragment = shaders.Load(fs, device.GetBackend());
        if (vertex == nullptr || fragment == nullptr || Raven::ExplicitUIRenderer::CreatePipeline(device,
            vertex->GetBinary(), fragment->GetBinary(), state->Pipeline) == false)
        {
            return Check(false, "UI parity pipeline");
        }
        Raven::RHITextureSpecification textureSpecification{};
        textureSpecification.GenerateMips = false;
        const std::uint8_t white[] = {255, 255, 255, 255};
        state->White = device.CreateTexture(textureSpecification, white, sizeof(white));
        return state->Renderer.Prepare(device, list, logical, width, height, state->White, state->Pipeline, state->Prepared);
    };
    drawing.RecordPasses = [](Raven::RHISceneCommandList&) { return true; };
    drawing.Draw = [state](Raven::RHISceneCommandList& commands)
    {
        return state->Renderer.Draw(commands, state->Pipeline, state->Prepared);
    };
    return drawing;
}

Raven::Ref<Raven::RHIGraphicsPipeline> CreateComputeSmokeGraphics(Raven::RHIDevice& device)
{
    using namespace Raven;
    const bool dx12 = device.GetBackend() == RHIBackend::DirectX12;
    RHIGraphicsPipelineTarget target{};
    RHIGraphicsPipelineSpecification spec{};
    if (device.GetGraphicsPipelineTarget(target) == false ||
        RHIShaderBinaryLoader::LoadForBackend(dx12 ? "../Tests/x64/ComputeShaders/Smoke.vs.dxil"
            : "../Tests/x64/ComputeShaders/Smoke.vert.spv", device.GetBackend(), spec.VertexShader,
            dx12 ? "VSMain" : "main") == false ||
        RHIShaderBinaryLoader::LoadForBackend(dx12 ? "../Tests/x64/ComputeShaders/Smoke.ps.dxil"
            : "../Tests/x64/ComputeShaders/Smoke.frag.spv", device.GetBackend(), spec.FragmentShader,
            dx12 ? "PSMain" : "main") == false)
    {
        return nullptr;
    }
    spec.ColorFormat = target.ColorFormat;
    spec.DepthFormat = target.DepthFormat;
    spec.SampleCount = target.SampleCount;
    spec.Cull = CullMode::None;
    if (dx12)
    {
        // DX12 Scene PSOはBinding 0の宣言を要求します。入力属性はSV_VertexIDだけです。
        spec.VertexBindings = {{0, sizeof(float)}};
    }
    return device.CreateGraphicsPipeline(spec);
}

bool CheckVolumePixels(const std::uint8_t* pixels, std::size_t redChannel)
{
    for (int i = 0; i < 8; ++i)
    {
        if (std::abs(static_cast<int>(pixels[4 * i + redChannel]) - i * 255 / 8) > 1 ||
            pixels[4 * i + 3] != 255)
        {
            std::cerr << "[FAIL] volume texel " << i << " red=" << int(pixels[4 * i + redChannel]) << '\n';
            return false;
        }
    }
    return true;
}

bool CheckInstanceRows(const std::uint8_t* pPixels, std::size_t stride, std::size_t redChannel, std::uint32_t instances)
{
    for (std::uint32_t row = 0; row < instances; ++row)
    {
        if (pPixels[row * stride + 1] != 255 || CheckVolumePixels(pPixels + row * stride, redChannel) == false)
        {
            return false;
        }
    }
    return pPixels[instances * stride + 1] != 255;
}

class ComputeSmokeScene final : public Raven::Scene
{
public:
    Raven::Ref<Raven::RHIComputeResource> Volume;
};

using ComputeSmokeDraw = std::function<bool(const Raven::Ref<Raven::RHIComputeResource>&,
    const std::function<bool()>&, const std::function<bool()>&, std::uint32_t)>;

bool RunExplicitComputeSmoke(Raven::RHIDevice& device, const ComputeSmokeDraw& draw)
{
    using namespace Raven;
    const bool dx12 = device.GetBackend() == RHIBackend::DirectX12;
    RHIShaderBinary binary;
    if (Check(RHIShaderBinaryLoader::LoadForBackend(dx12 ? "../Tests/x64/ComputeShaders/Smoke.cs.dxil"
        : "../Tests/x64/ComputeShaders/Smoke.comp.spv", device.GetBackend(), binary,
        dx12 ? "CSMain" : "main"), "Compute shader artifact") == false)
    {
        return false;
    }
    auto encoder = device.CreateComputeCommandEncoder();
    if (Check(encoder != nullptr, "Compute-capable Graphics Queue") == false)
    {
        return false;
    }
    RHIComputePipelineSpecification spec;
    spec.LocalSize = {8, 1, 1};
    spec.Layout = {{0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::ReadWrite},
        {1, RHIComputeBindingType::StorageImage3D, RHIComputeAccess::Write},
        {2, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write}};
    if (dx12)
    {
        spec.DirectX12Bytecode.resize(binary.Code.size());
        std::memcpy(spec.DirectX12Bytecode.data(), binary.Code.data(), binary.Code.size());
    }
    else
    {
        spec.VulkanSpirv.resize(binary.Code.size() / sizeof(uint32_t));
        std::memcpy(spec.VulkanSpirv.data(), binary.Code.data(), binary.Code.size());
    }
    auto expected = ComputeSmoke::MakeInput();
    const auto caps = device.QueryComputeCapabilities();
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    const auto pipeline = resources->AcquirePipeline(spec);
    const auto buffer = encoder->CreateStorageBuffer(sizeof(expected), expected.data());
    const auto volume = encoder->CreateStorageImage3D({2, 2, 2});
    const auto secondVolume = encoder->CreateStorageImage3D({2, 2, 2});
    if (Check(pipeline != nullptr && buffer != nullptr && volume != nullptr &&
        secondVolume != nullptr, "Compute resources") == false)
    {
        return false;
    }
    SceneManager scenes;
    auto first = CreateScope<ComputeSmokeScene>();
    first->Volume = volume;
    scenes.SetScene(std::move(first));
    const auto switchScene = [&]()
    {
        // Present直後に旧Sceneの所有参照を破棄しても、Compute FrameがGPU参照を保持します。
        const auto previous = scenes.GetActiveSceneID();
        scenes.RequestSceneChange(CreateScope<ComputeSmokeScene>());
        return scenes.FlushPendingSceneChange() && scenes.GetActiveSceneID() != previous;
    };
    auto ticket = CreateRef<Ref<RHIComputeReadback>>();
    auto scratchTicket = CreateRef<Ref<RHIComputeReadback>>();
    auto scratch = CreateRef<Ref<RHIComputeResource>>();
    auto timestamp = CreateRef<Ref<RHIComputeTimestamp>>();
    auto requested = CreateRef<std::chrono::steady_clock::time_point>();
    auto cpuRecordUs = CreateRef<double>(0.0);
    const auto scratchBytes = resources->QueryScratchBytes(expected.size(), sizeof(expected[0]), 16);
    GPUComputeResources otherResources(device.CreateComputeCommandEncoder(), caps);
    const auto foreignScratch = otherResources.AcquireScratch(scratchBytes);
    if (Check(foreignScratch != nullptr, "Scratch on second Encoder") == false)
    {
        return false;
    }
    const auto record = [pipeline, buffer, volume, secondVolume, ticket, scratchTicket, scratch, resources, foreignScratch,
        timestamp, requested, cpuRecordUs](RHIComputeCommandEncoder& commands)
    {
        const RHIComputeBinding bindings[] = {{0, buffer}, {1, volume}, {2, *scratch}};
        // 同じ Binding を連続して使う場合に Descriptor を共有できることを検証する。
        // 最初の Image も後で描画するため、Barrier は直前の Binding 以外にも必要。
        const RHIComputeBinding nextBindings[] = {{0, buffer}, {1, secondVolume}, {2, *scratch}};
        const RHIComputeBinding foreignBindings[] = {{0, buffer}, {1, volume}, {2, foreignScratch}};
        if (commands.Dispatch(pipeline, bindings, {0, 1, 1}) == true ||
            commands.Dispatch(pipeline, foreignBindings, {3, 1, 1}) == true)
        {
            return false;
        }
        const bool isRecorded = commands.MeasureGpuWork([&](RHIComputeCommandEncoder& measured)
        {
            const auto start = std::chrono::steady_clock::now();
            const bool isDispatched = measured.Dispatch(pipeline, bindings, {3, 1, 1}) &&
                measured.Barrier(RHIComputeConsumer::Storage) &&
                measured.Dispatch(pipeline, bindings, {3, 1, 1}) &&
                measured.Barrier(RHIComputeConsumer::Storage) &&
                measured.Dispatch(pipeline, nextBindings, {3, 1, 1});
            *cpuRecordUs += std::chrono::duration<double, std::micro>(
                std::chrono::steady_clock::now() - start).count();
            return isDispatched;
        }, *timestamp);
        // コピーや描画用の状態遷移を除き、Compute の処理時間だけを計測する。
        if (isRecorded == false ||
            commands.Barrier(RHIComputeConsumer::TextureSampling) == false ||
            commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
        {
            return false;
        }
        *requested = std::chrono::steady_clock::now();
        *ticket = commands.RequestBufferReadback(buffer, 0, sizeof(ComputeSmoke::Values));
        *scratchTicket = commands.RequestBufferReadback(*scratch, 0, sizeof(ComputeSmoke::Values));
        std::vector<std::byte> pending;
        return *ticket != nullptr && *scratchTicket != nullptr &&
            (*ticket)->Poll(pending) == RHIComputeReadbackStatus::Pending && pending.empty() &&
            resources->RetireScratch(*scratch);
    };
    double totalNanoseconds = 0.0;
    double totalReadbackUs = 0.0;
    const RHIComputeResource* pFirstScratch = nullptr;
    for (int frame = 0; frame < 2; ++frame)
    {
        *scratch = resources->AcquireScratch(scratchBytes);
        if (Check(*scratch != nullptr && resources->AcquirePipeline(spec) == pipeline &&
            (frame == 0 || scratch->get() == pFirstScratch), "Explicit Scratch and Pipeline reused") == false)
        {
            return false;
        }
        pFirstScratch = scratch->get();
        if (encoder->QueueFrame(record) == false ||
            draw(volume, switchScene, [&] { return encoder->DrawInstanced(3, 1); }, 1) == false)
        {
            return Check(false, "Compute and Graphics frame");
        }
        std::vector<std::byte> bytes;
        if (Check(*ticket != nullptr && (*ticket)->Poll(bytes) == RHIComputeReadbackStatus::Ready &&
            bytes.size() == sizeof(expected), "Frame-complete Buffer Readback") == false)
        {
            return false;
        }
        double frameTime = 0.0;
        if (Check(*timestamp != nullptr && (*timestamp)->Poll(frameTime) == RHIComputeReadbackStatus::Ready,
            "Frame-complete GPU timestamp") == false)
        {
            return false;
        }
        totalNanoseconds += frameTime;
        totalReadbackUs += std::chrono::duration<double, std::micro>(
            std::chrono::steady_clock::now() - *requested).count();
        ComputeSmoke::ApplyReference(expected, 3);
        std::vector<std::byte> scratchBytesRead;
        if (Check((*scratchTicket)->Poll(scratchBytesRead) == RHIComputeReadbackStatus::Ready &&
            scratchBytesRead == bytes, "Scratch readback matches output buffer") == false)
        {
            return false;
        }
        if (Check(std::memcmp(bytes.data(), expected.data(), sizeof(expected)) == 0,
            "CPU reference array equality") == false)
        {
            return false;
        }
    }
    const auto stats = encoder->GetStatistics();
    std::cout << (dx12 ? "dx12" : "vulkan") << " compute gpuUs=" << totalNanoseconds / 1000.0
        << " cpuRecordUs=" << *cpuRecordUs
        << " readbackUs=" << totalReadbackUs << " dispatches=" << stats.Dispatches << " descriptorAllocations=" << stats.DescriptorAllocations
        << " descriptorReuses=" << stats.DescriptorReuses << " bufferBytes=" << stats.BufferBytes
        << " imageBytes=" << stats.ImageBytes << " readbackBytes=" << stats.ReadbackBytes << '\n';
    if (Check(stats.Dispatches == 6 && stats.DescriptorAllocations == 4 && stats.DescriptorReuses == 2 &&
        stats.Pipelines == 1 && stats.Buffers == 2 && stats.Images == 2 && stats.Readbacks == 4,
        "Compute resource and descriptor counters") == false)
    {
        return false;
    }
    RHIComputePipelineSpecification argumentsShader;
    RHIComputePipelineSpecification scanShader;
    RHIComputePipelineSpecification compactShader;
    auto arguments = CreateRef<GPUIndirectArguments>(resources, caps);
    auto compact = CreateRef<GPUStreamCompaction>(resources, caps);
    if (Check(LoadComputeTestShader(device.GetBackend(), "IndirectArguments", "IndirectArguments", argumentsShader) &&
        LoadComputeTestShader(device.GetBackend(), "Scan", "Scan-64", scanShader) &&
        LoadComputeTestShader(device.GetBackend(), "StreamCompaction", "StreamCompaction", compactShader) &&
        caps.SupportsIndirectDraw && arguments->Prepare(argumentsShader, 3, 64, 3) &&
        compact->Prepare(compactShader, scanShader, 3, 3, 64), "prepare Indirect Draw") == false)
    {
        return false;
    }
    const auto beforeDraw = encoder->GetStatistics().Readbacks;
    for (const auto sourceCount : {0u, 2u, 0xffffffffu})
    {
        const auto expectedInstances = std::min(sourceCount, 3u);
        std::array<std::uint32_t, 3> flags{};
        std::fill_n(flags.begin(), expectedInstances, 1u);
        const auto flagsBuffer = encoder->CreateStorageBuffer(sizeof(flags), flags.data());
        const auto invalid = sourceCount == 0xffffffffu ? encoder->CreateStorageBuffer(sizeof(sourceCount), &sourceCount) : nullptr;
        if (Check(flagsBuffer != nullptr && (sourceCount != 0xffffffffu || invalid != nullptr) && compact->PrepareScratch() &&
            encoder->QueueFrame([arguments, compact, flagsBuffer, invalid](RHIComputeCommandEncoder& commands)
            {
                return compact->Record(commands, flagsBuffer) &&
                    arguments->Record(commands, invalid != nullptr ? invalid : compact->GetWrittenCount());
            }) && draw(volume, switchScene, [&] { return arguments->Draw(*encoder); }, expectedInstances),
            "GPU-generated Draw count and covered rows") == false)
        {
            return false;
        }
    }
    return Check(encoder->GetStatistics().Readbacks == beforeDraw, "Draw uses no count readback");
}

bool TestVulkanComputeSmoke()
{
    using namespace Raven;
    auto window = Window::Create(WindowSpecification("Vulkan Compute", 64, 64, RHIBackend::Vulkan));
    VulkanSceneContext context;
    if (window == nullptr || context.Init(*window) == false)
    {
        return Check(false, "Vulkan Compute Context");
    }
    VulkanSceneRHIDevice device(context);
    return RunExplicitComputeSmoke(device, [&](const Ref<RHIComputeResource>& volume, const auto& switchScene,
        const std::function<bool()>& indirect, std::uint32_t instances)
    {
        const auto pipeline = std::dynamic_pointer_cast<VulkanGraphicsPipeline>(CreateComputeSmokeGraphics(device));
        const auto native = context.GetDevice().GetHandle();
        const auto extent = context.GetExtent();
        const auto view = GetVulkanComputeTexture(volume, native);
        VulkanColorReadback pixels(context.GetDevice());
        if (pipeline == nullptr || view == VK_NULL_HANDLE ||
            pixels.Init(context.GetDevice().GetPhysicalDeviceHandle(), VkDeviceSize(extent.width) * extent.height * 4) == false)
        {
            return false;
        }
        VkSampler sampler = VK_NULL_HANDLE;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        samplerInfo.magFilter = VK_FILTER_NEAREST;
        samplerInfo.minFilter = VK_FILTER_NEAREST;
        samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        VkDescriptorPoolSize count{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = 1;
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &count;
        const bool result = [&]()
        {
            if (vkCreateSampler(native, &samplerInfo, nullptr, &sampler) != VK_SUCCESS ||
                vkCreateDescriptorPool(native, &poolInfo, nullptr, &pool) != VK_SUCCESS)
            {
                return false;
            }
            const auto layout = pipeline->GetTextureSetLayout();
            VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            allocate.descriptorPool = pool;
            allocate.descriptorSetCount = 1;
            allocate.pSetLayouts = &layout;
            VkDescriptorSet set = VK_NULL_HANDLE;
            if (vkAllocateDescriptorSets(native, &allocate, &set) != VK_SUCCESS)
            {
                return false;
            }
            VkDescriptorImageInfo image{sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet = set;
            write.descriptorCount = 1;
            write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.pImageInfo = &image;
            vkUpdateDescriptorSets(native, 1, &write, 0, nullptr);
            if (context.BeginFrame() != RHIFrameResult::Success || context.BindGraphicsPipeline(pipeline) == false)
            {
                return false;
            }
            const auto commands = context.GetActiveCommandBuffer();
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->GetLayout(), 0, 1, &set, 0, nullptr);
            if (indirect() == false)
            {
                return false;
            }
            if (context.CopyColorToBuffer(pixels.Buffer, pixels.Size) == false ||
                context.EndFrame() != RHIFrameResult::Success || context.Present() == RHIFrameResult::FatalError ||
                switchScene() == false ||
                context.GetDevice().WaitIdle() == false)
            {
                return false;
            }
            void* mapped = nullptr;
            if (vkMapMemory(native, pixels.Memory, 0, pixels.Size, 0, &mapped) != VK_SUCCESS)
            {
                return false;
            }
            const auto format = context.GetColorFormat();
            const bool passed = CheckInstanceRows(static_cast<std::uint8_t*>(mapped),
                static_cast<std::size_t>(extent.width) * 4, format == VK_FORMAT_B8G8R8A8_UNORM ? 2 : 0, instances);
            vkUnmapMemory(native, pixels.Memory);
            return passed;
        }();
        context.GetDevice().WaitIdle();
        vkDestroyDescriptorPool(native, pool, nullptr);
        vkDestroySampler(native, sampler, nullptr);
        return result && context.Resize(400, 300) && context.BeginFrame() == RHIFrameResult::Success &&
            context.EndFrame() == RHIFrameResult::Success && context.Present() != RHIFrameResult::FatalError;
    });
}

bool TestDX12ComputeSmoke()
{
    using namespace Raven;
    auto window = Window::Create(WindowSpecification("DX12 Compute", 64, 64, RHIBackend::DirectX12));
    DX12SceneContext context;
    if (window == nullptr || context.Init(*window) == false)
    {
        return Check(false, "DX12 Compute Context");
    }
    DX12SceneRHIDevice device(context);
    return RunExplicitComputeSmoke(device, [&](const Ref<RHIComputeResource>& volume, const auto& switchScene,
        const std::function<bool()>& indirect, std::uint32_t instances)
    {
        using Microsoft::WRL::ComPtr;
        const auto pipeline = std::dynamic_pointer_cast<DX12SceneGraphicsPipeline>(CreateComputeSmokeGraphics(device));
        RHIOffscreenRenderTargetSpecification targetSpec{};
        targetSpec.Width = 64;
        targetSpec.Height = 64;
        const auto target = std::dynamic_pointer_cast<DX12OffscreenRenderTarget>(device.CreateOffscreenRenderTarget(targetSpec));
        auto* native = context.GetNativeDevice();
        auto* texture = GetDX12ComputeTexture(volume, native);
        if (pipeline == nullptr || target == nullptr || texture == nullptr)
        {
            return false;
        }
        ComPtr<ID3D12DescriptorHeap> table;
        D3D12_DESCRIPTOR_HEAP_DESC tableInfo{};
        tableInfo.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        tableInfo.NumDescriptors = 1;
        tableInfo.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(native->CreateDescriptorHeap(&tableInfo, IID_PPV_ARGS(&table))))
        {
            return false;
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture3D.MipLevels = 1;
        native->CreateShaderResourceView(texture, &srv, table->GetCPUDescriptorHandleForHeapStart());
        const auto color = target->GetColorResource()->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT64 size = 0;
        native->GetCopyableFootprints(&color, 0, 1, 0, &footprint, nullptr, nullptr, &size);
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = size;
        buffer.Height = 1;
        buffer.DepthOrArraySize = 1;
        buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> pixels;
        if (FAILED(native->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&pixels))))
        {
            return false;
        }
        const bool result = [&]()
        {
            if (context.BeginFrame() != RHIFrameResult::Success ||
                context.BeginOffscreenRenderTarget(target, targetSpec.ClearColor.data()) == false ||
                context.BindGraphicsPipeline(pipeline->GetNativePipeline(), pipeline->GetNativeRootSignature()) == false)
            {
                return false;
            }
            auto* commands = context.GetActiveCommandList();
            ID3D12DescriptorHeap* tables[] = {table.Get()};
            commands->SetDescriptorHeaps(1, tables);
            commands->SetGraphicsRootDescriptorTable(2, table->GetGPUDescriptorHandleForHeapStart());
            commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            if (indirect() == false)
            {
                return false;
            }
            if (context.EndOffscreenRenderTarget(target) == false)
            {
                return false;
            }
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition = {target->GetColorResource(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE};
            commands->ResourceBarrier(1, &barrier);
            D3D12_TEXTURE_COPY_LOCATION source{}, destination{};
            source.pResource = target->GetColorResource();
            source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.pResource = pixels.Get();
            destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            destination.PlacedFootprint = footprint;
            commands->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
            commands->ResourceBarrier(1, &barrier);
            if (context.EndFrame() != RHIFrameResult::Success || context.Present() == RHIFrameResult::FatalError ||
                switchScene() == false || context.Resize(400, 300) == false)
            {
                return false;
            }
            void* mapped = nullptr;
            const D3D12_RANGE read{0, static_cast<SIZE_T>(size)};
            if (FAILED(pixels->Map(0, &read, &mapped)))
            {
                return false;
            }
            const bool passed = CheckInstanceRows(static_cast<std::uint8_t*>(mapped) + footprint.Offset,
                footprint.Footprint.RowPitch, 0, instances);
            const D3D12_RANGE written{0, 0};
            pixels->Unmap(0, &written);
            return passed;
        }();
        if (result == false)
        {
            context.Shutdown();
        }
        return result && context.BeginFrame() == RHIFrameResult::Success &&
            context.EndFrame() == RHIFrameResult::Success && context.Present() != RHIFrameResult::FatalError;
    });
}

bool TestUIGeometryParity()
{
    if (glfwInit() == GLFW_FALSE) { return false; }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto window = std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)>(
        glfwCreateWindow(320, 240, "M5 OpenGL parity", nullptr, nullptr), glfwDestroyWindow);
    if (window == nullptr) { return false; }
    glfwMakeContextCurrent(window.get());
    if (gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) == 0 ||
        Raven::RenderCommand::TryInit(Raven::RHIBackend::OpenGL) == false) { return false; }
    Raven::OpenGLContext context(window.get());
    context.Init();
    // FontのCPU Pixelを同一Assetとして各Backendへ渡し、Rasterizer差を比較から除きます。
    Raven::UIFontAtlas font;
    Raven::UIFontAtlasBuildOptions fontOptions;
    fontOptions.PixelHeight = 18.0f; fontOptions.AtlasWidth = 128u; fontOptions.AtlasHeight = 128u;
    std::string fontPath = "C:/Windows/Fonts/arial.ttf";
#if defined(_MSC_VER)
    char* configuredFont = nullptr;
    size_t configuredLength = 0u;
    if (_dupenv_s(&configuredFont, &configuredLength, "RAVEN_UI_TEST_FONT") == 0 && configuredFont != nullptr && configuredFont[0] != '\0')
    {
        fontPath = configuredFont;
    }
    std::free(configuredFont);
#else
    const char* configuredFont = std::getenv("RAVEN_UI_TEST_FONT");
    if (configuredFont != nullptr && configuredFont[0] != '\0')
    {
        fontPath = configuredFont;
    }
#endif
    Raven::SetRHIBackend(Raven::RHIBackend::Vulkan);
    const bool built = Raven::UIFontAtlasBuilder::BuildFromFile(fontPath,
        {'M', '5', ' ', 'C', 'l', 'i', 'p'}, fontOptions, font);
    Raven::SetRHIBackend(Raven::RHIBackend::OpenGL);
    if (Check(built && font.GetTexture()->FinalizeRuntimeTexture(), "UI parity real Font Atlas") == false) { return false; }
    Raven::UIDrawList list;
    list.AddRect({4.0f, 4.0f}, {100.0f, 32.0f}, {1.0f, 0.0f, 0.0f, 0.5f});
    list.AddRect({20.0f, 10.0f}, {120.0f, 38.0f}, {0.0f, 1.0f, 0.0f, 0.5f});
    list.ApplyClip(0u, Raven::UIClipRect::FromRect({{8.2f, 6.3f}, {105.1f, 35.1f}}));
    const std::size_t textStart = list.GetCommandCount();
    font.AppendText(list, "M5 Clip", {6.0f, 57.0f}, 20.0f);
    if (Check(list.GetCommandCount() > textStart + 3u, "parity emits real glyph quads") == false) { return false; }
    Raven::UISvg svg;
    if (Check(svg.LoadFromFile("Raven/Assets/Svg/AnimatedRect.svg"), "parity loads SVG subset") == false) { return false; }
    svg.Stop(); svg.SetPosition({0.0f, 64.0f}); svg.SetSize({150.0f, 56.0f}); svg.BuildDrawList(list);
    if (Check(list.GetCommandCount() > textStart + 10u, "parity emits SVG geometry") == false) { return false; }
    struct Case { uint32_t Width; uint32_t Height; float Scale; };
    for (const Case test : {Case{320, 240, 1.0f}, Case{400, 300, 1.25f}, Case{320, 240, 2.0f}})
    {
        glfwMakeContextCurrent(window.get());
        // Window生成がLegacy Factory用Backendを切り替えるため、比較の各GL入力で明示復帰します。
        Raven::SetRHIBackend(Raven::RHIBackend::OpenGL);
        glfwSetWindowSize(window.get(), test.Width, test.Height); glfwPollEvents();
        const Raven::math::Vec2 logical(static_cast<float>(test.Width) / test.Scale, static_cast<float>(test.Height) / test.Scale);
        ParityPixels bottom(static_cast<std::size_t>(test.Width) * test.Height * 4u), reference(bottom.size());
        glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, test.Width, test.Height);
        OpenGLWindowFrame frame(window.get());
        if (Check(frame.Begin(), "begin the parity reference frame") == false) { return false; }
        glDisable(GL_SCISSOR_TEST); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
        {
            Raven::OpenGLUIRenderer renderer;
            renderer.Render(list, logical, {static_cast<float>(test.Width), static_cast<float>(test.Height)});
        }
        glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadBuffer(GL_BACK);
        glReadPixels(0, 0, test.Width, test.Height, GL_RGBA, GL_UNSIGNED_BYTE, bottom.data());
        for (uint32_t y = 0; y < test.Height; ++y)
        {
            std::memcpy(reference.data() + static_cast<std::size_t>(y) * test.Width * 4u,
                bottom.data() + static_cast<std::size_t>(test.Height - y - 1u) * test.Width * 4u, test.Width * 4u);
        }
        if (Check(frame.End(), "present the parity reference frame") == false) { return false; }
        const auto nonzero = std::count_if(reference.begin(), reference.end(), [](std::uint8_t value) { return value != 0u && value != 255u; });
        if (Check(nonzero > 1000, "parity reference contains rendered content") == false) { return false; }
        Raven::UIRenderGeometry geometry;
        if (Raven::UIGeometryBuilder::Build(list, logical, test.Width, test.Height, geometry) == false) { return false; }
        ParityPixels vulkan, dx12;
        if (ReadVulkanFrame(MakeUIDrawing(list, logical, test.Width, test.Height), test.Width, test.Height, vulkan) == false ||
            CompareUIReadback(reference, vulkan, "Vulkan", geometry, logical, test.Width, test.Height) == false ||
            ReadDX12Frame(MakeUIDrawing(list, logical, test.Width, test.Height), test.Width, test.Height, dx12) == false ||
            CompareUIReadback(reference, dx12, "DX12", geometry, logical, test.Width, test.Height) == false) { return false; }
        std::cout << "[PASS] M5 Text/SVG/alpha/Clip UI parity scale=" << test.Scale << " pixels=" << test.Width << 'x' << test.Height << '\n';
    }
    return true;
}

// 途中の値を持つTargetへの加算、2枚のTexture、GPU時間、記録順序の拒否を、OpenGLで値まで確認します。
bool TestOpenGLScreenPass(GLFWwindow* pWindow)
{
    struct ParticleVertex
    {
        Raven::math::Vec3 Center;
        Raven::math::Vec2 Corner;
    };
    constexpr std::uint32_t size = 16u;
    constexpr float radius = 0.5f;
    CommandTestWindow window(pWindow);
    Raven::OpenGLRHIDevice device;
    Raven::OpenGLSceneFrameLifecycle frame(window);
    Raven::OpenGLSceneCommandList commands(frame, device);
    const auto createTarget = [&device](Raven::RHITextureFormat format)
    {
        Raven::RHIOffscreenRenderTargetSpecification specification{};
        specification.Width = size;
        specification.Height = size;
        specification.ColorFormat = format;
        specification.EnableDepth = false;
        return device.CreateOffscreenRenderTarget(specification);
    };
    const auto thickness = createTarget(Raven::RHITextureFormat::R16F);
    const auto smooth = createTarget(Raven::RHITextureFormat::R32F);

    Raven::RHIOffscreenRenderTargetSpecification unsupported{};
    unsupported.Width = size;
    unsupported.Height = size;
    unsupported.ColorFormat = Raven::RHITextureFormat::R32F;
    const bool isFloatSupported = device.SupportsOffscreenRenderTarget(unsupported);
    unsupported.EnableEntityPicking = true;
    const bool isPickingRejected = device.SupportsOffscreenRenderTarget(unsupported) == false;
    unsupported.EnableEntityPicking = false;
    unsupported.Width = 0u;
    if (Check(thickness != nullptr && smooth != nullptr && isFloatSupported && isPickingRejected &&
        device.SupportsOffscreenRenderTarget(unsupported) == false, "OpenGL float offscreen targets") == false)
    {
        return false;
    }

    Raven::RHIShaderAssetManager shaders;
    const auto load = [&shaders](const char* pPath) { return shaders.Load(pPath, Raven::RHIBackend::OpenGL); };
    const auto particleVertex = load("Raven/Assets/Shaders/Vertex/FluidSurfaceParticle.vert");
    const auto screenVertex = load("Raven/Assets/Shaders/Vertex/FluidSurfaceScreen.vert");
    const auto thicknessFragment = load("Raven/Assets/Shaders/Fragment/FluidSurfaceThickness.frag");
    const auto smoothFragment = load("Raven/Assets/Shaders/Fragment/FluidSurfaceSmooth.frag");
    if (Check(particleVertex != nullptr && screenVertex != nullptr && thicknessFragment != nullptr &&
        smoothFragment != nullptr, "load water surface GLSL") == false)
    {
        return false;
    }
    Raven::RHIGraphicsPipelineSpecification additive{};
    additive.VertexShader = particleVertex->GetBinary();
    additive.FragmentShader = thicknessFragment->GetBinary();
    additive.BindingLayout = Raven::RHIGraphicsBindingLayout::ScreenPass;
    additive.VertexBindings = { { 0u, static_cast<std::uint32_t>(sizeof(ParticleVertex)) } };
    additive.VertexAttributes = {
        { 0u, 0u, Raven::ShaderDataType::Float3, static_cast<std::uint32_t>(offsetof(ParticleVertex, Center)) },
        { 2u, 0u, Raven::ShaderDataType::Float2, static_cast<std::uint32_t>(offsetof(ParticleVertex, Corner)) }
    };
    additive.ColorFormat = Raven::RHIColorFormat::R16Float;
    additive.Cull = Raven::CullMode::None;
    additive.DepthTest = false;
    additive.DepthWrite = false;
    additive.Blend = true;
    additive.BlendMode = Raven::RHIBlendMode::Additive;
    Raven::RHIGraphicsPipelineSpecification screen{};
    screen.VertexShader = screenVertex->GetBinary();
    screen.FragmentShader = smoothFragment->GetBinary();
    screen.BindingLayout = Raven::RHIGraphicsBindingLayout::ScreenPass;
    screen.ColorFormat = Raven::RHIColorFormat::R32Float;
    screen.Cull = Raven::CullMode::None;
    screen.DepthTest = false;
    screen.DepthWrite = false;
    const auto additivePipeline = device.CreateGraphicsPipeline(additive);
    const auto screenPipeline = device.CreateGraphicsPipeline(screen);

    // 同じ位置に重ねた3個です。中心の厚みは直径の3倍になります。
    std::vector<ParticleVertex> vertices;
    std::vector<std::uint32_t> indices;
    for (std::uint32_t particle = 0u; particle < 3u; ++particle)
    {
        for (const Raven::math::Vec2& corner : { Raven::math::Vec2{ -1.0f, -1.0f }, Raven::math::Vec2{ 1.0f, -1.0f },
            Raven::math::Vec2{ 1.0f, 1.0f }, Raven::math::Vec2{ -1.0f, 1.0f } })
        {
            vertices.push_back({ { 0.0f, 0.0f, -1.0f }, corner });
        }
        for (const std::uint32_t corner : { 0u, 1u, 2u, 0u, 2u, 3u })
        {
            indices.push_back(particle * 4u + corner);
        }
    }
    Raven::RHIBufferSpecification bufferSpecification{};
    bufferSpecification.Size = vertices.size() * sizeof(ParticleVertex);
    bufferSpecification.Usage = Raven::RHIBufferUsage::Vertex;
    const auto vertexBuffer = device.CreateBuffer(bufferSpecification, vertices.data());
    bufferSpecification.Size = indices.size() * sizeof(std::uint32_t);
    bufferSpecification.Usage = Raven::RHIBufferUsage::Index;
    const auto indexBuffer = device.CreateBuffer(bufferSpecification, indices.data());
    if (Check(additivePipeline != nullptr && screenPipeline != nullptr && vertexBuffer != nullptr &&
        indexBuffer != nullptr, "OpenGL screen pass resources") == false)
    {
        return false;
    }
    Raven::RHIScreenPassConstants constants{};
    constants[0] = 1.0f;
    constants[1] = 1.0f;
    constants[2] = -1.0f;
    constants[4] = radius;
    constants[5] = radius * 4.0f;

    using RHIFrameResult = Raven::RHIFrameResult;
    const float clear[4]{};
    Raven::Ref<Raven::RHIComputeTimestamp> timestamp;
    const bool isDrawn = frame.BeginFrame() == RHIFrameResult::Success && commands.BeginOffscreenSequence() &&
        commands.MeasureGpuTime([&](Raven::RHISceneCommandList& target)
        {
            return target.BeginOffscreenRenderTarget(thickness, clear) && target.BindPipeline(additivePipeline) &&
                target.BindScreenPass(nullptr, nullptr, constants) &&
                target.DrawIndexed(vertexBuffer, indexBuffer, static_cast<std::uint32_t>(indices.size())) &&
                target.EndOffscreenRenderTarget(thickness) &&
                target.BeginOffscreenRenderTarget(smooth, clear) && target.BindPipeline(screenPipeline) &&
                target.BindScreenPass(thickness->GetColorAttachment(), nullptr, constants) && target.Draw(3u) &&
                target.EndOffscreenRenderTarget(smooth);
        }, timestamp) &&
        commands.EndOffscreenSequence() && frame.EndFrame() == RHIFrameResult::Success &&
        frame.Present() == RHIFrameResult::Success;
    const auto readCenter = [](const Raven::Ref<Raven::RHIOffscreenRenderTarget>& target)
    {
        std::array<float, size * size> values{};
        const auto texture = std::dynamic_pointer_cast<Raven::OpenGLRHITexture>(target->GetColorAttachment());
        glBindTexture(GL_TEXTURE_2D, texture->GetRendererID());
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RED, GL_FLOAT, values.data());
        glBindTexture(GL_TEXTURE_2D, 0);
        return values[size / 2u * size + size / 2u];
    };
    // 中心に最も近い画素は、中心から半画素ずれています。
    const float offset = 1.0f / static_cast<float>(size) / radius;
    const float expected = 3.0f * 2.0f * radius * std::sqrt(1.0f - 2.0f * offset * offset);
    if (Check(isDrawn && std::abs(readCenter(thickness) - expected) < 0.01f, "additive R16F values above one") == false ||
        Check(std::isfinite(readCenter(smooth)), "R32F screen pass reads the previous pass") == false)
    {
        return false;
    }
    double nanoseconds = -1.0;
    glFinish();
    if (Check(timestamp != nullptr && timestamp->Poll(nanoseconds) == Raven::RHIComputeReadbackStatus::Ready &&
        nanoseconds >= 0.0, "OpenGL GPU time without waiting in the frame") == false)
    {
        return false;
    }

    // 契約に反する記録は失敗させ、そのFrameを表示しません。次のFrameは通常どおり描けます。
    const auto rejects = [&](const std::function<bool()>& record)
    {
        const bool isRejected = frame.BeginFrame() == RHIFrameResult::Success && record() == false;
        return frame.EndFrame() == RHIFrameResult::FatalError && isRejected;
    };
    return Check(rejects([&]()
        {
            return commands.BeginOffscreenRenderTarget(thickness, clear) && commands.BindPipeline(additivePipeline) &&
                commands.BindScreenPass(thickness->GetColorAttachment(), nullptr, constants);
        }), "reject reading the active target") &&
        Check(rejects([&]()
        {
            return commands.BeginOffscreenRenderTarget(smooth, clear) && commands.BindPipeline(screenPipeline) &&
                commands.Draw(3u);
        }), "reject drawing without screen pass inputs") &&
        Check(rejects([&]()
        {
            return commands.BeginOffscreenRenderTarget(thickness, clear) && commands.BindPipeline(additivePipeline) &&
                commands.BindScreenPass(nullptr, nullptr, constants) && commands.Draw(3u);
        }), "reject vertexless drawing with a vertex layout") &&
        Check(rejects([&]() { return commands.EndOffscreenSequence(); }), "reject an unopened sequence") &&
        Check(rejects([&]() { return commands.BeginOffscreenSequence() && commands.BeginOffscreenSequence(); }),
            "reject a nested sequence") &&
        Check(frame.BeginFrame() == RHIFrameResult::Success && commands.BeginOffscreenSequence() &&
            commands.EndOffscreenSequence() && frame.EndFrame() == RHIFrameResult::Success &&
            frame.Present() == RHIFrameResult::Success, "recover after rejected screen passes");
}

// 水面1枚を、全Backendが同じ粒子とCameraから描くための準備です。
ParityDrawing MakeSurfaceDrawing(uint32_t width, uint32_t height)
{
    struct State
    {
        Raven::ph::FluidSurfaceRenderer Surface{ 0.12f };
        std::vector<Raven::Ref<Raven::RHISceneEffectFrame>> Effects;
    };
    struct FixedCamera final : Raven::Camera
    {
        const Raven::math::Mat4& GetViewMatrix() const override { return View; }
        const Raven::math::Mat4& GetProjectionMatrix() const override { return Projection; }
        Raven::math::Mat4 View = Raven::math::Mat4::Identity();
        Raven::math::Mat4 Projection = Raven::math::Mat4::Identity();
    };
    const auto state = Raven::CreateRef<State>();
    ParityDrawing drawing;
    drawing.Prepare = [state, width, height](Raven::RHIDevice& device)
    {
        FixedCamera camera;
        camera.View = Raven::math::Mat4::LookAt({ 0.0f, 0.8f, 3.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f });
        camera.Projection = Raven::math::Mat4::Perspective(
            0.8f, static_cast<float>(width) / static_cast<float>(height), 0.1f, 20.0f);
        std::vector<Raven::ph::FluidParticle> particles;
        for (int layer = 0; layer < 3; ++layer)
        {
            for (int row = 0; row < 6; ++row)
            {
                for (int column = 0; column < 10 - row; ++column)
                {
                    Raven::ph::FluidParticle particle;
                    particle.Position = { -0.7f + 0.15f * static_cast<float>(column),
                        -0.5f + 0.15f * static_cast<float>(row), 0.15f * static_cast<float>(layer) };
                    particles.push_back(particle);
                }
            }
        }
        const Raven::RHIViewport previous = Raven::Renderer::GetFrameViewport();
        Raven::Renderer::SetFrameViewport(width, height);
        Raven::Renderer::BeginScene(camera);
        state->Surface.Submit(particles, camera.View, camera.Projection);
        Raven::Renderer::EndScene();
        state->Effects = Raven::Renderer::PrepareRHISceneEffects(device);
        Raven::Renderer::BeginScene();
        Raven::Renderer::SetFrameViewport(previous.Width, previous.Height);
        return Check(state->Effects.size() == 1u && state->Surface.GetState() == Raven::ph::FluidSurfaceState::Ready,
            "water surface resources");
    };
    drawing.RecordPasses = [state](Raven::RHISceneCommandList& commands)
    {
        return Raven::Renderer::RecordRHISceneEffectPasses(commands, state->Effects);
    };
    drawing.Draw = [state](Raven::RHISceneCommandList& commands)
    {
        return Raven::Renderer::RecordRHISceneEffectComposites(commands, state->Effects);
    };
    return drawing;
}

bool ReadOpenGLFrame(GLFWwindow* pWindow, const ParityDrawing& drawing, uint32_t width, uint32_t height, ParityPixels& pixels)
{
    glfwMakeContextCurrent(pWindow);
    glfwSetWindowSize(pWindow, static_cast<int>(width), static_cast<int>(height));
    // Window Managerが寸法を反映するまで待ちます。
    for (int attempt = 0; attempt < 50; ++attempt)
    {
        int currentWidth = 0;
        int currentHeight = 0;
        glfwGetFramebufferSize(pWindow, &currentWidth, &currentHeight);
        if (currentWidth == static_cast<int>(width) && currentHeight == static_cast<int>(height))
        {
            break;
        }
        glfwWaitEventsTimeout(0.02);
    }
    glfwSwapBuffers(pWindow);
    CommandTestWindow window(pWindow);
    Raven::OpenGLRHIDevice device;
    Raven::OpenGLSceneFrameLifecycle frame(window);
    Raven::OpenGLSceneCommandList commands(frame, device);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    ParityPixels bottom(static_cast<std::size_t>(width) * height * 4u);
    if (window.GetWidth() != width || window.GetHeight() != height || drawing.Prepare(device) == false ||
        frame.BeginFrame() != Raven::RHIFrameResult::Success)
    {
        return Check(false, "OpenGL parity prepare");
    }
    glDepthMask(GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (drawing.RecordPasses(commands) == false || drawing.Draw(commands) == false ||
        frame.EndFrame() != Raven::RHIFrameResult::Success)
    {
        return Check(false, "OpenGL parity draw");
    }
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height), GL_RGBA, GL_UNSIGNED_BYTE, bottom.data());
    pixels.resize(bottom.size());
    for (uint32_t y = 0; y < height; ++y)
    {
        std::memcpy(pixels.data() + static_cast<std::size_t>(y) * width * 4u,
            bottom.data() + static_cast<std::size_t>(height - y - 1u) * width * 4u, width * 4u);
    }
    return frame.Present() == Raven::RHIFrameResult::Success;
}

// 粒子の縁は中心が辺上に重なる画素の扱いがAPIで異なるため、ごく一部の画素だけ大きな差を許します。
bool CompareSurface(const ParityPixels& reference, const ParityPixels& actual, const char* pBackend)
{
    if (reference.size() != actual.size())
    {
        return Check(false, "water surface image dimensions");
    }
    std::size_t water = 0u;
    std::size_t different = 0u;
    int maximum = 0;
    for (std::size_t index = 0; index < reference.size(); index += 4u)
    {
        int delta = 0;
        // Alphaは表示へ影響しないため、描く色だけを比べます。
        for (std::size_t channel = 0; channel < 3u; ++channel)
        {
            delta = std::max(delta, std::abs(static_cast<int>(reference[index + channel]) - actual[index + channel]));
        }
        water += reference[index + 2u] > 20u ? 1u : 0u;
        different += delta > 3 ? 1u : 0u;
        maximum = std::max(maximum, delta);
    }
    std::cout << "Water surface parity " << pBackend << " water_pixels=" << water << " pixels_over_3=" << different
        << " max_error=" << maximum << '\n';
    return Check(water > 5000u && different * 1000u <= water, "water surface matches OpenGL");
}

bool TestFluidSurfaceParity(bool includeOtherBackends)
{
    if (glfwInit() == GLFW_FALSE)
    {
        return false;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    const auto window = std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)>(
        glfwCreateWindow(320, 240, "OpenGL water surface", nullptr, nullptr), glfwDestroyWindow);
    if (window == nullptr)
    {
        return Check(false, "OpenGL water surface window");
    }
    glfwMakeContextCurrent(window.get());
    if (gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) == 0 ||
        Raven::RenderCommand::TryInit(Raven::RHIBackend::OpenGL) == false)
    {
        return Check(false, "OpenGL water surface context");
    }
    Raven::OpenGLContext context(window.get());
    context.Init();
    if (TestOpenGLScreenPass(window.get()) == false)
    {
        return false;
    }
    // 2つ目は途中の画像の高さが上限を超え、Viewより小さい画像から合成する寸法です。
    for (const auto& [width, height] : { std::pair{ 320u, 240u }, std::pair{ 640u, 600u } })
    {
        ParityPixels reference;
        if (ReadOpenGLFrame(window.get(), MakeSurfaceDrawing(width, height), width, height, reference) == false ||
            CompareSurface(reference, reference, "OpenGL") == false)
        {
            return false;
        }
        if (includeOtherBackends == false)
        {
            continue;
        }
        ParityPixels vulkan;
        ParityPixels dx12;
        const bool matches = ReadVulkanFrame(MakeSurfaceDrawing(width, height), width, height, vulkan) &&
            CompareSurface(reference, vulkan, "Vulkan") &&
            ReadDX12Frame(MakeSurfaceDrawing(width, height), width, height, dx12) &&
            CompareSurface(reference, dx12, "DX12");
        Raven::SetRHIBackend(Raven::RHIBackend::OpenGL);
        if (matches == false)
        {
            return false;
        }
        std::cout << "[PASS] Water surface parity pixels=" << width << 'x' << height << '\n';
    }
    return true;
}
} // namespace

bool RunOpenGLComputeGPUIntegrationTests();

bool RunDenseSDFGPUIntegrationTests(Raven::RHIBackend backend, bool sparse);
bool RunReductionGPUIntegrationTests(Raven::RHIBackend backend);
bool RunStochasticGPUIntegrationTests(Raven::RHIBackend backend);
bool RunSignalGPUIntegrationTests(Raven::RHIBackend backend);
bool RunAnimationSignalBakeIntegrationTests();
bool RunRealAssetContactCompletionTests(bool isGravityDiagnostic, int hz = 60, bool isMatrix = false);
bool RunGpuRecoveryCompletionTests();
bool RunAMRDiffusionIntegrationTests(Raven::RHIBackend backend);
bool RunAMRGridResourceIntegrationTests(Raven::RHIBackend backend);
bool RunSparseGridResourceIntegrationTests(Raven::RHIBackend backend);
bool RunGridPoissonGPUIntegrationTests(Raven::RHIBackend backend);
bool RunScanGPUIntegrationTests(Raven::RHIBackend backend);
bool RunCompactionGPUIntegrationTests(Raven::RHIBackend backend);
bool RunRadixGPUIntegrationTests(Raven::RHIBackend backend);
bool RunHistogramGPUIntegrationTests(Raven::RHIBackend backend);
bool RunUniformGridGPUIntegrationTests(Raven::RHIBackend backend);
bool RunIndirectGPUIntegrationTests(Raven::RHIBackend backend);

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--integration-gpu-recovery")
    {
        return RunGpuRecoveryCompletionTests() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--integration-asset-contact")
    {
        return RunRealAssetContactCompletionTests(false) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--integration-asset-matrix")
    {
        bool passed = true;
        for (int hz : {30, 60, 120})
        {
            for (bool gravity : {false, true})
            {
                passed = RunRealAssetContactCompletionTests(gravity, hz, true) && passed;
            }
        }
        return passed ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--integration-asset-gravity")
    {
        return RunRealAssetContactCompletionTests(true) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--animation-signal")
    {
        return RunAnimationSignalBakeIntegrationTests() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && (std::string_view(argv[1]).starts_with("--dense-sdf=") ||
        std::string_view(argv[1]).starts_with("--sparse-sdf=") || std::string_view(argv[1]).starts_with("--reduction=") ||
        std::string_view(argv[1]).starts_with("--poisson=") || std::string_view(argv[1]).starts_with("--sparse-grid-resources=") ||
        std::string_view(argv[1]).starts_with("--amr-grid-resources=") ||
        std::string_view(argv[1]).starts_with("--amr-diffusion=") ||
        std::string_view(argv[1]).starts_with("--scan=") || std::string_view(argv[1]).starts_with("--compaction=") ||
        std::string_view(argv[1]).starts_with("--radix=") || std::string_view(argv[1]).starts_with("--histogram=") ||
        std::string_view(argv[1]).starts_with("--grid=") || std::string_view(argv[1]).starts_with("--indirect=") || std::string_view(argv[1]).starts_with("--stochastic=") || std::string_view(argv[1]).starts_with("--signal=")))
    {
        const auto argument = std::string_view(argv[1]);
        const bool sparse = argument.starts_with("--sparse-sdf=");
        const auto backend = argument.substr(argument.find('=') + 1);
        Raven::RHIBackend selected = Raven::RHIBackend::None;
        if (backend == "opengl")
        {
            selected = Raven::RHIBackend::OpenGL;
        }
        else if (backend == "dx12")
        {
            selected = Raven::RHIBackend::DirectX12;
        }
        else if (backend == "vulkan")
        {
            selected = Raven::RHIBackend::Vulkan;
        }
        if (selected == Raven::RHIBackend::None)
        {
            return EXIT_FAILURE;
        }
        if (argument.starts_with("--amr-diffusion="))
        {
            return RunAMRDiffusionIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--amr-grid-resources="))
        {
            return RunAMRGridResourceIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--sparse-grid-resources="))
        {
            return RunSparseGridResourceIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--poisson="))
        {
            return RunGridPoissonGPUIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--scan="))
        {
            return RunScanGPUIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--compaction="))
        {
            return RunCompactionGPUIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--radix="))
        {
            return RunRadixGPUIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--histogram="))
        {
            return RunHistogramGPUIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--grid="))
        {
            return RunUniformGridGPUIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--indirect="))
        {
            return RunIndirectGPUIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--signal="))
        {
            return RunSignalGPUIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        if (argument.starts_with("--stochastic="))
        {
            return RunStochasticGPUIntegrationTests(selected) ? EXIT_SUCCESS : EXIT_FAILURE;
        }
        const bool passed = argument.starts_with("--reduction=") ? RunReductionGPUIntegrationTests(selected) :
            RunDenseSDFGPUIntegrationTests(selected, sparse);
        return passed ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string(argv[1]) == "--vulkan-compute")
    {
        return TestVulkanComputeSmoke() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string(argv[1]) == "--dx12-compute")
    {
        return TestDX12ComputeSmoke() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string(argv[1]) == "--opengl-compute")
    {
        return RunOpenGLComputeGPUIntegrationTests() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string(argv[1]) == "--ui-geometry-parity")
    {
        return TestUIGeometryParity() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string(argv[1]) == "--fluid-surface-opengl")
    {
        return TestFluidSurfaceParity(false) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string(argv[1]) == "--fluid-surface-parity")
    {
        return TestFluidSurfaceParity(true) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string(argv[1]) == "--vulkan-surface-formats")
    {
        return TestVulkanSurfaceFormats() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string(argv[1]) == "--vulkan-color")
    {
        return TestVulkanColorOutput() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string(argv[1]) == "--vulkan-auxiliary")
    {
        return TestVulkanAuxiliaryWindows() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (argc == 2 && std::string(argv[1]) == "--dx12-auxiliary")
    {
        return TestDX12AuxiliaryWindows() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (glfwInit() == GLFW_FALSE)
    {
        std::cerr << "[FAIL] GLFW initialization (OpenGL display required)\n";
        return EXIT_FAILURE;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* window = glfwCreateWindow(64, 64, "Raven GPU Texture Test", nullptr, nullptr);
    if (window == nullptr)
    {
        std::cerr << "[FAIL] OpenGL Context creation\n";
        glfwTerminate();
        return EXIT_FAILURE;
    }
    glfwMakeContextCurrent(window);
    if (gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) == 0)
    {
        std::cerr << "[FAIL] GLAD initialization\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return EXIT_FAILURE;
    }
    const bool initialized = Raven::RenderCommand::TryInit(Raven::RHIBackend::OpenGL);
    const bool success = initialized == true && TestUpload() && TestOpenGLCommonGraphicsPipeline(window) &&
        TestFontAtlas() && TestDetachedUIRendering(window, false) && TestDetachedUIRendering(window, true) &&
        TestOpenGLSceneRuntime(window);
    // GPU ResourceはContextが生きている間に解放します。
    glfwDestroyWindow(window);
    glfwTerminate();
    if (success == true)
    {
        std::cout << "[PASS] GPU Texture upload diagnostics\n";
    }
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
