#include "Raven/Renderer/Compute/GPUFourierTransform.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace Raven
{
bool GPUFourierTransform::Prepare(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities,
    RHIComputePipelineSpecification shader, std::uint32_t length, std::uint32_t batches, bool isInverse)
{
    constexpr std::uint32_t localSize = 128;
    constexpr std::uint32_t maxLength = 2 * localSize;
    constexpr std::size_t elementBytes = 2 * sizeof(float);
    if (m_Pipeline != nullptr || resources == nullptr || resources->GetEncoder() == nullptr ||
        std::has_single_bit(length) == false || length > maxLength ||
        batches == 0 || batches > 65536 || capabilities.Supported == false || capabilities.MaxGroups[0] == 0 ||
        capabilities.MaxInvocations < localSize || capabilities.MaxLocalSize[0] < localSize ||
        capabilities.MaxStorageBufferSlots < 2 || batches > std::numeric_limits<std::uint32_t>::max() / length)
    {
        return false;
    }
    const auto bytes = resources->QueryScratchBytes(static_cast<std::size_t>(length) * batches, elementBytes);
    if (bytes == 0)
    {
        return false;
    }
    shader.LocalSize = {localSize, 1, 1};
    shader.Layout = {{0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::ReadWrite},
                     {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read}};
    auto pipeline = resources->AcquirePipeline(shader);
    if (pipeline == nullptr)
    {
        return false;
    }
    std::vector<Pass> passes;
    for (std::uint32_t base = 0; base < batches;)
    {
        const auto groups = std::min(batches - base, capabilities.MaxGroups[0]);
        const std::uint32_t parameters[] = {length, static_cast<std::uint32_t>(std::countr_zero(length)),
            isInverse ? 1u : 0u, base};
        auto parameterBuffer = resources->GetEncoder()->CreateStorageBuffer(sizeof(parameters), parameters);
        if (parameterBuffer == nullptr)
        {
            return false;
        }
        passes.push_back({std::move(parameterBuffer), groups});
        base += groups;
    }
    m_Resources = std::move(resources);
    m_Pipeline = std::move(pipeline);
    m_Passes = std::move(passes);
    m_RequiredBytes = bytes;
    return true;
}

bool GPUFourierTransform::Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& data) const
{
    if (m_Pipeline == nullptr || m_Resources->GetEncoder().get() != &encoder || data == nullptr)
    {
        return false;
    }
    for (const auto& pass : m_Passes)
    {
        const RHIComputeBinding bindings[] = {{0, data}, {1, pass.m_Parameters}};
        if (encoder.Dispatch(m_Pipeline, bindings, {pass.m_Groups, 1, 1}) == false ||
            encoder.Barrier(RHIComputeConsumer::Storage) == false)
        {
            return false;
        }
    }
    return true;
}

std::size_t GPUFourierTransform::GetRequiredBytes() const
{
    return m_RequiredBytes;
}
}
