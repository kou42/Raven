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
    // RU05検証用のBind境界。共通Draw/CommandListへの接続はRU06で行います。
    bool BindGraphicsPipeline(const Ref<RHIGraphicsPipeline>& pipeline) const;

    Ref<RHIBuffer> CreateBuffer(
        const RHIBufferSpecification& specification,
        const void* initialData = nullptr) override;

    bool SupportsTexture(const RHITextureSpecification& specification) const override;

    Ref<RHITexture> CreateTexture(
        const RHITextureSpecification& specification,
        const void* initialData = nullptr,
        std::size_t initialDataSize = 0) override;

private:
    RHIGraphicsPipelineCache m_GraphicsPipelineCache;
};

} // namespace Raven
