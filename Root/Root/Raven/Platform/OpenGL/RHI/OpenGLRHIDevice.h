#pragma once

#include "Raven/Renderer/RHI/RHIDevice.h"

namespace Raven
{

class OpenGLRHIDevice final : public RHIDevice
{
public:
    ~OpenGLRHIDevice() override = default;

    RHIBackend GetBackend() const override;
    RHIContextIdentity GetIdentity() const override;
    RHIComputeCapabilities QueryComputeCapabilities() const override;
    Ref<RHIComputeCommandEncoder> CreateComputeCommandEncoder() override;

    Ref<RHIGraphicsPipeline> CreateGraphicsPipeline(
        const RHIGraphicsPipelineSpecification& specification) override;
    bool GetGraphicsPipelineTarget(RHIGraphicsPipelineTarget& target) const override;
    // 現在Bind中の描画先とPipelineのAttachment情報が一致する場合だけBindします。
    bool BindGraphicsPipeline(const Ref<RHIGraphicsPipeline>& pipeline) const;

    Ref<RHIBuffer> CreateBuffer(
        const RHIBufferSpecification& specification,
        const void* initialData = nullptr) override;

    // Bindingは描画時に行うため、現在のContextから使用できるTextureかどうかだけを確認します。
    bool PrepareSceneTextures(
        const std::vector<Ref<RHITexture>>& textures,
        const Ref<RHIGraphicsPipeline>& pipeline) override;

    bool SupportsTexture(const RHITextureSpecification& specification) const override;

    Ref<RHITexture> CreateTexture(
        const RHITextureSpecification& specification,
        const void* initialData = nullptr,
        std::size_t initialDataSize = 0) override;

    bool SupportsOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) const override;
    // 描画は生成したContextだけで行えます。Color TextureはContext共有先でもSampling可能です。
    Ref<RHIOffscreenRenderTarget> CreateOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) override;

private:
    RHIGraphicsPipelineCache m_GraphicsPipelineCache;
};

} // namespace Raven
