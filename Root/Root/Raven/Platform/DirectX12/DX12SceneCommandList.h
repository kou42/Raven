#pragma once

#include "DX12SceneContext.h"
#include "DX12SceneGraphicsPipeline.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

#include <memory>

namespace Raven
{

// Explicit DX12 Sceneの共通CommandList Adapter。
// ContextがFrame/CommandListを所有し、ここでは借用します。
class DX12SceneCommandList final : public RHISceneCommandList
{
public:
    explicit DX12SceneCommandList(DX12SceneContext& context)
        : m_Context(context)
    {
    }

    DX12SceneCommandList(const DX12SceneCommandList&) = delete;
    DX12SceneCommandList& operator=(const DX12SceneCommandList&) = delete;

    bool SetViewport(int32_t x, int32_t y,
        uint32_t width, uint32_t height) override
    {
        const auto target = m_Context.GetActiveRenderRect();
        return Record(IsSceneViewportInBounds({x, y, width, height}, target.Width, target.Height) &&
            m_Context.SetViewport(static_cast<uint32_t>(x), static_cast<uint32_t>(y), width, height));
    }

    bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) override
    {
        return Record(m_Context.SetScissor(x, y, width, height));
    }

    bool DisableScissor() override { return Record(m_Context.DisableScissor()); }

    bool ClearColor(const float color[4]) override
    {
        return Record(m_Context.ClearColorAttachment(color));
    }

    bool BindPipeline(const Ref<RHIGraphicsPipeline>& pipeline) override
    {
        auto native = std::dynamic_pointer_cast<DX12SceneGraphicsPipeline>(pipeline);
        if (native == nullptr ||
            native->IsCompatibleWith(m_Context.GetIdentity()) == false ||
            native->GetOwnerDevice() != m_Context.GetNativeDevice() ||
            (native->GetSpecification().ColorFormat == RHIColorFormat::R32Sint) !=
                m_Context.IsEntityPickingPassActive() ||
            native->GetNativePipeline() == nullptr ||
            native->GetNativeRootSignature() == nullptr ||
            m_Context.MatchesActiveTarget(native->GetSpecification()) == false)
        {
            return Record(false);
        }

        if (m_Context.BindGraphicsPipeline(native->GetNativePipeline(),
            native->GetNativeRootSignature()) == false ||
            m_Context.RetainGraphicsPipeline(pipeline) == false)
        {
            return Record(false);
        }
        // 同一FrameでPipelineを切り替えた際も次のDrawのstrideを更新します。
        m_Pipeline = native;
        m_ScreenPassReady = false;
        return true;
    }

    bool BindMaterial(const RHIMaterialProperties& material) override
    {
        if (material.ShadingModel == MaterialShadingModel::Custom ||
            material.Texture == nullptr || m_Pipeline == nullptr || UsesScreenPass() == true ||
            m_Context.IsGraphicsPipelineBound() == false ||
            m_Context.BindTexture(material.Texture) == false)
        {
            return Record(false);
        }
        if (UsesMaterialConstants() == false)
        {
            // Cutoffや光源を受け取れないPipelineで、Unlit Opaqueとして描画しません。
            return Record(material.RequiresMaterialConstants() == false &&
                m_Context.SetMaterialTint(material.Tint));
        }
        const RHISceneMaterialConstants constants = BuildRHISceneMaterialConstants(material);
        constexpr uint32_t offset = RHISceneMaterialConstants::NormalTransformFloatCount;
        // NormalTransformはDraw単位の値なので、後続のMaterial値だけを更新します。
        return Record(m_Context.SetMaterialTint(material.Tint) &&
            m_Context.SetMaterialConstants(
                constants.LightDirectionIntensity.data(), 4u, offset) &&
            m_Context.SetMaterialConstants(
                constants.LightColorAmbient.data(), 4u, offset + 4u) &&
            m_Context.SetMaterialConstants(
                constants.Parameters.data(), 4u, offset + 8u));
    }

    bool SetNormalTransform(const std::array<float,
        RHISceneMaterialConstants::NormalTransformFloatCount>& transform) override
    {
        return Record(UsesMaterialConstants() == true && m_Context.SetMaterialConstants(
            transform.data(), static_cast<uint32_t>(transform.size()), 0u));
    }

