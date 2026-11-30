#include "Raven/Renderer/Compute/GPUParallelReduction.h"

#include <algorithm>
#include <limits>

namespace Raven
{
namespace
{
constexpr std::uint32_t LocalSize = 64;
constexpr std::size_t WordBytes = sizeof(std::uint32_t);
} // namespace

GPUParallelReduction::GPUParallelReduction(Ref<GPUComputeResources> resources,
    const RHIComputeCapabilities& capabilities)
    : m_Resources(std::move(resources)), m_Capabilities(capabilities)
{
}

GPUParallelReduction::~GPUParallelReduction()
{
    DiscardScratch();
}

bool GPUParallelReduction::Prepare(RHIComputePipelineSpecification shader, std::uint32_t count,
    GPUReductionType type, GPUReductionOperation operation)
{
    if (m_Resources == nullptr || m_Pipeline != nullptr || count == 0 ||
        type > GPUReductionType::Float32 || operation > GPUReductionOperation::Max ||
        m_Capabilities.Supported == false || m_Capabilities.MaxLocalSize[0] < LocalSize ||
        m_Capabilities.MaxInvocations < LocalSize || m_Capabilities.MaxStorageBufferSlots < 3 ||
        m_Resources->QueryScratchBytes(count, WordBytes) == 0)
    {
        return false;
    }
    const auto maxGroups = std::min(m_Capabilities.MaxGroups[0],
        std::numeric_limits<std::uint32_t>::max() / LocalSize);
    if (maxGroups == 0)
    {
        return false;
    }
    shader.LocalSize = {LocalSize, 1, 1};
    shader.Layout = {
        {0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
        {2, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read}
    };
    auto pipeline = m_Resources->AcquirePipeline(shader);
    if (pipeline == nullptr)
    {
        return false;
    }
    const auto& encoder = m_Resources->GetEncoder();
    auto result = encoder->CreateStorageBuffer(WordBytes, nullptr);
    if (result == nullptr)
    {
        return false;
    }
    std::vector<Pass> passes;
    std::array<std::size_t, 2> scratchBytes{};
    for (;;)
    {
        const auto groups = std::min(1u + (count - 1u) / LocalSize, maxGroups);
        // Scratch の実容量は貸し出し要求より大きいことがある。各段に有効要素数を渡す。
        const std::uint32_t parameters[] = {
            count, static_cast<std::uint32_t>(type), static_cast<std::uint32_t>(operation), groups
        };
        auto buffer = encoder->CreateStorageBuffer(sizeof(parameters), parameters);
        if (buffer == nullptr)
        {
            return false;
        }
        const auto slot = passes.size() % scratchBytes.size();
        passes.push_back({groups, std::move(buffer)});
        if (groups == 1)
        {
            break;
        }
        scratchBytes[slot] = std::max(scratchBytes[slot], m_Resources->QueryScratchBytes(groups, WordBytes));
        count = groups;
    }
    m_Pipeline = std::move(pipeline);
    m_Result = std::move(result);
    m_Passes = std::move(passes);
    m_ScratchBytes = scratchBytes;
    return true;
}

bool GPUParallelReduction::PrepareScratch()
{
    if (m_Pipeline == nullptr || m_IsScratchPrepared)
    {
        return false;
    }
    for (std::size_t slot = 0; slot < m_Scratch.size(); ++slot)
    {
        if (m_ScratchBytes[slot] != 0)
        {
            m_Scratch[slot] = m_Resources->AcquireScratch(m_ScratchBytes[slot]);
            if (m_Scratch[slot] == nullptr)
            {
                DiscardScratch();
                return false;
            }
        }
    }
    m_IsScratchPrepared = true;
    return true;
}

bool GPUParallelReduction::Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& input)
{
    if (m_IsScratchPrepared == false || m_Resources->GetEncoder().get() != &encoder ||
        input == nullptr || input == m_Result)
    {
        return false;
    }
    bool isRecorded = true;
    for (std::size_t index = 0; index < m_Passes.size(); ++index)
    {
        const auto& pass = m_Passes[index];
        const auto& source = index == 0 ? input : m_Scratch[(index - 1) % m_Scratch.size()];
        const auto& target = pass.m_Groups == 1 ? m_Result : m_Scratch[index % m_Scratch.size()];
        const RHIComputeBinding bindings[] = {{0, source}, {1, target}, {2, pass.m_Parameters}};
        if (encoder.Dispatch(m_Pipeline, bindings, {pass.m_Groups, 1, 1}) == false ||
            encoder.Barrier(RHIComputeConsumer::Storage) == false)
        {
            isRecorded = false;
            break;
        }
    }
    // 部分記録の失敗でも、既に発行した Dispatch が終わるまで Scratch の再利用を防ぐ。
    for (auto& buffer : m_Scratch)
    {
        if (buffer != nullptr && m_Resources->RetireScratch(buffer) == false)
        {
            isRecorded = false;
        }
    }
    m_IsScratchPrepared = false;
    return isRecorded;
}

const Ref<RHIComputeResource>& GPUParallelReduction::GetResult() const
{
    return m_Result;
}

void GPUParallelReduction::DiscardScratch()
{
    for (auto& buffer : m_Scratch)
    {
        if (buffer != nullptr)
        {
            m_Resources->DiscardScratch(buffer);
        }
    }
    m_IsScratchPrepared = false;
}
} // namespace Raven
