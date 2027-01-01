#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

#include <utility>

namespace Raven
{
namespace
{
class FrameCompletion final : public RHIComputeCompletion
{
public:
    explicit FrameCompletion(std::weak_ptr<RHIComputeProgress> progress)
        : m_Progress(std::move(progress))
    {
    }

    RHIComputeReadbackStatus Poll() const override
    {
        AdvancePendingCompute(m_Status.load(), m_Progress);
        return m_Status.load();
    }

    void Complete(bool isGpuCompleted)
    {
        m_Status = isGpuCompleted ? RHIComputeReadbackStatus::Ready : RHIComputeReadbackStatus::Failed;
    }

private:
    std::weak_ptr<RHIComputeProgress> m_Progress;
    std::atomic<RHIComputeReadbackStatus> m_Status{RHIComputeReadbackStatus::Pending};
};
} // namespace

RHIExplicitComputeFrame::RHIExplicitComputeFrame(RecordFunction record, std::weak_ptr<RHIComputeProgress> progress)
    : m_Record(std::move(record)), m_Progress(std::move(progress))
{
}

bool RHIExplicitComputeFrame::Record()
{
    return m_Record(*this);
}

void RHIExplicitComputeFrame::Complete(bool gpuCompleted) noexcept
{
    auto completions = std::exchange(m_Completions, {});
    for (const auto& completion : completions)
    {
        completion(gpuCompleted);
    }
    if (gpuCompleted == true)
    {
        m_Resources.clear();
    }
    else if (completions.empty() == false)
    {
        // 完了を確認できない場合はContextがFrameを破棄するまで参照を保持します。
        // 通知の処理も、GPUが書き込み中の読み戻し先を所有しているため、同じように残します。
        m_FailedCompletions = std::move(completions);
    }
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
    auto completion = CreateRef<FrameCompletion>(m_Progress);
    OnCompletion([completion](bool isGpuCompleted)
    {
        completion->Complete(isGpuCompleted);
    });
    return completion;
}

RHICompletedComputeTimestamp::RHICompletedComputeTimestamp(std::weak_ptr<RHIComputeProgress> progress)
    : m_Progress(std::move(progress))
{
}

void RHICompletedComputeTimestamp::Complete(bool success, double nanoseconds) noexcept
{
    m_Nanoseconds = nanoseconds;
    m_Status.store(success ? RHIComputeReadbackStatus::Ready : RHIComputeReadbackStatus::Failed);
}

RHIComputeReadbackStatus RHICompletedComputeTimestamp::Poll(double& nanoseconds)
{
    AdvancePendingCompute(m_Status.load(), m_Progress);
    const auto status = m_Status.load();
    if (status == RHIComputeReadbackStatus::Ready)
    {
        nanoseconds = m_Nanoseconds;
    }
    return status;
}

void AdvancePendingCompute(RHIComputeReadbackStatus status, const std::weak_ptr<RHIComputeProgress>& progress)
{
    if (status != RHIComputeReadbackStatus::Pending)
    {
        return;
    }
    if (const auto owner = progress.lock())
    {
        owner->Advance();
    }
}

} // namespace Raven
