#include "Raven/Renderer/Compute/GPUFourierTransform.h"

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
        shader.OpenGLSource.empty() == true || std::has_single_bit(length) == false || length > maxLength ||
        batches == 0 || capabilities.Supported == false || capabilities.MaxGroups[0] < batches ||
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
    const std::uint32_t parameters[] = {length, static_cast<std::uint32_t>(std::countr_zero(length)),
        isInverse ? 1u : 0u};
    auto parameterBuffer = resources->GetEncoder()->CreateStorageBuffer(sizeof(parameters), parameters);
    if (parameterBuffer == nullptr)
    {
        return false;
    }
    m_Resources = std::move(resources);
    m_Pipeline = std::move(pipeline);
    m_Parameters = std::move(parameterBuffer);
    m_Batches = batches;
    m_RequiredBytes = bytes;
    return true;
}

bool GPUFourierTransform::Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& data) const
{
    if (m_Pipeline == nullptr || m_Resources->GetEncoder().get() != &encoder || data == nullptr)
    {
        return false;
    }
    const RHIComputeBinding bindings[] = {{0, data}, {1, m_Parameters}};
    return encoder.Dispatch(m_Pipeline, bindings, {m_Batches, 1, 1}) &&
        encoder.Barrier(RHIComputeConsumer::Storage);
}

std::size_t GPUFourierTransform::GetRequiredBytes() const
{
    return m_RequiredBytes;
}
}
