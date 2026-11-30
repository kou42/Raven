#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

namespace Raven
{
namespace
{
class FrameCompletion final : public RHIComputeCompletion
{
public:
    RHIComputeReadbackStatus Poll() const override { return m_Status; }

    void Complete(bool isGpuCompleted)
    {
        m_Status = isGpuCompleted ? RHIComputeReadbackStatus::Ready : RHIComputeReadbackStatus::Failed;
    }

private:
    RHIComputeReadbackStatus m_Status = RHIComputeReadbackStatus::Pending;
};
} // namespace

RHIExplicitComputeFrame::RHIExplicitComputeFrame(RecordFunction record)
    : m_Record(std::move(record))
{
}

bool RHIExplicitComputeFrame::Record()
{
    return m_Record(*this);
}

void RHIExplicitComputeFrame::Complete(bool gpuCompleted) noexcept
{
    for (const auto& completion : m_Completions)
    {
        completion(gpuCompleted);
    }
    m_Completions.clear();
}

void RHIExplicitComputeFrame::Retain(Ref<void> resource)
{
    m_Resources.push_back(std::move(resource));
}

void RHIExplicitComputeFrame::OnCompletion(std::function<void(bool)> completion)
{
    m_Completions.push_back(std::move(completion));
}

Ref<RHIComputeCompletion> RHIExplicitComputeFrame::TrackCompletion()
{
    auto completion = CreateRef<FrameCompletion>();
    OnCompletion([completion](bool isGpuCompleted)
    {
        completion->Complete(isGpuCompleted);
    });
    return completion;
}

void RHICompletedComputeTimestamp::Complete(bool success, double nanoseconds) noexcept
{
    m_Status = success ? RHIComputeReadbackStatus::Ready : RHIComputeReadbackStatus::Failed;
    m_Nanoseconds = nanoseconds;
}

RHIComputeReadbackStatus RHICompletedComputeTimestamp::Poll(double& nanoseconds)
{
    if (m_Status == RHIComputeReadbackStatus::Ready)
    {
        nanoseconds = m_Nanoseconds;
    }
    return m_Status;
}

} // namespace Raven
