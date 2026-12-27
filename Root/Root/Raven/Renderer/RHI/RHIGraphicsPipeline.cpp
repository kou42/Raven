#include "Raven/Renderer/RHI/RHIGraphicsPipeline.h"

#include <algorithm>

namespace Raven
{

bool RHIGraphicsPipelineSpecification::HasSamePipelineKey(
    const RHIGraphicsPipelineSpecification& other) const
{
    // DebugNameはラベル専用です。ShaderのPath・Revision・内容と、生成結果に影響する仕様を比較します。
    return VertexShader == other.VertexShader && FragmentShader == other.FragmentShader &&
        VertexBindings == other.VertexBindings && VertexAttributes == other.VertexAttributes &&
        BindingLayout == other.BindingLayout && Topology == other.Topology && Cull == other.Cull &&
        FrontFaceMode == other.FrontFaceMode && DepthCompare == other.DepthCompare &&
        DepthTest == other.DepthTest && DepthWrite == other.DepthWrite && Blend == other.Blend &&
        AlphaBlend == other.AlphaBlend && BlendMode == other.BlendMode && GetTarget() == other.GetTarget();
}

std::shared_ptr<RHIGraphicsPipeline> RHIGraphicsPipelineCache::Find(
    const RHIContextIdentity& identity, const RHIGraphicsPipelineSpecification& specification)
{
    std::erase_if(m_Entries, [](const Entry& entry)
    {
        return entry.Pipeline.expired() || entry.Identity.IsLive() == false;
    });
    if (identity.IsLive() == false)
    {
        return nullptr;
    }

    const auto domain = identity.SharingDomain.lock();
    const auto context = identity.Context.lock();
    for (const Entry& entry : m_Entries)
    {
        if (entry.Identity.SharingDomain.lock() != domain || entry.Identity.Context.lock() != context)
        {
            continue;
        }
        const auto pipeline = entry.Pipeline.lock();
        if (pipeline != nullptr && pipeline->GetSpecification().HasSamePipelineKey(specification))
        {
            return pipeline;
        }
    }
    return nullptr;
}

void RHIGraphicsPipelineCache::Remember(const RHIContextIdentity& identity,
    const std::shared_ptr<RHIGraphicsPipeline>& pipeline)
{
    if (identity.IsLive() == true && pipeline != nullptr)
    {
        m_Entries.push_back({identity, pipeline});
    }
}

void RHIGraphicsPipelineCache::Clear()
{
    m_Entries.clear();
}

} // namespace Raven
