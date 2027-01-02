#pragma once

namespace Raven
{

class Scene;

// SceneのAnimatorComponentを走査し、評価結果をTransformへ反映します。
// ECS・Physics所有権・Local/World変換はここで扱い、再生評価はAnimationSystemへ委譲します。
class SceneAnimationSystem
{
public:
    static void Update(Scene& scene, float deltaTime);
};

} // namespace Raven
