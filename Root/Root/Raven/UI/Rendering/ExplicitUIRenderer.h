#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Renderer/RHI/RHIBuffer.h"
#include "Raven/Renderer/RHI/RHIGraphicsPipeline.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"
#include "Raven/UI/Rendering/UIGeometryBuilder.h"

#include <cstdint>
#include <memory>
#include <set>

namespace Raven
{
class RHIDevice;
class RHITexture;

struct PreparedExplicitUI
{
    Ref<RHIBuffer> VertexBuffer;
    Ref<RHIBuffer> IndexBuffer;
    std::vector<UIRenderBatch> Commands;
    math::Vec2 LogicalSize{};
    std::vector<Ref<RHITexture>> Textures;
    uint32_t ViewportWidth = 0;
    uint32_t ViewportHeight = 0;
    RHIBackend Backend = RHIBackend::None;
};

// UI用Vertex/Index Bufferの生成回数と容量です。容量は直前のPrepareで使ったBufferの値です。
struct UIGeometryBufferStatistics
{
    std::uint64_t Creations = 0u;
    std::uint64_t Updates = 0u;
    std::size_t VertexCapacity = 0u;
    std::size_t IndexCapacity = 0u;
};

// 全BackendのUIが使う描画準備と記録です。Windowごとに1つ所有します。
class ExplicitUIRenderer
{
public:
    static bool CreatePipeline(RHIDevice& device,
        const RHIShaderBinary& vertexShader,
        const RHIShaderBinary& fragmentShader,
        Ref<RHIGraphicsPipeline>& outPipeline);

    bool Prepare(RHIDevice& device, const UIDrawList& drawList,
        uint32_t viewportWidth, uint32_t viewportHeight,
        const Ref<RHITexture>& defaultTexture,
        const Ref<RHIGraphicsPipeline>& pipeline,
        PreparedExplicitUI& outUI);

    // 画像のGPU Resourceを用意できない場合は、診断を1回出してその画像だけを描きません。
    // defaultTextureはTextureを使わないDrawへBindします。OpenGLでは省略できます。
    // OpenGLはBufferを再利用するため、次のPrepareより前にDrawを完了してください。
    // 論理ViewportとFramebufferを分離します。既存overloadは1:1 Pixel入力として委譲します。
    bool Prepare(RHIDevice& device, const UIDrawList& drawList,
        const math::Vec2& logicalSize, uint32_t framebufferWidth, uint32_t framebufferHeight,
        const Ref<RHITexture>& defaultTexture,
        const Ref<RHIGraphicsPipeline>& pipeline, PreparedExplicitUI& outUI);

    bool Draw(RHISceneCommandList& commands,
        const Ref<RHIGraphicsPipeline>& pipeline,
        const PreparedExplicitUI& preparedUI) const;

    const UIGeometryBufferStatistics& GetBufferStatistics() const
    {
        return m_BufferStatistics;
    }

private:
    bool UploadGeometry(RHIDevice& device, const UIRenderGeometry& geometry, PreparedExplicitUI& outUI);
    bool UploadReusableBuffer(RHIDevice& device, RHIBufferUsage usage, const void* data,
        std::size_t size, std::size_t stride, const char* pDebugName, Ref<RHIBuffer>& buffer);
    Ref<RHITexture> ResolveTexture(RHIDevice& device, const UITextureView& view);

    // OpenGLだけが使います。DX12/VulkanはGPUが参照中のBufferを書き換えないよう、毎Frame生成します。
    Ref<RHIBuffer> m_VertexBuffer;
    Ref<RHIBuffer> m_IndexBuffer;
    UIGeometryBufferStatistics m_BufferStatistics;
    // 失敗を報告済みの画像です。Addressの再利用と混同しないよう、所有者の同一性で比較します。
    std::set<std::weak_ptr<const void>, std::owner_less<std::weak_ptr<const void>>> m_FailedTextures;
};
} // namespace Raven
