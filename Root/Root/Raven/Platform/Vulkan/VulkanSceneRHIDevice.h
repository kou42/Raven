#pragma once

#include "Raven/Renderer/RHI/RHIDevice.h"
#include "VulkanSceneContext.h"
#include "VulkanSceneRHIBuffer.h"
#include "VulkanSceneRHITexture.h"

namespace Raven
{

// Scene Contextが所有するVkDevice/RenderPassを借用するRHIDevice Adapterです。
// Contextより長く保持しないこと。Resize後は新しいRenderPassでPipelineを再生成します。
// Vertex/Index Buffer、Sampled Texture、Editor用off-screen Targetを共通RHI経由で生成します。
// Buffer更新はContextでGPU同期し、Shutdown時は外部Refのnative Bufferも無効化します。
class VulkanSceneRHIDevice final : public RHIDevice
{
public:
    explicit VulkanSceneRHIDevice(VulkanSceneContext& context)
        : m_Context(context), m_Identity(context.GetIdentity())
    {
    }

    RHIBackend GetBackend() const override
    {
        return RHIBackend::Vulkan;
    }

    RHIContextIdentity GetIdentity() const override
    {
        // AdapterがContextの再初期化より長く残っても、新しい世代の生成口にはなりません。
        return m_Identity.IsLive() ? m_Context.GetIdentity() : RHIContextIdentity{};
    }

    RHIComputeCapabilities QueryComputeCapabilities() const override
    {
        return GetIdentity().IsLive()
            ? QueryVulkanComputeCapabilities(m_Context.GetComputeDeviceOwner()) : RHIComputeCapabilities{};
    }

    Ref<RHIComputeCommandEncoder> CreateComputeCommandEncoder() override
    {
        return GetIdentity().IsLive() ? CreateVulkanComputeCommandEncoder(m_Context) : nullptr;
    }

    Ref<RHIBuffer> CreateBuffer(
        const RHIBufferSpecification& specification,
        const void* initialData = nullptr) override
    {
        // Contextが所有するDeviceで作成し、別DeviceのResourceを混在させません。
        if (GetIdentity().IsLive() == false)
        {
            return nullptr;
        }
        auto buffer = CreateRef<VulkanSceneRHIBuffer>();
        if (buffer->Init(m_Context, specification, initialData) == false)
        {
            return nullptr;
        }
        // 更新は生成ContextのFrame Slotだけを待つため、別ContextへDrawを許しません。
        buffer->SetLifetime(GetIdentity(), true, true);
        m_Context.RegisterBuffer(buffer);
        return buffer;
    }

    Ref<RHIGraphicsPipeline> CreateGraphicsPipeline(
        const RHIGraphicsPipelineSpecification& specification) override
    {
        // RenderPass互換性、Device所有権、Resize時のPipeline無効化は
        // 既存Contextに一元化し、別のVkDeviceを誤って作らないようにします。
        return GetIdentity().IsLive() ? m_Context.CreateGraphicsPipeline(specification) : nullptr;
    }

    bool GetGraphicsPipelineTarget(
        RHIGraphicsPipelineTarget& target) const override
    {
        target = {};
        if (GetIdentity().IsLive() == false)
        {
            return false;
        }
        switch (m_Context.GetColorFormat())
        {
        case VK_FORMAT_R8G8B8A8_UNORM:
            target.ColorFormat = RHIColorFormat::RGBA8Unorm;
            break;
        case VK_FORMAT_B8G8R8A8_UNORM:
            target.ColorFormat = RHIColorFormat::BGRA8Unorm;
            break;
        case VK_FORMAT_R8G8B8A8_SRGB:
            target.ColorFormat = RHIColorFormat::RGBA8Srgb;
            break;
        case VK_FORMAT_B8G8R8A8_SRGB:
            target.ColorFormat = RHIColorFormat::BGRA8Srgb;
            break;
        default:
            return false;
        }

        target.DepthFormat = RHIDepthFormat::D32Float;
        target.SampleCount = 1;
        return true;
    }

    bool PrepareSceneTextures(
        const std::vector<Ref<RHITexture>>& textures,
        const Ref<RHIGraphicsPipeline>& pipeline) override
    {
        return GetIdentity().IsLive() && m_Context.RebuildTextureDescriptors(textures, pipeline);
    }

    bool PrepareSceneMaterialConstants(std::uint32_t drawCount) override
    {
        return GetIdentity().IsLive() && m_Context.ReserveMaterialConstants(drawCount);
    }

    bool SupportsTexture(const RHITextureSpecification& specification) const override
    {
        return SupportsBaseLevelRGBA8SampledTexture(specification);
    }

    Ref<RHITexture> CreateTexture(
        const RHITextureSpecification& specification,
        const void* initialData = nullptr,
        std::size_t initialDataSize = 0) override
    {
        if (SupportsTexture(specification) == false || GetIdentity().IsLive() == false ||
            m_Context.GetActiveCommandBuffer() != VK_NULL_HANDLE)
        {
            return nullptr;
        }
        auto texture = CreateRef<VulkanSceneRHITexture>();
        if (texture->Init(m_Context.GetDevice(), specification,
            initialData, initialDataSize) == false)
        {
            return nullptr;
        }
        texture->SetLifetime(GetIdentity(), true);
        m_Context.RegisterTexture(texture);
        return texture;
    }

    bool SupportsOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) const override;
    Ref<RHIOffscreenRenderTarget> CreateOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) override;

private:
    VulkanSceneContext& m_Context;
    RHIContextIdentity m_Identity;
};

} // namespace Raven
