#pragma once

#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

#include <array>
#include <cstdint>

namespace Raven
{

// 描画先による統計の区分です。UIやSelection Outlineも、実際に描いた描画先へ計上します。
enum class RHIDrawScope
{
    Main = 0,
    Offscreen,
    AuxiliaryWindow
};

struct RHIDrawStatistics
{
    uint32_t DrawCalls = 0;
    uint32_t IndexCount = 0;
    uint32_t TriangleCount = 0;

    // TriangleCountはTriangle Listだけを対象にします。
    // LinesとPointsはDrawCalls/IndexCountには含め、三角形数へは加算しません。
    // 頂点Bufferを使わないDrawは、頂点数をindexCountとして渡します。
    void Record(uint32_t indexCount, PrimitiveTopology topology);
    void Add(const RHIDrawStatistics& other);
};

// 別のCommandListへ全命令をそのまま渡し、成功したDrawだけを描画先別に数えます。
// 記録しただけではRendererの統計へ反映しません。Frameが成立した後に呼び出し側が反映します。
class RHIStatisticsCommandList final : public RHISceneCommandList
{
public:
    RHIStatisticsCommandList(RHISceneCommandList& target, RHIDrawScope scope);

    const RHIDrawStatistics& GetStatistics(RHIDrawScope scope) const;

    bool SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height) override;
    bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) override;
    bool DisableScissor() override;
    bool ClearColor(const float color[4]) override;
    bool BindPipeline(const Ref<RHIGraphicsPipeline>& pipeline) override;
    bool BindMaterial(const RHIMaterialProperties& material) override;
    bool SetClipTransform(const std::array<float, 16>& transform) override;
    bool SetNormalTransform(const std::array<float,
        RHISceneMaterialConstants::NormalTransformFloatCount>& transform) override;
    bool SetEntityID(std::int32_t entityID) override;
    bool DrawIndexed(const Ref<RHIBuffer>& vertexBuffer, const Ref<RHIBuffer>& indexBuffer,
        uint32_t indexCount, uint32_t firstIndex = 0) override;
    bool BindScreenPass(const Ref<RHITexture>& first, const Ref<RHITexture>& second,
        const RHIScreenPassConstants& constants) override;
    bool Draw(uint32_t vertexCount) override;
    bool BeginOffscreenSequence() override;
    bool EndOffscreenSequence() override;
    bool MeasureGpuTime(const std::function<bool(RHISceneCommandList&)>& work,
        Ref<RHIComputeTimestamp>& timestamp) override;
    bool BeginOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4]) override;
    bool EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>& renderTarget) override;
    bool BeginEntityPickingPass(const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request) override;
    bool EndEntityPickingPass(const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request) override;

private:
    RHISceneCommandList& m_Target;
    RHIDrawScope m_BaseScope;
    RHIDrawScope m_Scope;
    RHIDrawScope m_ScopeBeforePicking;
    PrimitiveTopology m_Topology = PrimitiveTopology::None;
    std::array<RHIDrawStatistics, 3> m_Statistics{};
};

} // namespace Raven
