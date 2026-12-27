#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

#include <utility>

namespace Raven
{
namespace
{
class FrameCompletion final : public RHIComputeCompletion
{
public:
    RHIComputeReadbackStatus Poll() const override { return m_Status.load(); }

    void Complete(bool isGpuCompleted)
    {
        m_Status = isGpuCompleted ? RHIComputeReadbackStatus::Ready : RHIComputeReadbackStatus::Failed;
    }

private:
    std::atomic<RHIComputeReadbackStatus> m_Status{RHIComputeReadbackStatus::Pending};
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
    const auto completions = std::exchange(m_Completions, {});
    for (const auto& completion : completions)
    {
        completion(gpuCompleted);
    }
    if (gpuCompleted == true)
    {
        m_Resources.clear();
    }
    // 完了を確認できない場合はContextがFrameを破棄するまで参照を保持します。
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
    m_Nanoseconds = nanoseconds;
    m_Status.store(success ? RHIComputeReadbackStatus::Ready : RHIComputeReadbackStatus::Failed);
}

RHIComputeReadbackStatus RHICompletedComputeTimestamp::Poll(double& nanoseconds)
{
    const auto status = m_Status.load();
    if (status == RHIComputeReadbackStatus::Ready)
    {
        nanoseconds = m_Nanoseconds;
    }
    return status;
}

} // namespace Raven
