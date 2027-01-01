#pragma once

#include "DX12SceneContext.h"
#include "DX12SceneGraphicsPipeline.h"
#include "DX12OffscreenRenderTarget.h"
#include "DX12SceneRHIBuffer.h"
#include "DX12SceneRHITexture.h"
#include "Raven/Renderer/RHI/RHIDevice.h"

namespace Raven
{

// DX12SceneContextが所有するDeviceを借用し、Entity MeshのGPU Bufferを生成します。
// 通常Textureの初期RGBA8転送に加え、Editor Viewport用のRTV / SRV共有Targetも生成します。
class DX12SceneRHIDevice final : public RHIDevice
{
public:
    explicit DX12SceneRHIDevice(DX12SceneContext& context)
        : m_Context(context), m_Identity(context.GetIdentity())
    {
    }

    RHIBackend GetBackend() const override
    {
        return RHIBackend::DirectX12;
    }

    RHIContextIdentity GetIdentity() const override
    {
        // AdapterがContextの再初期化より長く残っても、新しい世代の生成口にはなりません。
        return m_Identity.IsLive() ? m_Context.GetIdentity() : RHIContextIdentity{};
    }

    RHIComputeCapabilities QueryComputeCapabilities() const override
    {
        return GetIdentity().IsLive()
            ? QueryDX12ComputeCapabilities(m_Context.GetNativeDevice()) : RHIComputeCapabilities{};
    }

    Ref<RHIComputeCommandEncoder> CreateComputeCommandEncoder() override
    {
        return GetIdentity().IsLive() ? CreateDX12ComputeCommandEncoder(m_Context) : nullptr;
    }

    Ref<RHIBuffer> CreateBuffer(
        const RHIBufferSpecification& specification,
        const void* initialData = nullptr) override
    {
        // Frame記録中のResource生成を禁止し、Scene Contextと同じDeviceを使用します。
        if (m_Context.GetActiveCommandList() != nullptr ||
            GetIdentity().IsLive() == false)
        {
            return nullptr;
        }

        auto buffer = CreateRef<DX12SceneRHIBuffer>();
        if (buffer->Init(
            m_Context.GetNativeDevice(), specification, initialData) == false)
        {
            return nullptr;
        }
        buffer->SetLifetime(GetIdentity());
        return buffer;
    }

    Ref<RHIGraphicsPipeline> CreateGraphicsPipeline(
        const RHIGraphicsPipelineSpecification& specification) override
    {
        if (GetIdentity().IsLive() == false ||
            m_Context.GetActiveCommandList() != nullptr)
        {
            return nullptr;
        }
        const auto identity = GetIdentity();
        if (auto cached = m_GraphicsPipelineCache.Find(identity, specification); cached != nullptr)
        {
            return cached;
        }
        auto pipeline = CreateRef<DX12SceneGraphicsPipeline>();
        if (pipeline->Init(m_Context.GetNativeDevice(), specification) == false)
        {
            return nullptr;
        }
        pipeline->SetLifetime(identity);
        m_GraphicsPipelineCache.Remember(identity, pipeline);
        return pipeline;
    }

    bool GetGraphicsPipelineTarget(
        RHIGraphicsPipelineTarget& target) const override
    {
        target = {};
        if (GetIdentity().IsLive() == false)
        {
            return false;
        }
        // DX12SwapChainのRTVはRGBA8 UNORM、Scene DepthはD32_FLOATです。
        target.ColorFormat = RHIColorFormat::RGBA8Unorm;
        target.DepthFormat = RHIDepthFormat::D32Float;
        target.SampleCount = 1;
        return true;
    }

    bool PrepareSceneTextures(
        const std::vector<Ref<RHITexture>>& textures,
        const Ref<RHIGraphicsPipeline>& pipeline) override
    {
        // DX12はTexture生成時にSRV Heapを作成済みです。
        // BeginFrame前に全Textureが同一DeviceのShader-visible SRVを持つことを検証します。
        // RHIDeviceの既定実装はfalseを返すため、これを省くと初回Drawが必ず失敗します。
        auto nativePipeline =
            std::dynamic_pointer_cast<DX12SceneGraphicsPipeline>(pipeline);
        if (GetIdentity().IsLive() == false ||
            m_Context.GetActiveCommandList() != nullptr ||
            nativePipeline == nullptr ||
            nativePipeline->IsCompatibleWith(GetIdentity()) == false ||
            nativePipeline->GetOwnerDevice() != m_Context.GetNativeDevice())
        {
            return false;
        }
        for (const Ref<RHITexture>& texture : textures)
        {
            auto nativeTexture =
                std::dynamic_pointer_cast<DX12SceneRHITexture>(texture);
            if (nativeTexture == nullptr ||
                nativeTexture->IsCompatibleWith(GetIdentity()) == false ||
                nativeTexture->GetOwnerDevice() != m_Context.GetNativeDevice() ||
                nativeTexture->GetNativeTexture() == nullptr ||
                nativeTexture->GetSrvHeap() == nullptr)
            {
                return false;
            }
        }
        return true;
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
            m_Context.GetActiveCommandList() != nullptr)
        {
            return nullptr;
        }
        auto texture = CreateRef<DX12SceneRHITexture>();
        if (texture->Init(m_Context.GetNativeDevice(),
            specification, initialData, initialDataSize) == false)
        {
            return nullptr;
        }
        texture->SetLifetime(GetIdentity());
        return texture;
    }

    bool SupportsOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) const override
    {
        return GetIdentity().IsLive() == true && DX12OffscreenRenderTarget::SupportsSpecification(
            m_Context.GetNativeDevice(), specification);
    }

    Ref<RHIOffscreenRenderTarget> CreateOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) override
    {
        if (GetIdentity().IsLive() == false ||
            m_Context.GetActiveCommandList() != nullptr)
        {
            return nullptr;
        }
        auto renderTarget = CreateRef<DX12OffscreenRenderTarget>();
        if (renderTarget->Init(
            m_Context.GetNativeDevice(), specification) == false)
        {
            return nullptr;
        }
        renderTarget->SetLifetime(GetIdentity(), true, true);
        renderTarget->GetColorAttachment()->SetLifetime(GetIdentity());
        return renderTarget;
    }

private:
    DX12SceneContext& m_Context;
    RHIContextIdentity m_Identity;
    RHIGraphicsPipelineCache m_GraphicsPipelineCache;
};

} // namespace Raven
