#include "Raven/Physics/Numerical/Execution/GPUAMRDiffusion1D.h"

#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace Raven::ph::numerical
{
namespace
{
constexpr std::uint32_t LocalSize = 64;
constexpr std::size_t FluxBytes = 2 * sizeof(float);

bool IsPackable(double value)
{
    return std::isfinite(value) && std::abs(value) <= std::numeric_limits<float>::max() &&
        (value == 0.0 || std::isnormal(static_cast<float>(value)));
}
}

GPUAMRDiffusion1D::GPUAMRDiffusion1D(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities)
    : m_Resources(std::move(resources)), m_Capabilities(capabilities)
{
}

bool GPUAMRDiffusion1D::Prepare(const GPUAMRGridResources& input, double rootWidth, double diffusivity, double dt,
    RHIComputePipelineSpecification shader)
{
    if (m_State != State::Empty || m_Resources == nullptr || m_Resources->GetEncoder() == nullptr || input.m_LevelBytes != 32 ||
        input.m_EncoderIdentity.lock() != m_Resources->GetEncoder()->GetIdentity().lock() ||
        input.m_Levels == nullptr || input.m_Values == nullptr ||
        std::isfinite(rootWidth) == false || rootWidth <= 0.0 || std::isfinite(diffusivity) == false ||
        diffusivity < 0.0 || std::isfinite(dt) == false || dt <= 0.0 || std::isfinite(input.GetTime() + dt) == false ||
        input.GetTime() + dt <= input.GetTime() || m_Capabilities.Supported == false ||
        m_Capabilities.MaxStorageBufferSlots < 5 || m_Capabilities.MaxLocalSize[0] < LocalSize ||
        m_Capabilities.MaxInvocations < LocalSize ||
        input.m_ValueBytes > std::numeric_limits<std::uint32_t>::max() - FluxBytes)
    {
        return false;
    }

    const double coarseWeight = ((dt * diffusivity) / rootWidth) / rootWidth;
    const double fineWeight = 2.0 * coarseWeight;
    const double fluxScale = ((dt * diffusivity) / rootWidth) * (2.0 / 3.0);
    constexpr double limit = std::numeric_limits<float>::max() / 16.0;
    // 差分・流束和の中間値が FP32 の有限範囲に収まる入力を受け付ける。
    if (IsPackable(coarseWeight) == false || IsPackable(fineWeight) == false || fineWeight > 0.5 ||
        IsPackable(fluxScale) == false || input.m_MaxMagnitude > limit || input.m_MaxMagnitude * fluxScale > limit)
    {
        return false;
    }
    const auto bytes = input.m_ValueBytes + FluxBytes;
    const auto groups = [](std::uint32_t count) { return (count + LocalSize - 1) / LocalSize; };
    const std::array dispatchGroups{ groups(input.m_FinestCellCount), groups(input.m_FinestCellCount), groups(input.m_RootCellCount) };
    const auto& encoder = m_Resources->GetEncoder();
    if (encoder->CanPrepareResources() == false || bytes > m_Capabilities.MaxStorageBufferBytes ||
        dispatchGroups[0] > m_Capabilities.MaxGroups[0] || dispatchGroups[2] > m_Capabilities.MaxGroups[0])
    {
        return false;
    }

    using Type = RHIComputeBindingType;
    using Access = RHIComputeAccess;
    shader.LocalSize = { LocalSize, 1, 1 };
    shader.Layout = { { 0, Type::StorageBuffer, Access::Read }, { 1, Type::StorageBuffer, Access::Read },
        { 2, Type::StorageBuffer, Access::Read }, { 3, Type::StorageBuffer, Access::ReadWrite },
        { 4, Type::StorageBuffer, Access::Read } };
    auto pipeline = m_Resources->AcquirePipeline(shader);
    auto intermediate = encoder->CreateStorageBuffer(input.m_ValueBytes, nullptr);
    auto result = encoder->CreateStorageBuffer(bytes, nullptr);
    std::array<Ref<RHIComputeResource>, 3> parameters;
    for (std::uint32_t pass = 0; pass < parameters.size(); ++pass)
    {
        const std::array words{ pass, std::bit_cast<std::uint32_t>(static_cast<float>(coarseWeight)),
            std::bit_cast<std::uint32_t>(static_cast<float>(fineWeight)),
            std::bit_cast<std::uint32_t>(static_cast<float>(fluxScale)) };
        parameters[pass] = encoder->CreateStorageBuffer(sizeof(words), words.data());
        if (parameters[pass] == nullptr)
        {
            return false;
        }
    }
    if (pipeline == nullptr || intermediate == nullptr || result == nullptr)
    {
        return false;
    }

    m_Pipeline = std::move(pipeline);
    m_Levels = input.m_Levels;
    m_Initial = input.m_Values;
    m_Intermediate = std::move(intermediate);
    m_Result = std::move(result);
    m_Parameters = std::move(parameters);
    m_Groups = dispatchGroups;
    m_ResultBytes = bytes;
    m_State = State::Prepared;
    return true;
}

bool GPUAMRDiffusion1D::Record(RHIComputeCommandEncoder& encoder)
{
    if (m_State != State::Prepared || m_Resources->GetEncoder().get() != &encoder)
    {
        return false;
    }
    // 途中の失敗でも記録済みコマンドが参照するバッファを保持し、再記録を拒否する。
    m_State = State::Failed;
    for (std::size_t pass = 0; pass < m_Parameters.size(); ++pass)
    {
        const std::array bindings{ RHIComputeBinding{ 0, m_Levels }, RHIComputeBinding{ 1, m_Initial },
            RHIComputeBinding{ 2, pass == 0 ? m_Result : m_Intermediate },
            RHIComputeBinding{ 3, pass == 0 ? m_Intermediate : m_Result }, RHIComputeBinding{ 4, m_Parameters[pass] } };
        if (encoder.Dispatch(m_Pipeline, bindings, { m_Groups[pass], 1, 1 }) == false ||
            encoder.Barrier(RHIComputeConsumer::Storage) == false)
        {
            return false;
        }
    }
    m_State = State::Recorded;
    return true;
}

Ref<RHIComputeResource> GPUAMRDiffusion1D::GetResult() const
{
    return m_State == State::Recorded ? m_Result : nullptr;
}

std::size_t GPUAMRDiffusion1D::GetResultBytes() const
{
    return m_State == State::Recorded ? m_ResultBytes : 0;
}

} // namespace Raven::ph::numerical
