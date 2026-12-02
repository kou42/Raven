#include "Raven/Renderer/Compute/GPUIndirectArguments.h"

#include <algorithm>
#include <limits>

namespace Raven
{
GPUIndirectArguments::GPUIndirectArguments(Ref<GPUComputeResources> resources,
    const RHIComputeCapabilities& capabilities)
    : m_Resources(std::move(resources)), m_Capabilities(capabilities)
{
}

bool GPUIndirectArguments::Prepare(RHIComputePipelineSpecification shader, std::uint32_t capacity,
    std::uint32_t consumerLocalSize, std::uint32_t verticesPerInstance)
{
    if (m_Pipeline != nullptr || m_Resources == nullptr || m_Capabilities.Supported == false ||
        m_Capabilities.MaxStorageBufferSlots < 5 || m_Capabilities.MaxGroups[0] == 0 ||
        consumerLocalSize == 0 || consumerLocalSize > m_Capabilities.MaxLocalSize[0] ||
        consumerLocalSize > m_Capabilities.MaxInvocations || verticesPerInstance == 0 ||
        verticesPerInstance > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()))
    {
        return false;
    }
    const auto dispatchLimit = static_cast<std::uint64_t>(m_Capabilities.MaxGroups[0]) * consumerLocalSize;
    const auto limit = static_cast<std::uint32_t>(std::min({static_cast<std::uint64_t>(capacity), dispatchLimit,
        static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())}));
    shader.LocalSize = {1, 1, 1};
    shader.Layout = {
        {0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
        {2, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
        {3, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
        {4, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read}
    };
    auto pipeline = m_Resources->AcquirePipeline(shader);
    if (pipeline == nullptr)
    {
        return false;
    }
    const auto& encoder = m_Resources->GetEncoder();
    auto dispatch = m_Capabilities.SupportsIndirectDispatch ? encoder->CreateIndirectBuffer(RHIIndirectCommand::Dispatch) :
        encoder->CreateStorageBuffer(RHIIndirectCommandBytes(RHIIndirectCommand::Dispatch), nullptr);
    auto draw = m_Capabilities.SupportsIndirectDraw ? encoder->CreateIndirectBuffer(RHIIndirectCommand::Draw) :
        encoder->CreateStorageBuffer(RHIIndirectCommandBytes(RHIIndirectCommand::Draw), nullptr);
    auto effectiveCount = encoder->CreateStorageBuffer(sizeof(std::uint32_t), nullptr);
    const std::uint32_t parameters[] = {limit, consumerLocalSize, verticesPerInstance};
    auto constants = encoder->CreateStorageBuffer(sizeof(parameters), parameters);
    if (dispatch == nullptr || draw == nullptr || effectiveCount == nullptr || constants == nullptr)
    {
        return false;
    }
    m_Dispatch = std::move(dispatch);
    m_Draw = std::move(draw);
    m_EffectiveCount = std::move(effectiveCount);
    m_Parameters = std::move(constants);
    m_Pipeline = std::move(pipeline);
    m_Limit = limit;
    m_GroupLimit = 1u + (std::max(1u, limit) - 1u) / consumerLocalSize;
    m_VerticesPerInstance = verticesPerInstance;
    return true;
}

bool GPUIndirectArguments::Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& writtenCount) const
{
    if (m_Pipeline == nullptr || m_Resources->GetEncoder().get() != &encoder || writtenCount == nullptr ||
        writtenCount == m_EffectiveCount)
    {
        return false;
    }
    const RHIComputeBinding bindings[] = {{0, writtenCount}, {1, m_Dispatch}, {2, m_Draw},
        {3, m_EffectiveCount}, {4, m_Parameters}};
    return encoder.Dispatch(m_Pipeline, bindings, {1, 1, 1}) &&
        encoder.Barrier(RHIComputeConsumer::Storage) && encoder.Barrier(RHIComputeConsumer::GraphicsStorage) &&
        (m_Capabilities.SupportsIndirectDispatch == false || encoder.PrepareIndirect(m_Dispatch)) &&
        (m_Capabilities.SupportsIndirectDraw == false || encoder.PrepareIndirect(m_Draw));
}

bool GPUIndirectArguments::Dispatch(RHIComputeCommandEncoder& encoder, const Ref<RHIComputePipeline>& pipeline,
    std::span<const RHIComputeBinding> bindings) const
{
    if (m_Pipeline == nullptr || m_Resources->GetEncoder().get() != &encoder)
    {
        return false;
    }
    return m_Capabilities.SupportsIndirectDispatch ? encoder.DispatchIndirect(pipeline, bindings, m_Dispatch) :
        encoder.Dispatch(pipeline, bindings, {m_GroupLimit, 1, 1});
}

bool GPUIndirectArguments::Draw(RHIComputeCommandEncoder& encoder) const
{
    if (m_Pipeline == nullptr || m_Resources->GetEncoder().get() != &encoder)
    {
        return false;
    }
    return m_Capabilities.SupportsIndirectDraw ? encoder.DrawIndirect(m_Draw) :
        encoder.DrawInstanced(m_VerticesPerInstance, m_Limit);
}

const Ref<RHIComputeResource>& GPUIndirectArguments::GetEffectiveCount() const
{
    return m_EffectiveCount;
}
} // namespace Raven
