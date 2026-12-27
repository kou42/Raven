#include "Raven/UI/Rendering/OpenGLUIRenderer.h"

#include "Raven/Assets/RHIShaderAsset.h"
#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHIDrawStatistics.h"
#include "Raven/UI/Core/UIDrawList.h"

#include <cmath>
#include <iostream>
#include <limits>

namespace Raven
{

void OpenGLUIRenderer::Render(
    const UIDrawList& drawList,
    const math::Vec2& viewportSize,
    const math::Vec2& framebufferSize)
{
    if (std::isfinite(framebufferSize.x) == false || std::isfinite(framebufferSize.y) == false ||
        static_cast<double>(framebufferSize.x) > (std::numeric_limits<int32_t>::max)() ||
        static_cast<double>(framebufferSize.y) > (std::numeric_limits<int32_t>::max)() ||
        viewportSize.x <= 0.0f || viewportSize.y <= 0.0f ||
        framebufferSize.x < 1.0f || framebufferSize.y < 1.0f)
    {
        return;
    }
    if (drawList.IsEmpty() == true)
    {
        return;
    }

    // Raven UIは最終Window Overlayなので、直前の描画先によらずWindowへ描きます。
    // 描画先以外の状態は、共通Scene命令が記録の終了時に復元します。
    const RHIRenderTargetState previousTarget = RenderCommand::CaptureRenderTargetState();
    RenderCommand::BindDefaultRenderTarget();
    RenderToWindow(drawList, viewportSize,
        static_cast<uint32_t>(framebufferSize.x), static_cast<uint32_t>(framebufferSize.y));
    RenderCommand::RestoreRenderTargetState(previousTarget);
}

void OpenGLUIRenderer::RenderToWindow(const UIDrawList& drawList, const math::Vec2& viewportSize,
    uint32_t framebufferWidth, uint32_t framebufferHeight)
{
    if (RenderCommand::CanRecordScene() == false)
    {
        ReportUnavailable("no active window frame");
        return;
    }
    RHIDevice& device = *RenderCommand::GetDevice();
    const char* pReason = PreparePipeline(device);
    if (pReason != nullptr)
    {
        ReportUnavailable(pReason);
        return;
    }

    // UIのLayout後にWindowが縮小されたFrameでも、描画先に収まる寸法で描きます。
    const RHIViewport window = RenderCommand::GetSceneFrameViewport();
    if (framebufferWidth > window.Width || framebufferHeight > window.Height)
    {
        framebufferWidth = window.Width;
        framebufferHeight = window.Height;
    }
    if (framebufferWidth == 0u || framebufferHeight == 0u)
    {
        return;
    }

    PreparedExplicitUI prepared;
    if (m_Renderer.Prepare(device, drawList, viewportSize, framebufferWidth, framebufferHeight,
        nullptr, m_Pipeline, prepared) == false)
    {
        // DX12/Vulkanと同じく、UIの準備に失敗したFrameは表示しません。
        std::cerr << "[Raven UI] Frame preparation failed; discarding this frame.\n";
        RenderCommand::AbortSceneFrame();
        return;
    }

    const RHIDrawScope scope = Renderer::GetStatisticsScope();
    RHIDrawStatistics draws;
    // 記録に失敗したFrameは、RecordSceneが破棄します。
    if (RenderCommand::RecordScene([this, &prepared, &draws, scope](RHISceneCommandList& target)
        {
            RHIStatisticsCommandList commands(target, scope);
            if (m_Renderer.Draw(commands, m_Pipeline, prepared) == false)
            {
                return false;
            }
            draws = commands.GetStatistics(scope);
            return true;
        }) == true)
    {
        Renderer::RecordDraws(scope, draws);
    }
}

const char* OpenGLUIRenderer::PreparePipeline(RHIDevice& device)
{
    if (m_ShadersRequested == false)
    {
        // 失敗したFile読み込みを毎Frame繰り返しません。
        m_ShadersRequested = true;
        RHIShaderAssetManager assets;
        m_VertexShader = assets.Load("Raven/Assets/Shaders/Vertex/UI.vert", RHIBackend::OpenGL);
        m_FragmentShader = assets.Load("Raven/Assets/Shaders/Fragment/UI.frag", RHIBackend::OpenGL);
    }
    if (m_VertexShader == nullptr || m_FragmentShader == nullptr)
    {
        return "UI shaders are unavailable";
    }

    RHIGraphicsPipelineTarget target{};
    if (device.GetGraphicsPipelineTarget(target) == false)
    {
        return "window framebuffer format is unsupported";
    }
    if (m_Pipeline != nullptr && m_Pipeline->GetSpecification().GetTarget() == target &&
        (m_Pipeline->HasLifetime() == false || m_Pipeline->IsCompatibleWith(device.GetIdentity()) == true))
    {
        return nullptr;
    }
    return ExplicitUIRenderer::CreatePipeline(device, m_VertexShader->GetBinary(),
        m_FragmentShader->GetBinary(), m_Pipeline) == true ? nullptr : "UI pipeline creation failed";
}

void OpenGLUIRenderer::ReportUnavailable(const char* pReason)
{
    if (m_ReportedUnavailable == false)
    {
        std::cerr << "[Raven UI] UI is not drawn: " << pReason << ".\n";
        m_ReportedUnavailable = true;
    }
}

} // namespace Raven
