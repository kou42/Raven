#pragma once

#include "Raven/Renderer/RHI/RHICompute.h"

#include <atomic>

namespace Raven
{

// 結果を確認するときに、未送信の命令の送信と、完了の回収を進める入口です。
// Contextが所有し、結果側はweak_ptrで参照します。結果がContextより長く残っても、破棄済みのContextには触れません。
class RHIComputeProgress
{
public:
    virtual ~RHIComputeProgress() = default;
    // 待機せずに進めます。完了したFrameのCompleteは、この呼び出しの中で実行される場合があります。
    virtual void Advance() = 0;
};

// ContextがFrame Slotへ保持する記録単位です。DescriptorやReadbackが
// Encoderの呼び出し元から解放されても、記録後はこのFrameが所有します。
class RHIExplicitComputeFrame final : public RHIComputeFrameWork,
    public std::enable_shared_from_this<RHIExplicitComputeFrame>
{
public:
    using RecordFunction = std::function<bool(RHIExplicitComputeFrame&)>;
    // progressを渡すと、このFrameから作った結果のPollが、確認の前にAdvanceを呼びます。
    // Scene描画ではBeginFrameが完了を回収するため、渡しません。
    explicit RHIExplicitComputeFrame(RecordFunction record, std::weak_ptr<RHIComputeProgress> progress = {});
    bool Record() override;
    void Complete(bool gpuCompleted) noexcept override;
    void Retain(Ref<void> resource);
    void OnCompletion(std::function<void(bool)> completion);
    Ref<RHIComputeCompletion> TrackCompletion();
    const std::weak_ptr<RHIComputeProgress>& GetProgress() const { return m_Progress; }

private:
    RecordFunction m_Record;
    std::weak_ptr<RHIComputeProgress> m_Progress;
    std::vector<Ref<void>> m_Resources;
    std::vector<std::function<void(bool)>> m_Completions;
    std::vector<std::function<void(bool)>> m_FailedCompletions;
};

class RHICompletedComputeTimestamp final : public RHIComputeTimestamp
{
public:
    explicit RHICompletedComputeTimestamp(std::weak_ptr<RHIComputeProgress> progress = {});
    void Complete(bool success, double nanoseconds) noexcept;
    RHIComputeReadbackStatus Poll(double& nanoseconds) override;

private:
    std::weak_ptr<RHIComputeProgress> m_Progress;
    std::atomic<RHIComputeReadbackStatus> m_Status{RHIComputeReadbackStatus::Pending};
    double m_Nanoseconds = 0.0;
};

// statusが未完了のときだけ、progressを進めます。呼び出し後に、statusを読み直してください。
void AdvancePendingCompute(RHIComputeReadbackStatus status, const std::weak_ptr<RHIComputeProgress>& progress);

} // namespace Raven
