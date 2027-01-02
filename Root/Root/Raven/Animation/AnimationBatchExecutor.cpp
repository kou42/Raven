#include "Raven/Animation/AnimationBatchExecutor.h"

#include "Raven/Core/Jobs/Graph/JobGraphBuilder.h"
#include "Raven/Core/Jobs/Graph/JobGraphExecutor.h"
#include "Raven/Core/Jobs/JobSystem.h"

#include <algorithm>
#include <utility>

namespace Raven
{
namespace
{

void EvaluateRange(
    std::span<const AnimationUpdateTarget> targets,
    std::span<TransformPose> outPoses,
    std::size_t begin,
    std::size_t end)
{
    for (std::size_t index = begin; index < end; ++index)
    {
        outPoses[index] = AnimationSystem::Update(targets[index]);
    }
}

// 受付に成功した場合だけ有効なHandleを返します。無効な場合、Jobは1件も実行されていません。
JobGraphRunHandle StartJobs(
    JobSystem& jobs,
    std::span<const AnimationUpdateTarget> targets,
    std::span<TransformPose> outPoses,
    std::size_t jobCount)
{
    // 余りを先頭のJobへ1件ずつ配り、担当数の差を1件以内にします。
    const std::size_t baseCount = targets.size() / jobCount;
    const std::size_t remainder = targets.size() % jobCount;

    JobGraphBuilder builder;
    std::size_t begin = 0;
    for (std::size_t job = 0; job < jobCount; ++job)
    {
        const std::size_t end = begin + baseCount + (job < remainder ? 1 : 0);
        const auto added = builder.AddJob(
            "Animation.Evaluate",
            [targets, outPoses, begin, end]()
            {
                EvaluateRange(targets, outPoses, begin, end);
            });
        if (added.HasValue() == false)
        {
            return {};
        }
        begin = end;
    }

    auto graph = std::move(builder).Compile();
    if (graph.HasValue() == false)
    {
        return {};
    }

    auto run = JobGraphExecutor(jobs).Execute(std::move(graph.GetValue()));
    if (run.HasValue() == false)
    {
        return {};
    }
    return std::move(run.GetValue());
}

} // namespace

AnimationBatchExecutor::AnimationBatchExecutor(JobSystem& jobs, AnimationBatchExecutionSettings settings)
    : m_Jobs(jobs),
      m_Settings(settings)
{
}

AnimationBatchExecutionResult AnimationBatchExecutor::TryUpdateBatch(
    std::span<const AnimationUpdateTarget> targets,
    std::span<TransformPose> outPoses)
{
    AnimationBatchExecutionResult result;
    result.Batch = AnimationSystem::ValidateBatch(targets, outPoses.size());
    if (result.Batch.Status != AnimationBatchStatus::Success)
    {
        return result;
    }

    const std::size_t minimumCount = std::max<std::size_t>(m_Settings.MinTargetsPerJob, 1);
    const std::size_t jobCount = std::min(m_Jobs.GetWorkerCount(), targets.size() / minimumCount);

    // 同じPoolのWorkerが完了を待つと、待たれるJobを実行するWorkerがなくなり得るため並列化しません。
    if (jobCount > 1 && m_Jobs.IsWorkerThread() == false)
    {
        const JobGraphRunHandle run = StartJobs(m_Jobs, targets, outPoses, jobCount);
        if (run.Valid() == true)
        {
            // Jobは引数の領域を借用しているため、例外の有無にかかわらず全件の終了を待ちます。
            // 頂点番号は入力順なので、最小番号の例外が先の区間の例外になります。
            // 戻り値の失敗は無効なHandleとWorkerからの呼び出しだけで、どちらも上の条件で除いています。
            static_cast<void>(run.RethrowIfFailed());
            result.JobCount = jobCount;
            return result;
        }
    }

    EvaluateRange(targets, outPoses, 0, targets.size());
    return result;
}

} // namespace Raven
