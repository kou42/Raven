#include "Raven/Animation/AnimationBatchExecutor.h"
#include "Raven/Animation/AnimationRuntimeDebug.h"
#include "Raven/Animation/Animator.h"
#include "Raven/Animation/AnimatorStateMachine.h"
#include "Raven/Animation/Skeleton.h"
#include "Raven/Core/Jobs/JobSystem.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

namespace
{

// Worker上の例外を再現するため、指定した大きさの確保だけを失敗させます。
// 長いState名を持つStateMachineの遷移だけが、この大きさの確保を行います。
constexpr std::size_t LongNameLength = 100000;
std::atomic<bool> g_ShouldFailLongName = false;

// 呼び出し元スレッドのn回目の確保だけを失敗させ、実行準備中の資源不足を再現します。
constexpr std::size_t NoFailure = std::numeric_limits<std::size_t>::max();
thread_local std::size_t g_AllocationsUntilFailure = NoFailure;

} // namespace

void* operator new(std::size_t size)
{
    if (g_ShouldFailLongName.load() == true && size >= LongNameLength && size < LongNameLength * 3)
    {
        throw std::bad_alloc();
    }
    if (g_AllocationsUntilFailure != NoFailure)
    {
        if (g_AllocationsUntilFailure == 0)
        {
            g_AllocationsUntilFailure = NoFailure;
            throw std::bad_alloc();
        }
        --g_AllocationsUntilFailure;
    }
    if (void* pMemory = std::malloc(std::max<std::size_t>(size, 1)))
    {
        return pMemory;
    }
    throw std::bad_alloc();
}

void operator delete(void* pMemory) noexcept
{
    std::free(pMemory);
}

void operator delete(void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}

namespace
{

std::size_t g_Checks = 0;

void Check(bool isValid, const char* pMessage)
{
    ++g_Checks;
    if (isValid == false)
    {
        std::fprintf(stderr, "AnimationBatchExecutor test failed: %s\n", pMessage);
        std::abort();
    }
}

// 並列化は計算式を変えないため、許容誤差を設けずに一致を確認します。
bool IsSame(const Raven::TransformPose& left, const Raven::TransformPose& right)
{
    return left.Position.x == right.Position.x && left.Position.y == right.Position.y
        && left.Position.z == right.Position.z && left.Rotation.x == right.Rotation.x
        && left.Rotation.y == right.Rotation.y && left.Rotation.z == right.Rotation.z
        && left.Rotation.w == right.Rotation.w && left.Scale.x == right.Scale.x
        && left.Scale.y == right.Scale.y && left.Scale.z == right.Scale.z;
}

// 全対象で共有する、読み取りのみのデータです。
struct SharedAssets
{
    Raven::Skeleton Bones;
    std::shared_ptr<Raven::AnimationClip> First;
    std::shared_ptr<Raven::AnimationClip> Second;
    std::shared_ptr<Raven::BlendTree1D> Tree;

    explicit SharedAssets(int boneCount = 3)
    {
        for (int index = 0; index < boneCount; ++index)
        {
            Raven::Bone bone{};
            bone.Name = "Bone" + std::to_string(index);
            bone.Parent = index == 0 ? Raven::InvalidBoneIndex : static_cast<Raven::BoneIndex>(index - 1);
            Check(Bones.AddBone(bone) != Raven::InvalidBoneIndex, "add bone");
        }
        First = MakeClip(0.0f, boneCount);
        Second = MakeClip(10.0f, boneCount);
        Tree = std::make_shared<Raven::BlendTree1D>();
        Check(Tree->AddChild(0.0f, First), "blend child 0");
        Check(Tree->AddChild(1.0f, Second), "blend child 1");
    }

