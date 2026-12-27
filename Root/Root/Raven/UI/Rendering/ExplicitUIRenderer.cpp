#include "Raven/UI/Rendering/ExplicitUIRenderer.h"

#include "Raven/Diagnostics/DiagnosticMeasurement.h"
#include "Raven/Renderer/RHI/RHIDevice.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iostream>

namespace Raven
{
namespace
{
std::array<float, 16> BuildUIClipTransform(
    float width, float height, RHIBackend backend)
{
    const float sx = 2.0f / static_cast<float>(width);
    // Vulkanは正のViewport heightを使うためNDC -YがFramebuffer上端です。
    // OpenGLとDX12はNDC +Yが上端なので、pixel Yの係数とoffsetをBackendごとに切り替えます。
    const bool vulkan = backend == RHIBackend::Vulkan;
    const float sy = (vulkan == true ? 2.0f : -2.0f) /
        static_cast<float>(height);
    const float ty = vulkan == true ? -1.0f : 1.0f;
    return {
        sx, 0.0f, 0.0f, 0.0f,
        0.0f, sy, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        -1.0f, ty, 0.0f, 1.0f
    };
}
} // namespace

bool ExplicitUIRenderer::CreatePipeline(
    RHIDevice& device,
    const RHIShaderBinary& vertexShader,
    const RHIShaderBinary& fragmentShader,
    Ref<RHIGraphicsPipeline>& outPipeline)
{
    outPipeline.reset();
    RHIGraphicsPipelineTarget target{};
    if (device.GetGraphicsPipelineTarget(target) == false ||
        target.IsValid() == false)
    {
        return false;
    }

    RHIGraphicsPipelineSpecification specification{};
    specification.BindingLayout = GetRHIGraphicsBindingLayout(device.GetBackend());
    specification.VertexShader = vertexShader;
    specification.FragmentShader = fragmentShader;
    specification.VertexBindings.push_back({ 0u, sizeof(UIVertex) });
    specification.VertexAttributes.push_back(
        { 0u, 0u, ShaderDataType::Float2, offsetof(UIVertex, Position) });
    specification.VertexAttributes.push_back(
        { 1u, 0u, ShaderDataType::Float4, offsetof(UIVertex, Color) });
    specification.VertexAttributes.push_back(
        { 2u, 0u, ShaderDataType::Float2, offsetof(UIVertex, Texcoord) });
    specification.Topology = PrimitiveTopology::Triangles;
    specification.Cull = CullMode::None;
    specification.DepthTest = false;
    specification.DepthWrite = false;
    specification.Blend = true;
    // Legacy OpenGL UIのglBlendFunc(SRC_ALPHA, ONE_MINUS_SRC_ALPHA)とAlpha出力まで一致させます。
    // Scene Pipelineの既定SourceOver合成は変更しません。
    specification.AlphaBlend = RHIAlphaBlendMode::SourceAlphaWeighted;
    specification.ColorFormat = target.ColorFormat;
    specification.DepthFormat = target.DepthFormat;
    specification.SampleCount = target.SampleCount;
    specification.DebugName = "Explicit Raven UI Pipeline";

    outPipeline = device.CreateGraphicsPipeline(specification);
    return outPipeline != nullptr;
}

bool ExplicitUIRenderer::Prepare(
    RHIDevice& device,
    const UIDrawList& drawList,
    uint32_t viewportWidth,
    uint32_t viewportHeight,
    const Ref<RHITexture>& defaultTexture,
    const Ref<RHIGraphicsPipeline>& pipeline,
    PreparedExplicitUI& outUI)
{
    return Prepare(device, drawList, math::Vec2(static_cast<float>(viewportWidth), static_cast<float>(viewportHeight)),
        viewportWidth, viewportHeight, defaultTexture, pipeline, outUI);
}

bool ExplicitUIRenderer::Prepare(RHIDevice& device, const UIDrawList& drawList,
    const math::Vec2& logicalSize, uint32_t viewportWidth, uint32_t viewportHeight,
    const Ref<RHITexture>& defaultTexture, const Ref<RHIGraphicsPipeline>& pipeline, PreparedExplicitUI& outUI)
{
    outUI = {};
    if (viewportWidth == 0u || viewportHeight == 0u ||
        (defaultTexture == nullptr && device.GetBackend() != RHIBackend::OpenGL))
    {
        return false;
    }

    UIRenderGeometry tessellated{};
    if (UIGeometryBuilder::Build(drawList, logicalSize, viewportWidth, viewportHeight, tessellated) == false)
    {
        return false;
    }
    outUI.LogicalSize = logicalSize;
    if (tessellated.Batches.empty() == true)
    {
        // UIが空のFrameは失敗ではありません。
        outUI.ViewportWidth = viewportWidth;
        outUI.ViewportHeight = viewportHeight;
        outUI.Backend = device.GetBackend();
        return true;
    }

    std::vector<Ref<RHITexture>> sampledTextures;
    outUI.Commands.reserve(tessellated.Batches.size());
    outUI.Textures.reserve(tessellated.Batches.size());
    for (UIRenderBatch& batch : tessellated.Batches)
    {
        const Ref<RHITexture> texture = batch.UseTexture == true ?
            ResolveTexture(device, batch.TextureView) : defaultTexture;
        if (texture == nullptr && batch.UseTexture == true)
        {
            continue;
        }
        if (texture != nullptr)
        {
            sampledTextures.push_back(texture);
        }
        outUI.Textures.push_back(texture);
        outUI.Commands.push_back(std::move(batch));
    }
    outUI.ViewportWidth = viewportWidth;
    outUI.ViewportHeight = viewportHeight;
    outUI.Backend = device.GetBackend();
    if (outUI.Commands.empty() == true)
    {
        // 全ての画像を用意できなかったFrameです。UI以外の描画は続けます。
        return true;
    }
    return UploadGeometry(device, tessellated, outUI) == true &&
        (sampledTextures.empty() == true ||
            device.PrepareSceneTextures(sampledTextures, pipeline) == true);
}

Ref<RHITexture> ExplicitUIRenderer::ResolveTexture(RHIDevice& device, const UITextureView& view)
{
    std::weak_ptr<const void> source;
    switch (view.GetSourceType())
    {
    case UITextureSourceType::Asset:
        source = view.GetAsset();
        break;
    case UITextureSourceType::LegacyTexture:
        source = view.GetLegacyTexture();
        break;
    case UITextureSourceType::RHITexture:
        source = view.GetRHITexture();
        break;
    case UITextureSourceType::None:
    default:
        return nullptr;
    }

    std::erase_if(m_FailedTextures, [](const std::weak_ptr<const void>& failed)
        {
            return failed.expired();
        });
    const bool reported = m_FailedTextures.contains(source);
    if (reported == true && view.GetSourceType() == UITextureSourceType::Asset)
    {
        // 生成に失敗したAssetのUploadと診断を、毎Frame繰り返しません。
        return nullptr;
    }
    Ref<RHITexture> texture = view.ResolveRHITexture(device);
    if (texture == nullptr && reported == false)
    {
        std::cerr << "[ExplicitUIRenderer] Failed to resolve a UI texture; skipping this image.\n";
        m_FailedTextures.insert(source);
    }
    return texture;
}

bool ExplicitUIRenderer::UploadGeometry(
    RHIDevice& device, const UIRenderGeometry& geometry, PreparedExplicitUI& outUI)
{
    const std::size_t vertexSize = geometry.Vertices.size() * sizeof(UIVertex);
    const std::size_t indexSize = geometry.Indices.size() * sizeof(uint32_t);
    constexpr const char* pVertexName = "Raven UI Vertex Buffer";
    constexpr const char* pIndexName = "Raven UI Index Buffer";
    if (device.GetBackend() == RHIBackend::OpenGL)
    {
        // OpenGLは発行済みのDrawとの順序をDriverが保証するため、同じBufferを書き換えられます。
        if (UploadReusableBuffer(device, RHIBufferUsage::Vertex, geometry.Vertices.data(), vertexSize,
                sizeof(UIVertex), pVertexName, m_VertexBuffer) == false ||
            UploadReusableBuffer(device, RHIBufferUsage::Index, geometry.Indices.data(), indexSize,
                sizeof(uint32_t), pIndexName, m_IndexBuffer) == false)
        {
            return false;
        }
        outUI.VertexBuffer = m_VertexBuffer;
        outUI.IndexBuffer = m_IndexBuffer;
    }
    else
    {
        RHIBufferSpecification vertexSpecification{};
        vertexSpecification.Usage = RHIBufferUsage::Vertex;
        vertexSpecification.Size = vertexSize;
        vertexSpecification.DebugName = pVertexName;
        RHIBufferSpecification indexSpecification{};
        indexSpecification.Usage = RHIBufferUsage::Index;
        indexSpecification.Size = indexSize;
        indexSpecification.DebugName = pIndexName;
        outUI.VertexBuffer = device.CreateBuffer(vertexSpecification, geometry.Vertices.data());
        outUI.IndexBuffer = device.CreateBuffer(indexSpecification, geometry.Indices.data());
        if (outUI.VertexBuffer == nullptr || outUI.IndexBuffer == nullptr)
        {
            return false;
        }
        m_BufferStatistics.Creations += 2u;
    }
    m_BufferStatistics.VertexCapacity = outUI.VertexBuffer->GetSpecification().Size;
    m_BufferStatistics.IndexCapacity = outUI.IndexBuffer->GetSpecification().Size;
    // Windowごとの値です。生成回数は、このRendererを作ってからの累計です。
    Diagnostics::RecordCounter("Renderer.UI.BufferCreations", static_cast<double>(m_BufferStatistics.Creations),
        Diagnostics::DiagnosticCategory::Renderer);
    Diagnostics::RecordCounter("Renderer.UI.BufferCapacityBytes",
        static_cast<double>(m_BufferStatistics.VertexCapacity + m_BufferStatistics.IndexCapacity),
        Diagnostics::DiagnosticCategory::Renderer);
    return true;
}

bool ExplicitUIRenderer::UploadReusableBuffer(RHIDevice& device, RHIBufferUsage usage, const void* data,
    std::size_t size, std::size_t stride, const char* pDebugName, Ref<RHIBuffer>& buffer)
{
    if (buffer != nullptr && size <= buffer->GetSpecification().Size &&
        buffer->TrySetData(data, size) == true)
    {
        ++m_BufferStatistics.Updates;
        return true;
    }

    // 文字数の増減ごとに作り直さないよう、必要量の1.5倍をstride単位で確保します。
    RHIBufferSpecification specification{};
    specification.Usage = usage;
    specification.MemoryUsage = RHIMemoryUsage::Dynamic;
    specification.Size = size + size / stride / 2u * stride;
    specification.DebugName = pDebugName;
    buffer = device.CreateBuffer(specification, nullptr);
    if (buffer == nullptr || buffer->TrySetData(data, size) == false)
    {
        buffer.reset();
        return false;
    }
    ++m_BufferStatistics.Creations;
    return true;
}

bool ExplicitUIRenderer::Draw(
    RHISceneCommandList& commands,
    const Ref<RHIGraphicsPipeline>& pipeline,
    const PreparedExplicitUI& preparedUI) const
{
    if (pipeline == nullptr || preparedUI.ViewportWidth == 0u ||
        preparedUI.ViewportHeight == 0u)
    {
        return false;
    }
    if (preparedUI.Commands.empty())
    {
        return true;
    }
    if (preparedUI.VertexBuffer == nullptr || preparedUI.IndexBuffer == nullptr ||
        preparedUI.Textures.size() != preparedUI.Commands.size() ||
        commands.BindPipeline(pipeline) == false ||
        commands.SetViewport(0u, 0u, preparedUI.ViewportWidth,
            preparedUI.ViewportHeight) == false ||
        commands.SetClipTransform(BuildUIClipTransform(
            preparedUI.LogicalSize.x, preparedUI.LogicalSize.y,
            preparedUI.Backend)) == false)
    {
        return false;
    }

    for (std::size_t index = 0u; index < preparedUI.Commands.size(); ++index)
    {
        const UIRenderBatch& command = preparedUI.Commands[index];
        if (command.IndexCount == 0u)
        {
            continue;
        }

        // BuilderのScissorは左上原点の実Pixel。共通Scene命令の契約と一致します。
        if (commands.SetScissor(command.Clip.X, command.Clip.Y,
            command.Clip.Width, command.Clip.Height) == false)
        {
            return false;
        }

        RHIMaterialProperties material{};
        material.Texture = preparedUI.Textures[index];
        material.SurfaceType = MaterialSurfaceType::Transparent;
        if (commands.BindMaterial(material) == false ||
            commands.DrawIndexed(preparedUI.VertexBuffer,
                preparedUI.IndexBuffer, command.IndexCount,
                command.FirstIndex) == false)
        {
            return false;
        }
    }
    return true;
}

} // namespace Raven
