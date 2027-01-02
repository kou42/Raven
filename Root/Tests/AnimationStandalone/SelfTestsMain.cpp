#include "Raven/Animation/Tests/AnimationSystemSelfTests.h"
#include "Raven/Animation/Tests/BlendTreeRuntimeSelfTests.h"
#include "Raven/Animation/Tests/PoseInertializerSelfTests.h"

#include <cstdio>

#ifdef NDEBUG
// 一部のテストはassertだけで判定するため、無効のままでは失敗を検出できません。
#error "The animation self-tests require assertions."
#endif

int main()
{
    Raven::tests::RunAnimationSystemSelfTests();
    Raven::tests::RunBlendTreeRuntimeSelfTests();
    Raven::tests::RunPoseInertializerSelfTests();
    std::puts("Animation standalone self-tests passed.");
    return 0;
}