    static std::shared_ptr<Raven::AnimationClip> MakeClip(float offset, int boneCount)
    {
        auto clip = std::make_shared<Raven::AnimationClip>(2.0f);
        auto& transform = clip->GetTransformTrack();
        transform.PositionKeys = {
            { 0.0f, Raven::math::Vec3(offset, 1.0f, 2.0f) },
            { 2.0f, Raven::math::Vec3(offset + 8.0f, 5.0f, 6.0f) }
        };
        transform.RotationKeys = {
            { 0.0f, Raven::math::Quat::Identity() },
            { 2.0f, Raven::math::Quat::FromEulerXYZ(0.2f, 0.4f, 0.6f) }
        };
        for (int index = 0; index < boneCount; ++index)
        {
            Raven::BoneAnimationTrack track{};
            track.Bone = static_cast<Raven::BoneIndex>(index);
            track.Transform = transform;
            Check(clip->AddBoneTrack(track), "bone track");
        }
        return clip;
    }
};

struct Actor
{
    Raven::Animator Player;
    std::unique_ptr<Raven::AnimatorStateMachine> Machine;
};

// 同じassetsとcountからは、常に同じ初期状態を作ります。
std::vector<std::unique_ptr<Actor>> MakeActors(const SharedAssets& assets, std::size_t count)
{
    std::vector<std::unique_ptr<Actor>> actors;
    for (std::size_t index = 0; index < count; ++index)
    {
        auto actor = std::make_unique<Actor>();
        actor->Player.SetSpeed(1.0f + 0.01f * static_cast<float>(index));
        if (index % 2 == 0)
        {
            actor->Player.SetSkeleton(&assets.Bones);
        }
        if (index % 4 == 0)
        {
            actor->Player.Play(assets.First);
        }
        else if (index % 4 == 1)
        {
            actor->Player.PlayBlendTree(assets.Tree, 0.5f);
        }
        else
        {
            actor->Machine = std::make_unique<Raven::AnimatorStateMachine>(actor->Player);
            Raven::AnimatorStateMachine& machine = *actor->Machine;
            Check(machine.AddFloatParameter("Speed", 0.25f), "speed parameter");
            Check(machine.AddTriggerParameter("Go"), "trigger parameter");
            Check(machine.AddState("Source", assets.First), "source state");
            Check(machine.AddBlendTreeState("Target", assets.Tree, "Speed"), "target state");
            Raven::AnimatorTransition transition{};
            transition.FromState = "Source";
            transition.ToState = "Target";
            transition.CrossFadeDuration = 0.3f;
            transition.Conditions = { { "Go", Raven::AnimatorConditionOperator::Equal, true, {} } };
            Check(machine.AddTransition(transition), "transition");
            Check(machine.SetInitialState("Source"), "initial state");
        }
        actors.push_back(std::move(actor));
    }
    return actors;
}

std::vector<Raven::AnimationUpdateTarget> MakeTargets(
    const std::vector<std::unique_ptr<Actor>>& actors,
    float deltaTime)
{
    std::vector<Raven::AnimationUpdateTarget> targets;
    for (std::size_t index = 0; index < actors.size(); ++index)
    {
        Raven::AnimationUpdateTarget target;
        target.DeltaTime = deltaTime + 0.001f * static_cast<float>(index);
        if (actors[index]->Machine != nullptr)
        {
            target.pStateMachine = actors[index]->Machine.get();
        }
        else
        {
            target.pAnimator = &actors[index]->Player;
        }
        targets.push_back(target);
    }
    return targets;
}

void CompareDebug(const Raven::AnimatorStateMachine& left, const Raven::AnimatorStateMachine& right)
{
    Raven::AnimatorStateMachineRuntimeDebugInfo actual;
    Raven::AnimatorStateMachineRuntimeDebugInfo expected;
    Check(Raven::BuildAnimatorStateMachineRuntimeDebugInfo(left, actual), "debug snapshot");
    Check(Raven::BuildAnimatorStateMachineRuntimeDebugInfo(right, expected), "reference debug snapshot");
    Check(actual.Current.StateName == expected.Current.StateName
        && actual.Pending.StateName == expected.Pending.StateName
        && actual.QueuedStateName == expected.QueuedStateName, "debug state names");
    Check(actual.Current.Time == expected.Current.Time
        && actual.Pending.Time == expected.Pending.Time, "debug state times");
    Check(actual.IsCrossFading == expected.IsCrossFading
        && actual.CrossFadeWeight == expected.CrossFadeWeight, "debug fade");
    Check(actual.Transitions.size() == expected.Transitions.size(), "debug transition count");
    for (std::size_t index = 0; index < actual.Transitions.size(); ++index)
    {
        Check(actual.Transitions[index].IsActive == expected.Transitions[index].IsActive
            && actual.Transitions[index].AreConditionsMet == expected.Transitions[index].AreConditionsMet
            && actual.Transitions[index].IsEligible == expected.Transitions[index].IsEligible, "debug transition");
    }
}

void CompareActor(const Actor& actor, const Actor& reference)
{
    Check(actor.Player.GetCurrentTime() == reference.Player.GetCurrentTime(), "time");
    Check(IsSame(actor.Player.GetCurrentPose(), reference.Player.GetCurrentPose()), "animator pose");
    const auto& bones = actor.Player.GetCurrentSkeletonPose();
    const auto& expectedBones = reference.Player.GetCurrentSkeletonPose();
    Check(bones.GetBoneCount() == expectedBones.GetBoneCount(), "bone count");
    for (std::size_t bone = 0; bone < bones.GetBoneCount(); ++bone)
    {
        const auto& global = bones.GetGlobalTransform(static_cast<Raven::BoneIndex>(bone));
        const auto& expected = expectedBones.GetGlobalTransform(static_cast<Raven::BoneIndex>(bone));
        Check(std::memcmp(&global.m, &expected.m, sizeof(global.m)) == 0, "bone pose");
    }
    Check((actor.Machine == nullptr) == (reference.Machine == nullptr), "machine presence");
    if (actor.Machine != nullptr)
    {
        CompareDebug(*actor.Machine, *reference.Machine);
    }
}

void TestParity()
{
    const SharedAssets assets;
    for (std::size_t workerCount : { 1u, 2u, 4u, 8u })
    {
        Raven::JobSystem jobs(workerCount);
        for (std::size_t minimum : { 0u, 1u, 16u })
        {
            Raven::AnimationBatchExecutor executor(jobs, { minimum });
            for (std::size_t count : { 0u, 1u, 2u, 3u, 7u, 65u, 257u })
            {
                const auto actors = MakeActors(assets, count);
                const auto references = MakeActors(assets, count);
                for (std::size_t step = 0; step < 6; ++step)
                {
                    for (std::size_t index = 0; index < count; ++index)
                    {
                        // 遷移の開始時期を対象ごとにずらします。
                        if (actors[index]->Machine != nullptr && step == index % 3)
                        {
                            Check(actors[index]->Machine->SetTrigger("Go"), "trigger");
                            Check(references[index]->Machine->SetTrigger("Go"), "reference trigger");
                        }
                    }
                    std::vector<Raven::TransformPose> poses(count);
                    std::vector<Raven::TransformPose> expected(count);
                    const auto result = executor.TryUpdateBatch(MakeTargets(actors, 0.11f), poses);
                    const auto serial = Raven::AnimationSystem::TryUpdateBatch(
                        MakeTargets(references, 0.11f), expected);
                    Check(result.Batch.Status == Raven::AnimationBatchStatus::Success, "parallel status");
                    Check(serial.Status == Raven::AnimationBatchStatus::Success, "serial status");

                    const std::size_t candidate =
                        std::min(workerCount, count / std::max<std::size_t>(minimum, 1));
                    Check(result.JobCount == (candidate > 1 ? candidate : 0), "job count");
                    for (std::size_t index = 0; index < count; ++index)
                    {
                        Check(IsSame(poses[index], expected[index]), "output order");
                        CompareActor(*actors[index], *references[index]);
                    }
                }
            }
        }
    }
}

void TestRejection()
{
    const SharedAssets assets;
    Raven::JobSystem jobs(4);
    Raven::AnimationBatchExecutor executor(jobs, { 1 });
    const auto actors = MakeActors(assets, 8);
    auto targets = MakeTargets(actors, 0.1f);
    std::vector<Raven::TransformPose> poses(8);

    const auto checkRejected = [&](Raven::AnimationBatchStatus status, std::size_t index)
    {
        const auto result = executor.TryUpdateBatch(targets, poses);
        Check(result.Batch.Status == status && result.Batch.TargetIndex == index, "rejection result");
        Check(result.JobCount == 0, "rejection starts no job");
        for (const auto& actor : actors)
        {
            Check(actor->Player.GetCurrentTime() == 0.0f, "rejection keeps time");
        }
    };
    const auto original = targets[7];
    targets[7] = targets[0];
    checkRejected(Raven::AnimationBatchStatus::DuplicateAnimator, 7);
    targets[7] = {};
    checkRejected(Raven::AnimationBatchStatus::InvalidTarget, 7);
    targets[7] = original;
    poses.resize(7);
    checkRejected(Raven::AnimationBatchStatus::SizeMismatch, 0);
}

// 途中で方式が切り替わっても、各対象がちょうど1回だけ更新されたことを確認します。
void CheckSingleUpdate(const std::vector<std::unique_ptr<Actor>>& actors, const SharedAssets& assets)
{
    const auto references = MakeActors(assets, actors.size());
    std::vector<Raven::TransformPose> expected(actors.size());
    Check(Raven::AnimationSystem::TryUpdateBatch(MakeTargets(references, 0.1f), expected).Status
        == Raven::AnimationBatchStatus::Success, "reference update");
    for (std::size_t index = 0; index < actors.size(); ++index)
    {
        CompareActor(*actors[index], *references[index]);
    }
}

void TestStoppedPool()
{
    const SharedAssets assets;
    Raven::JobSystem jobs(4);
    Raven::AnimationBatchExecutor executor(jobs, { 1 });
    Check(jobs.Stop(), "stop pool");
    const auto actors = MakeActors(assets, 16);
    std::vector<Raven::TransformPose> poses(16);
    const auto result = executor.TryUpdateBatch(MakeTargets(actors, 0.1f), poses);
    Check(result.Batch.Status == Raven::AnimationBatchStatus::Success, "stopped pool status");
    Check(result.JobCount == 0, "stopped pool runs on caller");
    CheckSingleUpdate(actors, assets);
}

void TestWorkerCaller()
{
    const SharedAssets assets;
    Raven::JobSystem jobs(2);
    Raven::AnimationBatchExecutor executor(jobs, { 1 });
    std::vector<std::vector<std::unique_ptr<Actor>>> groups;
    groups.push_back(MakeActors(assets, 16));
    groups.push_back(MakeActors(assets, 16));
    std::vector<std::future<std::size_t>> futures;
    for (const auto& actors : groups)
    {
        // Worker数と同じ数だけ呼び、内部で完了待ちをした場合は停止して検出できるようにします。
        futures.push_back(jobs.Submit([&executor, &actors]()
        {
            std::vector<Raven::TransformPose> poses(actors.size());
            return executor.TryUpdateBatch(MakeTargets(actors, 0.1f), poses).JobCount;
        }));
    }
    for (auto& future : futures)
    {
        Check(future.wait_for(std::chrono::seconds(30)) == std::future_status::ready, "worker caller deadlock");
        Check(future.get() == 0, "worker caller runs inline");
    }
    for (const auto& actors : groups)
    {
        CheckSingleUpdate(actors, assets);
    }
}

void TestEvaluationFailure()
{
    const SharedAssets assets;
    Raven::JobSystem jobs(4);
    Raven::AnimationBatchExecutor executor(jobs, { 1 });
    const auto actors = MakeActors(assets, 16);
    const auto references = MakeActors(assets, 16);

    // 2番目の対象を、遷移時に長いState名を複製するStateMachineへ置き換えます。
    Raven::Animator failing;
    Raven::AnimatorStateMachine failingMachine(failing);
    const std::string longName(LongNameLength, 'x');
    Check(failingMachine.AddBoolParameter("Go", true), "failure parameter");
    Check(failingMachine.AddState("Source", assets.First), "failure source");
    Check(failingMachine.AddState(longName, assets.Second), "failure target");
    Raven::AnimatorTransition transition{};
    transition.FromState = "Source";
    transition.ToState = longName;
    transition.Conditions = { { "Go", Raven::AnimatorConditionOperator::Equal, true, {} } };
    Check(failingMachine.AddTransition(transition), "failure transition");
    Check(failingMachine.SetInitialState("Source"), "failure initial state");

    auto targets = MakeTargets(actors, 0.1f);
    targets[1] = { nullptr, &failingMachine, 0.1f };
    std::vector<Raven::TransformPose> poses(16);
    bool isCaught = false;
    g_ShouldFailLongName = true;
    try
    {
        executor.TryUpdateBatch(targets, poses);
    }
    catch (const std::bad_alloc&)
    {
        isCaught = true;
    }
    g_ShouldFailLongName = false;
    Check(isCaught, "worker exception reaches caller");

    // 4 Jobが4件ずつ担当するため、失敗した区間の2番と3番だけが未更新で残ります。
    const auto referenceTargets = MakeTargets(references, 0.1f);
    for (std::size_t index = 0; index < 16; ++index)
    {
        if (index == 0 || index >= 4)
        {
            const auto expected = Raven::AnimationSystem::Update(referenceTargets[index]);
            Check(IsSame(poses[index], expected), "other jobs completed before return");
        }
        CompareActor(*actors[index], *references[index]);
    }

    // 失敗後も同じExecutorを続けて使えます。
    const auto retried = MakeActors(assets, 16);
    Check(executor.TryUpdateBatch(MakeTargets(retried, 0.1f), poses).JobCount == 4, "usable after failure");
    CheckSingleUpdate(retried, assets);
}

void TestPreparationFailure()
{
    // 準備中のどの確保が失敗しても、「全件未更新の例外」か「全件1回更新の成功」になります。
    const SharedAssets assets;
    Raven::JobSystem jobs(4);
    Raven::AnimationBatchExecutor executor(jobs, { 1 });
    std::size_t rejectedCount = 0;
    std::size_t fallbackCount = 0;
    bool hasFinished = false;
    for (std::size_t failure = 0; hasFinished == false; ++failure)
    {
        Check(failure < 1000, "allocation sweep terminates");
        const auto actors = MakeActors(assets, 16);
        const auto targets = MakeTargets(actors, 0.1f);
        std::vector<Raven::TransformPose> poses(16);
        Raven::AnimationBatchExecutionResult result;
        bool isRejected = false;
        g_AllocationsUntilFailure = failure;
        try
        {
            result = executor.TryUpdateBatch(targets, poses);
        }
        catch (const std::bad_alloc&)
        {
            isRejected = true;
        }
        // 予約した失敗が消費されなければ、準備中の全ての確保を試し終えています。
        hasFinished = g_AllocationsUntilFailure != NoFailure;
        g_AllocationsUntilFailure = NoFailure;
        if (isRejected == true)
        {
            ++rejectedCount;
            for (const auto& actor : actors)
            {
                Check(actor->Player.GetCurrentTime() == 0.0f, "failed preparation keeps time");
            }
            continue;
        }
        if (result.JobCount == 0)
        {
            ++fallbackCount;
        }
        CheckSingleUpdate(actors, assets);
    }
    Check(rejectedCount > 0, "validation failure covered");
    Check(fallbackCount > 0, "graph failure covered");
}

double Median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

void RunBenchmark()
{
    std::printf("hardware_threads=%u\n", std::thread::hardware_concurrency());
    for (int boneCount : { 0, 50 })
    {
        const SharedAssets assets(boneCount);
        for (std::size_t count : { 32u, 64u, 128u, 256u, 512u, 1024u, 4096u })
        {
            const auto actors = MakeActors(assets, count);
            for (const auto& actor : actors)
            {
                actor->Player.SetSkeleton(boneCount > 0 ? &assets.Bones : nullptr);
            }
            const auto targets = MakeTargets(actors, 0.001f);
            std::vector<Raven::TransformPose> poses(count);
            for (std::size_t workers : { 2u, 4u })
            {
                Raven::JobSystem jobs(workers);
                Raven::AnimationBatchExecutor executor(jobs, { 1 });
                std::vector<double> serial;
                std::vector<double> parallel;
                const std::size_t work = count * static_cast<std::size_t>(boneCount + 1);
                const std::size_t samples = std::clamp<std::size_t>(2000000 / work, 21, 301);
                for (std::size_t sample = 0; sample < samples * 2; ++sample)
                {
                    const bool isParallel = sample % 2 == 1;
                    const auto start = std::chrono::steady_clock::now();
                    if (isParallel == true)
                    {
                        executor.TryUpdateBatch(targets, poses);
                    }
                    else
                    {
                        Raven::AnimationSystem::TryUpdateBatch(targets, poses);
                    }
                    const double elapsed = std::chrono::duration<double, std::micro>(
                        std::chrono::steady_clock::now() - start).count();
                    (isParallel == true ? parallel : serial).push_back(elapsed);
                }
                const double serialTime = Median(serial);
                const double parallelTime = Median(parallel);
                std::printf("bones=%d targets=%zu workers=%zu serial_us=%.1f parallel_us=%.1f ratio=%.2f\n",
                    boneCount, count, workers, serialTime, parallelTime, serialTime / parallelTime);
            }
        }
    }
}

} // namespace

int main(int argumentCount, char** ppArguments)
{
    if (argumentCount > 1 && std::strcmp(ppArguments[1], "--benchmark") == 0)
    {
        RunBenchmark();
        return 0;
    }
    TestParity();
    TestRejection();
    TestStoppedPool();
    TestWorkerCaller();
    TestEvaluationFailure();
    TestPreparationFailure();
    std::printf("AnimationBatchExecutor tests passed. checks=%zu\n", g_Checks);
    return 0;
}
