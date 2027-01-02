#pragma once

namespace Raven
{

class AnimationBatchExecutor;
class Scene;

// SceneのAnimatorComponentを走査し、評価結果をTransformへ反映します。
// ECS・Physics所有権・Local/World変換はここで扱い、再生評価はAnimationSystemへ委譲します。
class SceneAnimationSystem
{
public:
    static void Update(Scene& scene, float deltaTime);

    // 評価だけをexecutorのWorkerで行い、全Jobの完了後に、このスレッドで走査順に適用します。
    // WorkerはScene・Component・Physicsへ触れません。結果は逐次版と同じです。
    // 評価中に例外が発生した場合は、どのTransformも変更せずに再送出します。
    static void Update(Scene& scene, float deltaTime, AnimationBatchExecutor& executor);
};

} // namespace Raven
