#pragma once

#include "Raven/UI/Rendering/ExplicitUIRenderer.h"
#include "Raven/UI/Rendering/UIRenderer.h"

namespace Raven
{

class RHIDevice;
class RHIShaderAsset;

// OpenGLはUIContextのEndFrame内で描画を完了するため、共通のUI描画をその場で記録します。
// 描画先は、記録中のFrameが持つWindowの既定Framebufferです。
class OpenGLUIRenderer final : public UIRenderer
{
public:
    OpenGLUIRenderer() = default;
    ~OpenGLUIRenderer() override = default;

    void Render(
        const UIDrawList& drawList,
        const math::Vec2& viewportSize,
        const math::Vec2& framebufferSize) override;

    const UIGeometryBufferStatistics& GetBufferStatistics() const
    {
        return m_Renderer.GetBufferStatistics();
    }

private:
    void RenderToWindow(const UIDrawList& drawList, const math::Vec2& viewportSize,
        uint32_t framebufferWidth, uint32_t framebufferHeight);
    // 描けない理由を返します。描ける場合はnullptrです。
    const char* PreparePipeline(RHIDevice& device);
    void ReportUnavailable(const char* pReason);

    ExplicitUIRenderer m_Renderer;
    Ref<RHIShaderAsset> m_VertexShader;
    Ref<RHIShaderAsset> m_FragmentShader;
    Ref<RHIGraphicsPipeline> m_Pipeline;
    bool m_ShadersRequested = false;
    bool m_ReportedUnavailable = false;
};

} // namespace Raven