    bool SetClipTransform(const std::array<float, 16>& transform) override
    {
        if (m_Pipeline == nullptr || UsesScreenPass() == true ||
            m_Context.IsGraphicsPipelineBound() == false)
        {
            return Record(false);
        }
        return Record(m_Context.SetClipTransform(transform));
    }

    bool SetEntityID(std::int32_t entityID) override
    {
        return Record(UsesScreenPass() == false && m_Context.SetEntityID(entityID));
    }

    bool BindScreenPass(const Ref<RHITexture>& first, const Ref<RHITexture>& second,
        const RHIScreenPassConstants& constants) override
    {
        m_ScreenPassReady = UsesScreenPass() == true &&
            m_Context.BindScreenPass(first, second, constants) == true;
        return Record(m_ScreenPassReady);
    }

    bool Draw(uint32_t vertexCount) override
    {
        return Record(m_ScreenPassReady == true && UsesScreenPass() == true &&
            m_Pipeline->GetSpecification().VertexBindings.empty() == true &&
            m_Context.Draw(vertexCount, m_Pipeline->GetSpecification().Topology));
    }

    bool BeginOffscreenSequence() override
    {
        m_Pipeline.reset();
        return Record(m_Context.BeginOffscreenSequence());
    }

    bool EndOffscreenSequence() override
    {
        m_Pipeline.reset();
        return Record(m_Context.EndOffscreenSequence());
    }

    bool MeasureGpuTime(const std::function<bool(RHISceneCommandList&)>& work,
        Ref<RHIComputeTimestamp>& timestamp) override
    {
        return Record(m_Context.MeasureGpuTime([this, &work]() { return work(*this); }, timestamp));
    }

    bool DrawIndexed(const Ref<RHIBuffer>& vertexBuffer,
        const Ref<RHIBuffer>& indexBuffer, uint32_t indexCount,
        uint32_t firstIndex = 0) override
    {
        if (m_Pipeline == nullptr ||
            m_Context.IsGraphicsPipelineBound() == false ||
            m_Pipeline->GetOwnerDevice() != m_Context.GetNativeDevice() ||
            m_Pipeline->GetSpecification().VertexBindings.empty() == true ||
            (UsesScreenPass() == true && m_ScreenPassReady == false))
        {
            return Record(false);
        }
        return Record(m_Context.DrawIndexed(vertexBuffer, indexBuffer,
            m_Pipeline->GetSpecification().VertexBindings[0].Stride, indexCount,
            firstIndex, m_Pipeline->GetSpecification().Topology));
    }

    bool BeginOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const float clearColor[4]) override
    {
        m_Pipeline.reset();
        return Record(m_Context.BeginOffscreenRenderTarget(renderTarget, clearColor));
    }

    bool EndOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget) override
    {
        m_Pipeline.reset();
        return Record(m_Context.EndOffscreenRenderTarget(renderTarget));
    }

    bool BeginEntityPickingPass(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request) override
    {
        m_Pipeline.reset();
        return Record(m_Context.BeginEntityPickingPass(renderTarget, request));
    }

    bool EndEntityPickingPass(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request) override
    {
        m_Pipeline.reset();
        return Record(m_Context.EndEntityPickingPass(renderTarget, request));
    }

private:
    bool UsesMaterialConstants() const
    {
        return m_Pipeline != nullptr && m_Context.IsGraphicsPipelineBound() == true &&
            m_Pipeline->GetSpecification().BindingLayout ==
                RHIGraphicsBindingLayout::SceneMaterialConstants;
    }

    bool UsesScreenPass() const
    {
        return m_Pipeline != nullptr && m_Context.IsGraphicsPipelineBound() == true &&
            m_Pipeline->GetSpecification().BindingLayout == RHIGraphicsBindingLayout::ScreenPass;
    }

    bool Record(bool success)
    {
        if (success == false)
        {
            m_Context.AbortFrame();
        }
        return success;
    }

    DX12SceneContext& m_Context;
    Ref<DX12SceneGraphicsPipeline> m_Pipeline;
    bool m_ScreenPassReady = false;
};

} // namespace Raven
