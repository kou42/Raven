#pragma once

#include "Raven/Renderer/RHI/RHICompute.h"

#include <atomic>

namespace Raven
{

// ContextがFrame Slotへ保持する記録単位です。DescriptorやReadbackが
// Encoderの呼び出し元から解放されても、記録後はこのFrameが所有します。
class RHIExplicitComputeFrame final : public RHIComputeFrameWork,
    public std::enable_shared_from_this<RHIExplicitComputeFrame>
{
public:
    using RecordFunction = std::function<bool(RHIExplicitComputeFrame&)>;
    explicit RHIExplicitComputeFrame(RecordFunction record);
    bool Record() override;
    void Complete(bool gpuCompleted) noexcept override;
    void Retain(Ref<void> resource);
    void OnCompletion(std::function<void(bool)> completion);
    Ref<RHIComputeCompletion> TrackCompletion();

private:
    RecordFunction m_Record;
    std::vector<Ref<void>> m_Resources;
    std::vector<std::function<void(bool)>> m_Completions;
};

class RHICompletedComputeTimestamp final : public RHIComputeTimestamp
{
public:
    void Complete(bool success, double nanoseconds) noexcept;
    RHIComputeReadbackStatus Poll(double& nanoseconds) override;

private:
    std::atomic<RHIComputeReadbackStatus> m_Status{RHIComputeReadbackStatus::Pending};
    double m_Nanoseconds = 0.0;
};

} // namespace Raven
