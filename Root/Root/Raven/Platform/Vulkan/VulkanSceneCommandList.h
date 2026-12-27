#pragma once

#include "VulkanSceneContext.h"
#include "VulkanSceneRHIBuffer.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

namespace Raven
{

// Legacy RHICommandListはOpenGLのVertexArray/Shader APIを前提とするため、
// Explicit APIのScene Drawをそこへ無理に流用しない専用CommandListです。
// Frameとnative DeviceはVulkanSceneContextが所有し、このクラスは借用します。
class VulkanSceneCommandList final : public RHISceneCommandList
{
public:
    explicit VulkanSceneCommandList(VulkanSceneContext& context)
        : m_Context(context)
    {
    }

    VulkanSceneCommandList(const VulkanSceneCommandList&) = delete;
    VulkanSceneCommandList& operator=(const VulkanSceneCommandList&) = delete;

    bool SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height) override
    {
        return Record(x >= 0 && y >= 0 &&
            m_Context.SetViewport(static_cast<uint32_t>(x), static_cast<uint32_t>(y), width, height));
    }

    bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) override
    {
        return Record(m_Context.SetScissor(x, y, width, height));
    }

    bool DisableScissor() override { return Record(m_Context.DisableScissor()); }

    // OpenGLのRenderCommand::Clearに対応するScene描画途中のClearです。
    // BeginFrameのLoadOp Clearとは異なり、呼び出した位置でGPU命令を記録します。
    bool ClearColor(const float color[4]) override
    {
        return Record(m_Context.ClearColorAttachment(color));
    }

    bool BindPipeline(const Ref<RHIGraphicsPipeline>& pipeline) override
    {
        return Record(m_Context.BindGraphicsPipeline(pipeline));
    }

    // Material Snapshotを共通RHIのTextureとTintとしてBindします。
    // Cutoffや光源を受け取れないPipelineでは、Masked/Directional Litを拒否します。
    bool BindMaterial(const RHIMaterialProperties& material) override
    {
        const bool usesMaterialConstants = m_Context.UsesMaterialConstants();
        if (material.ShadingModel == MaterialShadingModel::Custom ||
            (material.RequiresMaterialConstants() == true && usesMaterialConstants == false) ||
            material.Texture == nullptr ||
            m_Context.BindTexture(material.Texture) == false ||
            (usesMaterialConstants == true && m_Context.SetMaterialConstants(material) == false))
        {
            return Record(false);
        }
        return Record(m_Context.SetMaterialTint(material.Tint));
    }

    bool SetMaterialTint(const std::array<float, 4>& tint)
    {
        return Record(m_Context.SetMaterialTint(tint));
    }

    bool SetNormalTransform(const std::array<float,
        RHISceneMaterialConstants::NormalTransformFloatCount>& transform) override
    {
        return Record(m_Context.SetNormalTransform(transform));
    }

    bool SetClipTransform(const std::array<float, 16>& model) override
    {
        return Record(m_Context.SetClipTransform(model));
    }

    bool SetEntityID(std::int32_t entityID) override
    {
        return Record(m_Context.SetEntityID(entityID));
    }

    bool BeginEntityPickingPass(const Ref<RHIOffscreenRenderTarget>& target,
        const RHIEntityPickingRequest& request) override
    {
        return Record(m_Context.BeginEntityPickingPass(target, request));
    }

    bool EndEntityPickingPass(const Ref<RHIOffscreenRenderTarget>& target,
        const RHIEntityPickingRequest& request) override
    {
        return Record(m_Context.EndEntityPickingPass(target, request));
    }

    // indexCount == 0 はIndexBuffer全体を描画します。
    // BeginFrame/EndFrameの外側ではContextがfalseを返し、GPU命令を記録しません。
    bool DrawIndexed(const VulkanSceneBuffer& vertexBuffer,
        const VulkanSceneBuffer& indexBuffer, uint32_t indexCount = 0)
    {
        return Record(m_Context.DrawIndexed(vertexBuffer, indexBuffer, indexCount));
    }

    // 共通RHIDeviceから生成したBufferをSceneの描画へ接続します。
    // Strideは現在Bind中のPipelineのBinding 0から取得します。
    bool DrawIndexed(const Ref<RHIBuffer>& vertexBuffer,
        const Ref<RHIBuffer>& indexBuffer, uint32_t indexCount,
        uint32_t firstIndex = 0) override
    {
        if (vertexBuffer == nullptr || indexBuffer == nullptr ||
            vertexBuffer->GetSpecification().Usage != RHIBufferUsage::Vertex ||
            indexBuffer->GetSpecification().Usage != RHIBufferUsage::Index)
        {
            return Record(false);
        }
        auto vertex = std::dynamic_pointer_cast<VulkanSceneRHIBuffer>(vertexBuffer);
        auto index = std::dynamic_pointer_cast<VulkanSceneRHIBuffer>(indexBuffer);
        if (vertex == nullptr || index == nullptr ||
            vertex->IsCompatibleWith(m_Context.GetIdentity()) == false ||
            index->IsCompatibleWith(m_Context.GetIdentity()) == false)
        {
            return Record(false);
        }
        if (m_Context.DrawIndexed(vertex->GetSceneBuffer(),
            index->GetSceneBuffer(), indexCount, true, firstIndex) == false)
        {
            return Record(false);
        }
        // 記録済みCommand BufferはSubmit後にもResourceを参照するため、
        // 呼び出し側のRefが解放されてもContextがGPU完了まで保持します。
        m_Context.RetainDrawBuffers(vertexBuffer, indexBuffer);
        return true;
    }

    bool BindScreenPass(const Ref<RHITexture>& first, const Ref<RHITexture>& second,
        const RHIScreenPassConstants& constants) override
    {
        return Record(m_Context.BindScreenPass(first, second, constants));
    }

    bool Draw(uint32_t vertexCount) override
    {
        return Record(m_Context.Draw(vertexCount));
    }

    bool BeginOffscreenSequence() override { return Record(m_Context.BeginOffscreenSequence()); }
    bool EndOffscreenSequence() override { return Record(m_Context.EndOffscreenSequence()); }

    bool MeasureGpuTime(const std::function<bool(RHISceneCommandList&)>& work,
        Ref<RHIComputeTimestamp>& timestamp) override
    {
        return Record(m_Context.MeasureGpuTime([this, &work]() { return work(*this); }, timestamp));
    }

    bool BeginOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const float clearColor[4]) override;
    bool EndOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget) override;

private:
    bool Record(bool success)
    {
        if (success == false)
        {
            m_Context.AbortFrame();
        }
        return success;
    }

    VulkanSceneContext& m_Context;
};

} // namespace Raven
