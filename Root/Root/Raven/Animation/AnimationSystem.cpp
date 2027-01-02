#include "Raven/Animation/AnimationSystem.h"

#include "Raven/Animation/Animator.h"
#include "Raven/Animation/AnimatorStateMachine.h"

namespace Raven
{

TransformPose AnimationSystem::Update(Animator& animator, float deltaTime)
{
    animator.Update(deltaTime);

    return animator.GetCurrentPose();
}

TransformPose AnimationSystem::Update(AnimatorStateMachine& stateMachine, float deltaTime)
{
    stateMachine.Update(deltaTime);

    return stateMachine.GetAnimator().GetCurrentPose();
}

} // namespace Raven
