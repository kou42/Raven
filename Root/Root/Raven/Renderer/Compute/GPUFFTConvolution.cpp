#include "Raven/Renderer/Compute/GPUFFTConvolution.h"
#include <bit>
#include <cmath>
#include <algorithm>
namespace Raven
{
bool GPUFFTConvolution::Prepare(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& caps,
                                RHIComputePipelineSpecification fft, RHIComputePipelineSpecification multiply,
                                std::uint32_t length, std::uint32_t batches, std::span<const float> input,
                                std::span<const float> kernel)
{
    if (m_Resources != nullptr || resources == nullptr || resources->GetEncoder() == nullptr ||
        !std::has_single_bit(length) || length > 256 || batches == 0 || batches > 65536 ||
        input.size() != static_cast<std::size_t>(length) * batches * 2 || kernel.size() != length * 2 ||
        caps.MaxGroups[0] == 0 || caps.MaxStorageBufferSlots < 3 ||
        std::any_of(
            input.begin(), input.end(), [](float x) { return !std::isfinite(x); }) ||
        std::any_of(kernel.begin(), kernel.end(), [](float x) { return !std::isfinite(x); }))
    {
        return false;
    }
    GPUFFTConvolution prepared;
    if (!prepared.m_Forward.Prepare(resources, caps, fft, length, batches, false) ||
        !prepared.m_KernelFFT.Prepare(resources, caps, fft, length, 1, false) ||
        !prepared.m_Inverse.Prepare(resources, caps, fft, length, batches, true))
    {
        return false;
    }
    multiply.LocalSize = {128, 1, 1};
    multiply.Layout = {{0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::ReadWrite},
                       {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
                       {2, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read}};
    prepared.m_Multiply = resources->AcquirePipeline(multiply);
    const auto& encoder = resources->GetEncoder();
    prepared.m_Data = encoder->CreateStorageBuffer(input.size_bytes(), input.data());
    prepared.m_Kernel = encoder->CreateStorageBuffer(kernel.size_bytes(), kernel.data());
    if (prepared.m_Multiply == nullptr || prepared.m_Data == nullptr || prepared.m_Kernel == nullptr)
    {
        return false;
    }
    const auto count = length * batches;
    for (std::uint32_t base = 0; base < count;)
    {
        const auto groups = std::min(1 + (count - base - 1) / 128, caps.MaxGroups[0]);
        const std::uint32_t params[] = {count, length, base};
        auto buffer = encoder->CreateStorageBuffer(sizeof(params), params);
        if (buffer == nullptr)
        {
            return false;
        }
        prepared.m_Passes.push_back({std::move(buffer), groups});
        base += groups * 128;
    }
    prepared.m_Resources = std::move(resources);
    *this = std::move(prepared);
    return true;
}
bool GPUFFTConvolution::Record(RHIComputeCommandEncoder& encoder)
{
    if (m_Resources == nullptr || m_WasRecorded || m_Resources->GetEncoder().get() != &encoder)
    {
        return false;
    }
    m_WasRecorded = true;
    if (!m_Forward.Record(encoder, m_Data) || !m_KernelFFT.Record(encoder, m_Kernel))
    {
        return false;
    }
    for (const auto& pass : m_Passes)
    {
        const RHIComputeBinding bindings[] = {{0, m_Data}, {1, m_Kernel}, {2, pass.m_Parameters}};
        if (!encoder.Dispatch(m_Multiply, bindings, {pass.m_Groups, 1, 1}) ||
            !encoder.Barrier(RHIComputeConsumer::Storage))
        {
            return false;
        }
    }
    if (!m_Inverse.Record(encoder, m_Data))
    {
        return false;
    }
    m_Result = m_Data;
    return true;
}
const Ref<RHIComputeResource>& GPUFFTConvolution::GetResult() const
{
    return m_Result;
}
std::size_t GPUFFTConvolution::GetRequiredBytes() const
{
    return m_Forward.GetRequiredBytes();
}
} // namespace Raven
