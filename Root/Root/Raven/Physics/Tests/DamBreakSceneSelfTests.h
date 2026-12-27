#pragma once

namespace Raven::ph::tests
{
// ダムブレイクのデモを、通常のSceneの固定ステップで検証します。
// 失敗した項目が1つでもあればfalseを返します。
bool RunDamBreakSceneSelfTests();
}
