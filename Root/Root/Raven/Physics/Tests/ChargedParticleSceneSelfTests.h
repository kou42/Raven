#pragma once

namespace Raven::ph::tests
{
// 荷電粒子のデモを、通常のSceneの固定ステップで検証します。
// 失敗した項目が1つでもあればfalseを返します。
bool RunChargedParticleSceneSelfTests();
}
