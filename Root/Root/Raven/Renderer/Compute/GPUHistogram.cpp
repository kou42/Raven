#include "Raven/Renderer/Compute/GPUHistogram.h"

#include <algorithm>
#include <limits>

namespace Raven
{
namespace
{
constexpr std::uint32_t WorkgroupSize = 64;
constexpr std::uint32_t MaxBins = 256;
constexpr std::size_t WordBytes = sizeof(std::uint32_t);
}

GPUHistogram::GPUHistogram(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities)
    : m_Resources(std::move(resources)), m_Capabilities(capabilities)
{
}

bool GPUHistogram::Prepare(RHIComputePipelineSpecification shader, std::uint32_t count,
    std::uint32_t binCount, GPUHistogramMode mode)
{
    if (m_Result != nullptr || m_Resources == nullptr || m_Capabilities.Supported == false ||
        binCount == 0 || binCount > MaxBins ||
        (mode != GPUHistogramMode::GlobalAtomic && mode != GPUHistogramMode::Workgroup) ||
        m_Capabilities.MaxLocalSize[0] < WorkgroupSize || m_Capabilities.MaxInvocations < WorkgroupSize ||
        m_Capabilities.MaxStorageBufferSlots < 3 || m_Capabilities.MaxGroups[0] == 0 ||
        m_Resources->QueryScratchBytes(std::max(1u, count), WordBytes) == 0)
    {
        return false;
    }
    const auto resultBytes = m_Resources->QueryScratchBytes(binCount + 1u, WordBytes);
    if (resultBytes == 0)
    {
        return false;
    }
    shader.LocalSize = {WorkgroupSize, 1, 1};
    shader.Layout = {
        {0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::ReadWrite},
        {2, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read}
    };
    auto pipeline = m_Resources->AcquirePipeline(shader);
    if (pipeline == nullptr)
    {
        return false;
    }
    const auto groups = std::min({1u + (std::max(1u, count) - 1u) / WorkgroupSize, m_Capabilities.MaxGroups[0],
        std::numeric_limits<std::uint32_t>::max() / WorkgroupSize});
    const auto& encoder = m_Resources->GetEncoder();
    auto result = encoder->CreateStorageBuffer(resultBytes, nullptr);
    // Clear と Finalize には入力がないが、RHI は全スロットに有効な Buffer を要求する。
    auto dummyInput = encoder->CreateStorageBuffer(WordBytes, nullptr);
    const auto makeParameters = [&](std::uint32_t pass)
    {
        const std::uint32_t parameters[] = {count, binCount, groups * WorkgroupSize, pass};
        return encoder->CreateStorageBuffer(sizeof(parameters), parameters);
    };
    auto clear = makeParameters(0);
    auto accumulate = count != 0 ? makeParameters(static_cast<std::uint32_t>(mode)) : nullptr;
    auto finalize = count != 0 ? makeParameters(3) : nullptr;
    if (result == nullptr || dummyInput == nullptr || clear == nullptr ||
        (count != 0 && (accumulate == nullptr || finalize == nullptr)))
    {
        return false;
    }
    m_Pipeline = std::move(pipeline);
    m_Result = std::move(result);
    m_DummyInput = std::move(dummyInput);
    m_ClearParameters = std::move(clear);
    m_AccumulateParameters = std::move(accumulate);
    m_FinalizeParameters = std::move(finalize);
    m_Count = count;
    m_Groups = groups;
    return true;
}

bool GPUHistogram::Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& input) const
{
    if (m_Result == nullptr || m_Resources->GetEncoder().get() != &encoder ||
        (input == nullptr) != (m_Count == 0) || input == m_Result)
    {
        return false;
    }
    const auto dispatch = [&](const Ref<RHIComputeResource>& source, const Ref<RHIComputeResource>& parameters,
        std::uint32_t groups)
    {
        const RHIComputeBinding bindings[] = {{0, source}, {1, m_Result}, {2, parameters}};
        return encoder.Dispatch(m_Pipeline, bindings, {groups, 1, 1}) && encoder.Barrier(RHIComputeConsumer::Storage);
    };
    return dispatch(m_DummyInput, m_ClearParameters, 1) &&
        (m_Count == 0 || (dispatch(input, m_AccumulateParameters, m_Groups) &&
            dispatch(m_DummyInput, m_FinalizeParameters, 1)));
}

const Ref<RHIComputeResource>& GPUHistogram::GetResult() const
{
    return m_Result;
}
} // namespace Raven
