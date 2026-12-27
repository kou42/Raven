#include "Raven/Renderer/RHI/RHIDrawStatistics.h"

namespace Raven
{

void RHIDrawStatistics::Record(uint32_t indexCount, PrimitiveTopology topology)
{
    ++DrawCalls;
    IndexCount += indexCount;
    if (topology == PrimitiveTopology::Triangles)
    {
        TriangleCount += indexCount / 3u;
    }
}

void RHIDrawStatistics::Add(const RHIDrawStatistics& other)
{
    DrawCalls += other.DrawCalls;
    IndexCount += other.IndexCount;
    TriangleCount += other.TriangleCount;
}

RHIStatisticsCommandList::RHIStatisticsCommandList(RHISceneCommandList& target, RHIDrawScope scope)
    : m_Target(target), m_BaseScope(scope), m_Scope(scope), m_ScopeBeforePicking(scope)
{
}

const RHIDrawStatistics& RHIStatisticsCommandList::GetStatistics(RHIDrawScope scope) const
{
    return m_Statistics[static_cast<std::size_t>(scope)];
}

bool RHIStatisticsCommandList::SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    return m_Target.SetViewport(x, y, width, height);
}

bool RHIStatisticsCommandList::SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    return m_Target.SetScissor(x, y, width, height);
}

bool RHIStatisticsCommandList::DisableScissor()
{
    return m_Target.DisableScissor();
}

bool RHIStatisticsCommandList::ClearColor(const float color[4])
{
    return m_Target.ClearColor(color);
}

bool RHIStatisticsCommandList::BindPipeline(const Ref<RHIGraphicsPipeline>& pipeline)
{
    if (m_Target.BindPipeline(pipeline) == false)
    {
        return false;
    }
    m_Topology = pipeline != nullptr ? pipeline->GetSpecification().Topology : PrimitiveTopology::None;
    return true;
}

bool RHIStatisticsCommandList::BindMaterial(const RHIMaterialProperties& material)
{
    return m_Target.BindMaterial(material);
}

bool RHIStatisticsCommandList::SetClipTransform(const std::array<float, 16>& transform)
{
    return m_Target.SetClipTransform(transform);
}

bool RHIStatisticsCommandList::SetNormalTransform(
    const std::array<float, RHISceneMaterialConstants::NormalTransformFloatCount>& transform)
{
    return m_Target.SetNormalTransform(transform);
}

bool RHIStatisticsCommandList::SetEntityID(std::int32_t entityID)
{
    return m_Target.SetEntityID(entityID);
}

bool RHIStatisticsCommandList::DrawIndexed(const Ref<RHIBuffer>& vertexBuffer,
    const Ref<RHIBuffer>& indexBuffer, uint32_t indexCount, uint32_t firstIndex)
{
    if (m_Target.DrawIndexed(vertexBuffer, indexBuffer, indexCount, firstIndex) == false)
    {
        return false;
    }
    m_Statistics[static_cast<std::size_t>(m_Scope)].Record(indexCount, m_Topology);
    return true;
}

bool RHIStatisticsCommandList::BindScreenPass(const Ref<RHITexture>& first,
    const Ref<RHITexture>& second, const RHIScreenPassConstants& constants)
{
    return m_Target.BindScreenPass(first, second, constants);
}

bool RHIStatisticsCommandList::Draw(uint32_t vertexCount)
{
    if (m_Target.Draw(vertexCount) == false)
    {
        return false;
    }
    m_Statistics[static_cast<std::size_t>(m_Scope)].Record(vertexCount, m_Topology);
    return true;
}

bool RHIStatisticsCommandList::BeginOffscreenSequence()
{
    return m_Target.BeginOffscreenSequence();
}

bool RHIStatisticsCommandList::EndOffscreenSequence()
{
    return m_Target.EndOffscreenSequence();
}

bool RHIStatisticsCommandList::MeasureGpuTime(
    const std::function<bool(RHISceneCommandList&)>& work, Ref<RHIComputeTimestamp>& timestamp)
{
    // work内のDrawも数えるため、転送先ではなくこのCommandListを渡します。
    return m_Target.MeasureGpuTime([this, &work](RHISceneCommandList&) { return work(*this); }, timestamp);
}

bool RHIStatisticsCommandList::BeginOffscreenRenderTarget(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4])
{
    if (m_Target.BeginOffscreenRenderTarget(renderTarget, clearColor) == false)
    {
        return false;
    }
    m_Scope = RHIDrawScope::Offscreen;
    return true;
}

bool RHIStatisticsCommandList::EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    if (m_Target.EndOffscreenRenderTarget(renderTarget) == false)
    {
        return false;
    }
    m_Scope = m_BaseScope;
    return true;
}

bool RHIStatisticsCommandList::BeginEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request)
{
    if (m_Target.BeginEntityPickingPass(renderTarget, request) == false)
    {
        return false;
    }
    // Pickingも専用のoff-screen Attachmentへ描画します。
    m_ScopeBeforePicking = m_Scope;
    m_Scope = RHIDrawScope::Offscreen;
    return true;
}

bool RHIStatisticsCommandList::EndEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request)
{
    if (m_Target.EndEntityPickingPass(renderTarget, request) == false)
    {
        return false;
    }
    m_Scope = m_ScopeBeforePicking;
    return true;
}

} // namespace Raven
